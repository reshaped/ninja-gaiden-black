// WXFIC file caches, background loading for wxFicCreateNw and cache lookups for
// WXCI

#include <excpt.h>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <xboxkrnl.h>
#include "adx/compiler.h"
#include "adx/dirwalk.h"
#include "adx/wxci.h"
#include "adx/wxfic.h"
#include "xapi/rtl_heap.h"
#include "adx/wxfic/text.inc"

#define WAIT_MSEC 10 // what a wait sleeps between its tests

typedef int (*WxFicEntryFunc)(WxFicEntry *entry, void *obj);
typedef void (*WxFicOpenFunc)(const char *path, int size, void *file,
                              void *obj);
typedef void (*WxFicCacheFunc)(WxFicCache *cache);

// return the entry at current, and move current past it
static WxFicEntry *wxfic_next(WxFicCache *cache)
{
    WxFicEntry *entry = cache->current;
    cache->current = entry->next;
    if (cache->current == 0) {
        cache->current = cache->first;
    }
    return entry;
}

RTL_CRITICAL_SECTION wxfic_section = {0};

long wxfic_user_count = 0;

// what WXFIC calls as a file opens, once a cache is filled, and before a cache
// is destroyed. nothing sets any of them
WxFicOpenFunc wxfic_open_func = 0;
void *wxfic_open_object = 0;
WxFicCacheFunc wxfic_filled_func = 0;
WxFicCacheFunc wxfic_destroy_func = 0;

// 0 while no walk runs. all walks share dirwalk's function and object, so one
// starts only if it takes this from 0 to 1
long wxfic_walk_lock = 0;

void *wxfic_thread = 0;

int wxfic_thread_quit = 0; // 1 ends the thread

// opening or closing a file raises the thread to THREAD_PRIORITY_HIGHEST. all
// threads share one saved priority, so concurrent calls can restore the wrong
// priority
int wxfic_saved_priority = 0;

WxFicCache wxfic_caches[WXFIC_CACHE_MAX];

// clear the cache memory, allocating it on the heap if WXFIC owns it. return
// zero on success or report allocation failure and return -1
static int wxfic_alloc_memory(WxFicCache *cache)
{
    if (cache->owns_memory != 0) {
        void *heap = GetProcessHeap();
        void *memory;
        if (heap == 0) {
            wxci_error(0, NO_HEAP_TEXT);
            return -1;
        }
        memory = RtlAllocateHeap(heap, 0, cache->size);
        if (memory == 0) {
            wxci_error(0, ALLOC_FAILED_TEXT);
            return -1;
        }
        cache->heap = heap;
        cache->memory = memory;
    }
    memset(cache->memory, 0, cache->size);
    return 0;
}

#define NAME_ALIGN 4 // alignment of cached names in bytes

static int wxfic_align(int length)
{
    if (length % NAME_ALIGN != 0) {
        length += NAME_ALIGN - length % NAME_ALIGN;
    }
    return length;
}

// a walk's function, which adds up what the files' entries will take
int wxfic_measure_file(DirWalkFile *file, void *obj)
{
    WxFicCache *cache = obj;
    cache->size += wxfic_align(strlen(file->path + cache->name_length) + 1) +
                   sizeof(WxFicEntry);
    return 0;
}

#define NOCASE_MASK 0xdf // every bit but a small letter's 0x20

// ignore bit 0x20 in each byte when comparing the first length characters
int wxfic_compare_nocase(const unsigned char *first,
                         const unsigned char *second, int length)
{
    int difference = 0;
    int i;
    for (i = 0; i < length; i++) {
        difference = (first[i] & NOCASE_MASK) - (second[i] & NOCASE_MASK);
        if (difference != 0) {
            break;
        }
    }
    return difference;
}

// return the entry of the file name, or null. a cache that is
// WXFIC_STAT_LOADING isn't searched
static WxFicEntry *wxfic_find_entry(const char *name)
{
    char full[WXCI_FNAME_MAX];
    int n;
    int length;
    int count;
    int i;
    wxCiGetFullName(full, name);
    for (n = 0; n < WXFIC_CACHE_MAX; n++) {
        WxFicCache *cache = &wxfic_caches[n];
        if (cache->used == 0) {
            continue;
        }
        // @bug memory: loading can continue in WXFIC_STAT_ERROR. a search that
        // stops early leaves current inside the cache, so new files overwrite
        // later entries. count then exceeds the number of valid entries and
        // searches read past them
        if (cache->stat == WXFIC_STAT_LOADING) {
            continue;
        }
        length = strlen(cache->name);
        // @hack type: cast strlen(full) to int before comparing it with length
        if ((int)strlen(full) < length) {
            continue;
        }
        if (wxfic_compare_nocase((unsigned char *)cache->name,
                                 (unsigned char *)full, length) != 0) {
            continue;
        }
        count = cache->count;
        cache->current = cache->first;
        for (i = 0; i < count; i++) {
            WxFicEntry *entry = wxfic_next(cache);
            if (_stricmp(full + length, entry->name) == 0) {
                return entry;
            }
        }
    }
    return 0;
}

// call func for each entry with obj until func returns -1
static void wxfic_for_each_entry(WxFicCache *cache, WxFicEntryFunc func,
                                 void *obj)
{
    int count = cache->count;
    int i;
    cache->current = cache->first;
    for (i = 0; i < count; i++) {
        WxFicEntry *entry = wxfic_next(cache);
        if (func(entry, obj) == -1) {
            break;
        }
    }
}

int wxFicGetStat(WxFicCache *cache)
{
    return cache->stat;
}

void wxfic_create_lock(void)
{
    __try {
        InitializeCriticalSection(&wxfic_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wxci_error(0, INIT_SECTION_FAILED_TEXT);
    }
}

void wxfic_destroy_lock(void)
{
    __try {
        DeleteCriticalSection(&wxfic_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wxci_error(0, DELETE_SECTION_FAILED_TEXT);
    }
}

void wxfic_lock(void)
{
    __try {
        EnterCriticalSection(&wxfic_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wxci_error(0, LOCK_FAILED_TEXT);
    }
}

void wxfic_unlock(void)
{
    __try {
        LeaveCriticalSection(&wxfic_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wxci_error(0, UNLOCK_FAILED_TEXT);
    }
}

// count a user out, and end WXFIC with the last
static void wxfic_leave(void)
{
    long users = _InterlockedDecrement(&wxfic_user_count);
    if (users == 0) {
        int n;
        for (n = 0; n < WXFIC_CACHE_MAX; n++) {
            if (wxfic_caches[n].used != 0) {
                wxFicDestroy(&wxfic_caches[n]);
            }
        }
        memset(wxfic_caches, 0, sizeof(wxfic_caches));
        wxci_handle_hook = 0;
        wxci_size_hook = 0;
        wxci_open_hook = 0;
        wxfic_thread_quit = 1;
        WaitForSingleObject(wxfic_thread, INFINITE);
        CloseHandle(wxfic_thread);
        wxfic_thread = 0;
        wxfic_destroy_lock();
    }
}

// write dirname's full name to full, with no backslash at its end. it returns
// the name's length
static __forceinline int wxfic_full_dirname(char *full, const char *dirname)
{
    int length;
    // @hack redundant: both writes to full, which wxCiGetFullName overwrites
    if (dirname != 0) {
        strcpy(full, dirname);
    } else {
        memset(full, 0, WXCI_FNAME_MAX);
    }
    wxCiGetFullName(full, dirname);
    length = strlen(full);
    if (full[length - 1] == '\\') {
        length--;
        full[length] = '\0';
    }
    return length;
}

// wait until no walk runs, and take wxfic_walk_lock for one
static __forceinline void wxfic_take_walk(void)
{
    // @hack spelling: the count kept in a local and for (;;) left by break,
    // rather than _InterlockedIncrement called in a while condition
    for (;;) {
        long walks = _InterlockedIncrement(&wxfic_walk_lock);
        if (walks == 1) {
            break;
        }
        _InterlockedDecrement(&wxfic_walk_lock);
        Sleep(WAIT_MSEC);
    }
}

// return the directory cache size in bytes
int wxfic_measure_directory(const char *dirname, int depth)
{
    WxFicCache cache;
    char full[WXCI_FNAME_MAX];
    int result;
    memset(&cache, 0, sizeof(cache));
    cache.name_length = wxfic_full_dirname(full, dirname);
    cache.size = wxfic_align(strlen(full) + 1);
    wxfic_take_walk();
    dirwalk_set_func(wxfic_measure_file, &cache);
    result = dirwalk_path(full, depth, 0);
    // never true, as wxfic_measure_file never ends a walk. a return here would
    // leave wxfic_walk_lock taken
    if (result < 0) {
        return result;
    }
    _InterlockedDecrement(&wxfic_walk_lock);
    return cache.size;
}

// take a cache and give it its memory and its name. it returns null when no
// cache is free, or the memory can't hold the name
static WxFicCache *wxfic_new_cache(const char *dirname, int depth, void *memory,
                                   int size)
{
    WxFicCache *cache;
    char full[WXCI_FNAME_MAX];
    int length;
    int n;
    for (n = 0; n < WXFIC_CACHE_MAX; n++) {
        cache = &wxfic_caches[n];
        if (cache->used == 0) {
            break;
        }
    }
    if (n == WXFIC_CACHE_MAX) {
        return 0;
    }
    cache->depth = depth;
    cache->count = 0;
    if (memory == 0) {
        cache->owns_memory = 1;
        cache->size = wxfic_measure_directory(dirname, depth);
    } else {
        cache->memory = memory;
        cache->size = size;
    }
    // @bug memory: nothing tests the result. when the heap has too little,
    // memory stays null, and the name below is written through it
    wxfic_alloc_memory(cache);
    cache->name_length = wxfic_full_dirname(full, dirname);
    cache->name = cache->memory;
    // @bug memory: the name is written before the test that it fits
    strcpy(cache->name, full);
    length = wxfic_align(strlen(cache->name) + 1);
    if (cache->used_size + length > cache->size) {
        wxci_error(0, NEW_CACHE_SHORT_TEXT);
        return 0;
    }
    cache->used_size = length;
    cache->first = (WxFicEntry *)((char *)cache->memory + length);
    cache->current = cache->first;
    cache->used = 1;
    return cache;
}

int wxfic_close_entry(WxFicEntry *entry, void *obj)
{
    void *file = entry->file;
    if (file != 0) {
        wxfic_saved_priority = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        CloseHandle(file);
        SetThreadPriority(GetCurrentThread(), wxfic_saved_priority);
    }
    entry->file = 0;
    entry->size = 0;
    entry->kind = 0;
    return 0;
}

// a walk's function, which opens file and adds its entry at current. it returns
// -1, to end the walk, when the entry doesn't fit
int wxfic_cache_file(DirWalkFile *file, void *obj)
{
    WxFicCache *cache = obj;
    WxFicEntry *entry = cache->current;
    char *path = file->path;
    int size = file->size_low;
    void *handle;
    int total;
    wxfic_saved_priority = GetThreadPriority(GetCurrentThread());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    if (wxci_sync_mode == 0) {
        handle = CreateFileA(
            path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
            OPEN_EXISTING, FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING, 0);
    } else {
        handle =
            CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        0, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, 0);
    }
    SetThreadPriority(GetCurrentThread(), wxfic_saved_priority);
    if (wxfic_open_func != 0) {
        wxfic_open_func(path, size, handle, wxfic_open_object);
    }
    // @bug memory: a file of 2 GB or more has a negative size, and is left out
    // with its handle open
    if (handle == INVALID_HANDLE_VALUE || size < 0) {
        sprintf(wxci_error_text, OPEN_FAILED_TEXT, path);
        wxci_error(0, wxci_error_text);
        cache->failed = 1;
        cache->stat = WXFIC_STAT_ERROR;
        return 0;
    }
    total =
        wxfic_align(strlen(path + cache->name_length) + 1) + sizeof(WxFicEntry);
    cache->used_size += total;
    // @bug memory: a file that doesn't fit is left out with its handle open
    if (cache->used_size > cache->size) {
        wxci_error(0, CACHE_FILE_SHORT_TEXT);
        cache->failed = 1;
        cache->stat = WXFIC_STAT_ERROR;
        return -1;
    }
    entry->size = size;
    entry->next = (WxFicEntry *)((char *)entry + total);
    entry->file = handle;
    entry->name = (char *)(entry + 1);
    strcpy(entry->name, path + cache->name_length);
    cache->count++;
    cache->current = entry->next;
    return 0;
}

// WXCI's hooks. each looks fullname up in the caches
void *wxfic_open_hook(const char *fullname, int *size, int *kind)
{
    char full[WXCI_FNAME_MAX];
    WxFicEntry *entry;
    wxCiGetFullName(full, fullname);
    wxfic_lock();
    entry = wxfic_find_entry(full);
    wxfic_unlock();
    if (entry == 0) {
        return 0;
    }
    if (size != 0) {
        *size = entry->size;
    }
    if (kind != 0) {
        *kind = entry->kind;
    }
    return entry->file;
}

void *wxfic_handle_hook(const char *fullname)
{
    char full[WXCI_FNAME_MAX];
    WxFicEntry *entry;
    wxCiGetFullName(full, fullname);
    wxfic_lock();
    entry = wxfic_find_entry(full);
    wxfic_unlock();
    if (entry == 0) {
        return 0;
    }
    return entry->file;
}

int wxfic_size_hook(const char *fullname)
{
    char full[WXCI_FNAME_MAX];
    WxFicEntry *entry;
    wxCiGetFullName(full, fullname);
    wxfic_lock();
    entry = wxfic_find_entry(full);
    wxfic_unlock();
    if (entry == 0) {
        return -1;
    }
    return entry->size;
}

void wxFicDisableFile(WxFicCache *cache, const char *fname)
{
    char full[WXCI_FNAME_MAX];
    WxFicEntry *entry;
    wxCiGetFullName(full, fname);
    wxfic_lock();
    entry = wxfic_find_entry(full);
    wxfic_unlock();
    if (entry == 0) {
        sprintf(wxci_error_text, NOT_CACHED_TEXT, full);
        wxci_error(0, wxci_error_text);
        return;
    }
    if (entry->file != 0) {
        wxfic_lock();
        wxfic_saved_priority = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        CloseHandle(entry->file);
        SetThreadPriority(GetCurrentThread(), wxfic_saved_priority);
        entry->file = 0;
        wxfic_unlock();
    }
}

void wxFicFinish(void)
{
    wxfic_leave();
}

// open the files below cache->name. it returns 0, or -1 when one didn't fit
static int wxfic_fill_cache(WxFicCache *cache)
{
    int result;
    wxfic_take_walk();
    dirwalk_set_func(wxfic_cache_file, cache);
    result = dirwalk_path(cache->name, cache->depth, 0);
    if (result < 0) {
        // @bug logic: wxfic_walk_lock is kept, so later walks wait for ever
        return result;
    }
    _InterlockedDecrement(&wxfic_walk_lock);
    return 0;
}

unsigned long __stdcall wxfic_thread_proc(void *parameter)
{
    int n;
    while (wxfic_thread_quit == 0) {
        for (n = 0; n < WXFIC_CACHE_MAX; n++) {
            WxFicCache *cache = &wxfic_caches[n];
            if (cache->used != 0 && cache->load_request == 1) {
                wxfic_fill_cache(cache);
                cache->current = cache->first;
                if (wxfic_filled_func != 0) {
                    wxfic_filled_func(cache);
                }
                if (cache->stat != WXFIC_STAT_ERROR) {
                    cache->stat = WXFIC_STAT_READY;
                }
                cache->load_request = 0;
                Sleep(WAIT_MSEC);
            }
        }
        Sleep(WAIT_MSEC);
    }
    return 0;
}

void wxFicDestroy(WxFicCache *cache)
{
    void *heap;
    void *memory;
    if (wxfic_destroy_func != 0) {
        wxfic_destroy_func(cache);
    }
    while (cache->load_request != 0) {
        Sleep(WAIT_MSEC);
    }
    wxfic_lock();
    wxfic_for_each_entry(cache, wxfic_close_entry, 0);
    wxfic_unlock();
    heap = cache->heap;
    memory = cache->memory;
    memset(memory, 0, cache->size);
    if (cache->owns_memory != 0) {
        HeapFree(heap, 0, memory);
        cache->heap = 0;
        cache->memory = 0;
        cache->size = 0;
    }
    wxfic_lock();
    memset(cache, 0, sizeof(*cache));
    wxfic_unlock();
    wxfic_leave();
}

#define THREAD_STACK_SIZE 0x3000 // in bytes

static void wxfic_create_thread(void)
{
    wxfic_thread = CreateThread(0, THREAD_STACK_SIZE, wxfic_thread_proc, 0,
                                CREATE_SUSPENDED, 0);
    if (wxfic_thread == 0) {
        wxci_error(0, CREATE_THREAD_FAILED_TEXT);
        return;
    }
    SetThreadPriority(wxfic_thread, THREAD_PRIORITY_ABOVE_NORMAL);
    SetThreadPriorityBoost(wxfic_thread, TRUE);
    if (ResumeThread(wxfic_thread) == (unsigned long)-1) {
        wxci_error(0, RESUME_THREAD_FAILED_TEXT);
    }
}

// count a user in, and start WXFIC with the first
static void wxfic_enter(void)
{
    long users = _InterlockedIncrement(&wxfic_user_count);
    if (users == 1) {
        wxfic_create_lock();
        // @bug logic: wxfic_thread_quit stays 1 once WXFIC has ended, so when
        // it starts again its thread ends at once. a cache that wxFicCreateNw
        // then makes never fills, and wxFicDestroy waits for it for ever
        wxfic_create_thread();
        memset(wxfic_caches, 0, sizeof(wxfic_caches));
        wxci_handle_hook = wxfic_handle_hook;
        wxci_size_hook = wxfic_size_hook;
        wxci_open_hook = wxfic_open_hook;
    }
}

void wxFicInit(void)
{
    wxfic_enter();
}

WxFicCache *wxFicCreate(const char *dirname, int depth, void *memory, int size)
{
    WxFicCache *cache;
    wxfic_enter();
    wxfic_lock();
    cache = wxfic_new_cache(dirname, depth, memory, size);
    wxfic_unlock();
    if (cache == 0) {
        // @bug logic: the user is never counted out, so WXFIC never ends
        return 0;
    }
    cache->stat = WXFIC_STAT_LOADING;
    wxfic_fill_cache(cache);
    cache->current = cache->first;
    if (wxfic_filled_func != 0) {
        wxfic_filled_func(cache);
    }
    if (cache->stat != WXFIC_STAT_ERROR) {
        cache->stat = WXFIC_STAT_READY;
    }
    return cache;
}

WxFicCache *wxFicCreateNw(const char *dirname, int depth, void *memory,
                          int size)
{
    WxFicCache *cache;
    wxfic_enter();
    wxfic_lock();
    cache = wxfic_new_cache(dirname, depth, memory, size);
    wxfic_unlock();
    if (cache == 0) {
        // @bug logic: the user is never counted out, as in wxFicCreate
        return 0;
    }
    wxfic_lock();
    cache->stat = WXFIC_STAT_LOADING;
    cache->load_request = 1;
    wxfic_unlock();
    return cache;
}
