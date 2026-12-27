// the WXCI server starts and completes queued Xbox file reads

#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include <xbox.h>
#include "adx/cvfs.h"
#include "adx/sj.h"
#include "adx/wxci.h"
#include "xboxkrnl/rtl.h"
#include "adx/wxci/text.inc"

// unknown size sentinel, the largest whole-sector byte count that fits in a
// signed 64-bit integer
#define SIZE_UNKNOWN 0x7ffffffffffff800
// the player's soundtrack drive. a name there is a song's id in hexadecimal
#define SONG_DRIVE_LOWER 's'
#define SONG_DRIVE 'S'
#define SONG_ID_AT 3 // past the drive and its backslash
#define SONG_ID_DIGITS 8

typedef void (*WxCiIdleFunc)(int);
typedef BOOL (*WxCiReadFunc)(void *file, void *buffer, unsigned long length,
                             unsigned long *read, OVERLAPPED *overlapped);

// the calls in wxci_functions
void wxCiExecServer(void);
void wxCiEntryErrFunc(CvFsErrorFunc func, void *obj);
int wxCiGetFileSize(const char *fname);
WxCiHandle *wxCiOpen(const char *fname, void *dir, int rw);
void wxCiClose(WxCiHandle *handle);
int wxCiSeek(WxCiHandle *handle, int sct, int origin);
int wxCiTell(WxCiHandle *handle);
int wxCiReqRd(WxCiHandle *handle, int nsct, void *buf);
void wxCiStopTr(WxCiHandle *handle);
int wxCiGetStat(WxCiHandle *handle);
int wxCiGetSctLen(WxCiHandle *handle);
void wxCiSetSctLen(WxCiHandle *handle, int len);
int wxCiGetNumTr(WxCiHandle *handle);
int wxCiOptFn1(void *obj, int opt);

// @hack type: const char *const volatile instead of const char *const
const char *const volatile wxci_build = WXCI_BUILD_TEXT;

void *wxci_functions[sizeof(CvFsInterface) / sizeof(void *)] = {
#include "adx/wxci/wxci_functions.inc"
};

// the section of wxci_enter and wxci_leave. nothing sets it up
RTL_CRITICAL_SECTION wxci_sync_section = {0};

CvFsErrorFunc wxci_error_func = 0;

void *wxci_error_object = 0;

int wxci_sync_mode = 0;

// 1 while wxci_start_read runs its ReadFile
// @hack type: volatile int replaces a plain int
volatile int wxci_sync_reading = 0;

int wxci_abort = 0; // 1 fails the read that ends next. nothing sets it

// what the server calls once a pass leaves no file reading. nothing sets it
WxCiIdleFunc wxci_idle_func = 0;

WxCiHandleHook wxci_handle_hook = 0;

WxCiSizeHook wxci_size_hook = 0;

WxCiOpenHook wxci_open_hook = 0;

// optional ReadFile replacement for synchronous reads. always null here
WxCiReadFunc wxci_read_func = 0;

// wxci_enter and wxci_leave do nothing until it is above 0. nothing sets it
int wxci_sync_section_count = 0;

// @hack type: volatile int rather than a plain int
volatile int wxci_sync_section_depth = 0;

char wxci_error_text[WXCI_ERROR_TEXT_LEN];

WxCiHandle wxci_handles[WXCI_HANDLE_MAX];

char wxci_root[WXCI_FNAME_MAX];

static void wxci_enter(void)
{
    if (wxci_sync_section_count > 0) {
        RtlEnterCriticalSection(&wxci_sync_section);
        wxci_sync_section_depth++;
    }
}

void *wxCiGetInterface(void)
{
    return wxci_functions;
}

void wxCiInit(void)
{
    // @hack redundant: a read of wxci_build, whose value nothing uses
    wxci_build;
    memset(wxci_root, 0, sizeof(wxci_root));
    memset(wxci_handles, 0, sizeof(wxci_handles));
}

void wxci_full_name(char *full, const char *name)
{
    if (name == 0) {
        strcpy(full, wxci_root);
        return;
    }
    if (name[0] == '\0') {
        strcpy(full, wxci_root);
    } else if (name[0] == '\\') {
        full[0] = wxci_root[0];
        full[1] = wxci_root[1];
        full[2] = '\0';
    } else if (name[1] != ':') {
        strcpy(full, wxci_root);
    } else {
        full[0] = '\0';
    }
    strcat(full, name);
}

#define MSEC_PER_SEC 1000

// wait a millisecond on the performance counter, without sleeping
void wxci_spin_msec(void)
{
    LARGE_INTEGER start;
    LARGE_INTEGER now;
    LARGE_INTEGER frequency;
    int count = wxci_unlock_while_time_critical();
    QueryPerformanceCounter(&start);
    // @hack spelling: the first iteration is written out before the while loop
    count += wxci_unlock_while_time_critical();
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    frequency.QuadPart /= MSEC_PER_SEC;
    while (now.QuadPart - start.QuadPart <= frequency.QuadPart &&
           now.QuadPart > start.QuadPart) {
        count += wxci_unlock_while_time_critical();
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        frequency.QuadPart /= MSEC_PER_SEC;
    }
    wxci_lock_again(count);
}

// clear reading once handle's read has ended, and set bytes to what it read. a
// read that failed is reported, and leaves the handle CVFS_STAT_ERROR
void wxci_check_read(WxCiHandle *handle)
{
    unsigned long transferred;
    unsigned long error;
    if (wxci_sync_mode == 0) {
        if (GetOverlappedResult(handle->file, &handle->overlapped, &transferred,
                                FALSE) == 0) {
            error = GetLastError();
            switch (error) {
            case ERROR_HANDLE_EOF:
                wxci_error(0, CHECK_READ_EOF_TEXT);
                handle->stat = CVFS_STAT_ERROR;
                break;
            case ERROR_OPERATION_ABORTED:
                wxci_error(0, CHECK_READ_ABORTED_TEXT);
                handle->stat = CVFS_STAT_ERROR;
                break;
            case ERROR_IO_INCOMPLETE:
            case ERROR_IO_PENDING:
                break;
            default:
                sprintf(wxci_error_text, CHECK_READ_FAILED_TEXT, error);
                wxci_error(0, wxci_error_text);
                handle->stat = CVFS_STAT_ERROR;
                break;
            }
            if (handle->stat == CVFS_STAT_ERROR) {
                handle->reading = 0;
            }
        } else {
            // @hack spelling: clear reading in each arm rather than once
            // after them
            if (wxci_abort == 1) {
                handle->stat = CVFS_STAT_ERROR;
                handle->reading = 0;
                wxci_abort = 0;
            } else {
                handle->bytes = transferred;
                handle->reading = 0;
            }
        }
    } else {
        handle->reading = wxci_sync_reading;
    }
}

int wxci_is_transferring(void)
{
    int i;
    for (i = 0; i < WXCI_HANDLE_MAX; i++) {
        if (wxci_handles[i].used != 0 &&
            wxci_handles[i].stat == CVFS_STAT_READING) {
            return 1;
        }
    }
    return 0;
}

void wxCiEntryErrFunc(CvFsErrorFunc func, void *obj)
{
    wxci_error_func = func;
    wxci_error_object = obj;
}

WxCiHandle *wxci_find_free_handle(void)
{
    WxCiHandle *handle = 0;
    int i;
    for (i = 0; i < WXCI_HANDLE_MAX; i++) {
        if (wxci_handles[i].used == 0) {
            handle = &wxci_handles[i];
            break;
        }
    }
    return handle;
}

// put handle in use at its file's start. its size must be set
void wxci_reset_handle(WxCiHandle *handle)
{
    if (handle->overlapped.hEvent != 0) {
        CloseHandle(handle->overlapped.hEvent);
    }
    handle->sector_size = CVFS_DEFAULT_SCT_LEN;
    handle->sectors =
        (handle->size + CVFS_DEFAULT_SCT_LEN - 1) / CVFS_DEFAULT_SCT_LEN;
    handle->position = 0;
    handle->buffer = 0;
    handle->request = 0;
    handle->transferred = 0;
    handle->stat = CVFS_STAT_STOP;
    handle->start_request = 0;
    handle->reading = 0;
    memset(&handle->overlapped, 0, sizeof(handle->overlapped));
    handle->overlapped.hEvent = CreateEventA(0, TRUE, FALSE, 0);
    handle->used = 1;
}

void wxci_free_handle(WxCiHandle *handle)
{
    if (handle->overlapped.hEvent != 0) {
        CloseHandle(handle->overlapped.hEvent);
    }
    memset(handle, 0, sizeof(*handle));
}

int wxCiSeek(WxCiHandle *handle, int sct, int origin)
{
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    sj_lock();
    if (origin == CVFS_SEEK_SET) {
        handle->position = sct;
    } else if (origin == CVFS_SEEK_END) {
        handle->position = handle->sectors + sct;
    } else if (origin == CVFS_SEEK_CUR) {
        handle->position += sct;
    }
    handle->position = min(handle->position, handle->sectors);
    handle->position = max(handle->position, 0);
    sj_unlock();
    return handle->position;
}

int wxCiTell(WxCiHandle *handle)
{
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    return handle->position;
}

#define READ_WAITS 25000 // the longest wait for a read, in milliseconds

// wait for handle's read to end. a read that takes longer than READ_WAITS is
// reported, and failed
void wxci_wait_read(WxCiHandle *handle)
{
    int i;
    for (i = 0; i < READ_WAITS; i++) {
        if (handle->reading == 0) {
            return;
        }
        wxci_check_read(handle);
        wxci_spin_msec();
    }
    // @bug logic: the last pass can finish a read after the final check of the
    // reading flag, so even a completed read can report failure
    wxci_error(0, WAIT_READ_TIMEOUT_TEXT);
    sj_lock();
    handle->stat = CVFS_STAT_ERROR;
    handle->reading = 0;
    sj_unlock();
}

int wxCiGetStat(WxCiHandle *handle)
{
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    return handle->stat;
}

int wxCiGetSctLen(WxCiHandle *handle)
{
    if (handle == 0) {
        wxci_error(0, GET_SCT_LEN_NULL_TEXT);
        return 0;
    }
    return handle->sector_size;
}

#define SCT_LEN_UNIT 32 // what a sector's bytes should be a multiple of

// round the position down to the new sector boundary. transferred still counts
// bytes, now calculated from the requested sectors and new sector size
void wxCiSetSctLen(WxCiHandle *handle, int len)
{
    __int64 offset;
    if (handle == 0) {
        wxci_error(0, SET_SCT_LEN_NULL_TEXT);
        return;
    }
    // @bug logic: testing the previous sector size lets a misaligned len
    // through and prevents any subsequent correction
    if (handle->sector_size % SCT_LEN_UNIT != 0) {
        wxci_error(0, SET_SCT_LEN_SIZE_TEXT);
        return;
    }
    offset = (__int64)handle->position * handle->sector_size;
    handle->sector_size = len;
    handle->sectors = (handle->size + (len - 1)) / len;
    handle->position = offset / len;
    handle->transferred = (__int64)handle->request * len;
}

int wxCiGetNumTr(WxCiHandle *handle)
{
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    return (int)handle->transferred;
}

// parse SONG_ID_DIGITS hex digits. only 0 through 9 and lowercase a through f
// are valid. all other characters, including uppercase letters, count as 16
unsigned int wxci_hex_value(const char *text)
{
    char digits[] = HEX_DIGITS_TEXT;
    unsigned int value = 0;
    unsigned int i;
    unsigned int j;
    for (i = 0; i < SONG_ID_DIGITS; i++) {
        value <<= 4;
        for (j = 0; j < sizeof(digits) - 1; j++) {
            if (text[i] == digits[j]) {
                break;
            }
        }
        value += j;
    }
    return value;
}

// return null after a report when the song can't be opened
void *wxci_open_song(const char *name)
{
    void *file;
    unsigned int song = wxci_hex_value(name + SONG_ID_AT);
    if (wxci_sync_mode == 0) {
        file = XOpenSoundtrackSong(song, TRUE);
    } else {
        file = XOpenSoundtrackSong(song, FALSE);
    }
    if (file == INVALID_HANDLE_VALUE) {
        sprintf(wxci_error_text, OPEN_SONG_FAILED_TEXT, name, GetLastError());
        wxci_error(0, wxci_error_text);
        return 0;
    }
    return file;
}

void wxCiSetRootDir(const char *root)
{
    char name[WXCI_FNAME_MAX];
    int length;
    memset(name, 0, sizeof(name));
    if (root != 0) {
        sprintf(name, COPY_FORMAT_TEXT, root);
    }
    length = strlen(name);
    if (length == 0) {
        name[0] = '\\';
        name[1] = '\0';
    }
    memset(wxci_root, 0, sizeof(wxci_root));
    if (name[1] == ':' && length > 1) {
        strcpy(wxci_root, name);
    } else {
        if (name[0] == '\\') {
            sprintf(wxci_root, DEFAULT_DRIVE_TEXT);
        } else {
            sprintf(wxci_root, DEFAULT_ROOT_TEXT);
        }
        strcat(wxci_root, name);
    }
    if (wxci_root[strlen(wxci_root) - 1] != '\\') {
        strcat(wxci_root, SEPARATOR_TEXT);
    }
}

void wxci_error(void *handle, const char *msg)
{
    if (wxci_error_func != 0) {
        wxci_error_func(wxci_error_object, msg, handle);
    }
}

void wxCiGetFullName(char *full, const char *name)
{
    wxci_full_name(full, name);
}

void wxci_leave(void)
{
    if (wxci_sync_section_count > 0) {
        // @bug logic: an unmatched leave sets the depth to -1. the next enter
        // then reaches zero, so its matching leave fails and the section stays
        // locked. wxci_sync_section_count stays zero in this build
        if (--wxci_sync_section_depth < 0) {
            wxci_error(0, LEAVE_UNENTERED_TEXT);
            return;
        }
        RtlLeaveCriticalSection(&wxci_sync_section);
    }
}

static BOOL wxci_read_file(void *file, void *buffer, unsigned long length,
                           unsigned long *read, OVERLAPPED *overlapped)
{
    BOOL ok;
    if (wxci_read_func != 0) {
        ok = wxci_read_func(file, buffer, length, read, overlapped);
    } else {
        ok = ReadFile(file, buffer, length, read, overlapped);
    }
    return ok;
}

// start a read or run it to completion in wxci_sync_mode. return the ReadFile
// result. ERROR_IO_PENDING indicates a pending read. other errors are reported
// and set CVFS_STAT_ERROR
int wxci_start_read(WxCiHandle *handle)
{
    LARGE_INTEGER offset;
    unsigned long read;
    int ok;
    sj_lock();
    handle->start_request = 0;
    handle->reading = 1;
    wxci_sync_reading = 1;
    sj_unlock();
    // @hack spelling: each arm sets offset, although one assignment is enough
    if (wxci_sync_mode == 0) {
        offset.QuadPart = handle->offset;
        handle->overlapped.Offset = offset.u.LowPart;
        handle->overlapped.OffsetHigh = offset.u.HighPart;
        ok = ReadFile(handle->file, handle->buffer, handle->bytes, 0,
                      &handle->overlapped);
    } else {
        offset.QuadPart = handle->offset;
        wxci_enter();
        SetFilePointer(handle->file, offset.u.LowPart, &offset.u.HighPart,
                       FILE_BEGIN);
        wxci_leave();
        ok = wxci_read_file(handle->file, handle->buffer, handle->bytes, &read,
                            0);
        if (ok != 0 && read == 0) {
            wxci_error(0, START_READ_PAST_END_TEXT);
            handle->stat = CVFS_STAT_ERROR;
        }
        handle->bytes = read;
    }
    wxci_sync_reading = 0;
    if (ok == 0) {
        unsigned long error;
        sj_lock();
        error = GetLastError();
        switch (error) {
        case ERROR_HANDLE_EOF:
            wxci_error(0, START_READ_EOF_TEXT);
            handle->stat = CVFS_STAT_ERROR;
            break;
        case ERROR_INVALID_HANDLE:
            wxci_error(0, START_READ_HANDLE_TEXT);
            handle->stat = CVFS_STAT_ERROR;
            break;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_INVALID_USER_BUFFER:
            wxci_error(0, START_READ_TOO_MANY_TEXT);
            handle->stat = CVFS_STAT_ERROR;
            break;
        case ERROR_READ_FAULT:
            wxci_error(0, START_READ_FAULT_TEXT);
            handle->stat = CVFS_STAT_ERROR;
            break;
        case ERROR_IO_PENDING:
            break;
        default:
            sprintf(wxci_error_text, START_READ_FAILED_TEXT, error);
            wxci_error(0, wxci_error_text);
            handle->stat = CVFS_STAT_ERROR;
            break;
        }
        if (handle->stat == CVFS_STAT_ERROR) {
            handle->reading = 0;
        }
        sj_unlock();
    }
    return ok;
}

void wxCiStopTr(WxCiHandle *handle)
{
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return;
    }
    if (handle->stat == CVFS_STAT_STOP) {
        return;
    }
    if (handle->stat == CVFS_STAT_READING) {
        wxci_wait_read(handle);
        handle->stat = CVFS_STAT_STOP;
    }
    handle->start_request = 0;
}

// open a file or song by its full name. a failure is reported and gives null
void *wxci_open_file(const char *name)
{
    void *file;
    int count = wxci_unlock_while_time_critical();
    if (name[0] == SONG_DRIVE_LOWER || name[0] == SONG_DRIVE) {
        file = wxci_open_song(name);
        wxci_lock_again(count);
        return file;
    }
    if (wxci_sync_mode == 0) {
        file = CreateFileA(name, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING |
                               FILE_FLAG_RANDOM_ACCESS,
                           0);
    } else {
        wxci_enter();
        file =
            CreateFileA(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        0, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, 0);
        wxci_leave();
    }
    if (file == INVALID_HANDLE_VALUE) {
        sprintf(wxci_error_text, OPEN_FILE_FAILED_TEXT, name, GetLastError());
        wxci_error(0, wxci_error_text);
        wxci_lock_again(count);
        return 0;
    }
    wxci_lock_again(count);
    return file;
}

void wxci_close_file(void *file)
{
    int count = wxci_unlock_while_time_critical();
    wxci_enter();
    CloseHandle(file);
    wxci_leave();
    wxci_lock_again(count);
}

// return the size of a file that isn't open, or SIZE_UNKNOWN for a song. a file
// that isn't found is reported, and gives 0
__int64 wxci_find_file_size(const char *name)
{
    WIN32_FIND_DATAA data;
    void *find;
    __int64 size;
    int count = wxci_unlock_while_time_critical();
    if (name[0] == SONG_DRIVE_LOWER || name[0] == SONG_DRIVE) {
        // @bug logic: this return skips wxci_lock_again. count can only be 0,
        // so no lock is lost
        return SIZE_UNKNOWN;
    }
    wxci_enter();
    find = FindFirstFileA(name, &data);
    wxci_leave();
    if (find == INVALID_HANDLE_VALUE) {
        sprintf(wxci_error_text, FILE_SIZE_OPEN_FAILED_TEXT, name);
        wxci_error(0, wxci_error_text);
        wxci_lock_again(count);
        return 0;
    }
    wxci_enter();
    CloseHandle(find);
    wxci_leave();
    size = ((__int64)data.nFileSizeHigh << 32) + data.nFileSizeLow;
    wxci_lock_again(count);
    return size;
}

__int64 wxci_open_file_size(void *file)
{
    unsigned long high;
    unsigned long low;
    wxci_enter();
    low = GetFileSize(file, &high);
    wxci_leave();
    return ((__int64)high << 32) + low;
}

// start the read that a request asked for, or end one that is done, and clear
// the rest of its last sector. a handle that another thread is at work on is
// left to it
void wxci_exec_handle(WxCiHandle *handle)
{
    int rest;
    if (wxci_test_and_set(&handle->busy) == 0) {
        return;
    }
    if (handle->stat == CVFS_STAT_READING) {
        if (handle->start_request == 1) {
            wxci_start_read(handle);
        }
        if (handle->reading == 1) {
            wxci_check_read(handle);
            if (handle->reading == 0 && handle->stat != CVFS_STAT_ERROR) {
                sj_lock();
                rest = handle->bytes % handle->sector_size;
                if (rest != 0) {
                    memset((char *)handle->buffer + handle->bytes, 0,
                           handle->sector_size - rest);
                }
                handle->transferred =
                    (__int64)handle->request * handle->sector_size;
                handle->position += handle->request;
                handle->stat = CVFS_STAT_READEND;
                sj_unlock();
            }
        }
    }
    handle->busy = 0;
}

void wxCiExecServer(void)
{
    int i;
    for (i = 0; i < WXCI_HANDLE_MAX; i++) {
        if (wxci_handles[i].used == 1) {
            wxci_exec_handle(&wxci_handles[i]);
        }
    }
    if (wxci_is_transferring() == 0 && wxci_idle_func != 0) {
        wxci_idle_func(0);
    }
}

// return a file's size by its full name, asking the size hook first
__int64 wxci_get_file_size(const char *name)
{
    __int64 size = -1;
    if (wxci_size_hook != 0) {
        size = wxci_size_hook(name);
    }
    if (size < 0) {
        size = wxci_find_file_size(name);
        if (size < 0) {
            size = SIZE_UNKNOWN;
        }
    }
    return size;
}

// the size is cut to an int, so a song's comes back negative
int wxCiGetFileSize(const char *fname)
{
    char full[WXCI_FNAME_MAX];
    if (fname == 0) {
        wxci_error(0, GET_FILE_SIZE_NULL_FNAME_TEXT);
        return 0;
    }
    wxci_full_name(full, fname);
    return (int)wxci_get_file_size(full);
}

static __forceinline void wxci_count_sectors(WxCiHandle *handle)
{
    handle->sectors = (int)(handle->size / handle->sector_size);
    if (handle->size % handle->sector_size != 0) {
        handle->sectors++;
    }
}

#define DRIVE_Z 'z'

// WXCI_KIND_DRIVE_Z reports a missing file on Z even if the original path opens
// successfully
WxCiHandle *wxCiOpen(const char *fname, void *dir, int rw)
{
    char full[WXCI_FNAME_MAX];
    __int64 size;
    int hook_size;
    int kind;
    WxCiHandle *handle;
    void *hook_file;
    void *file;
    char drive;
    if (fname == 0) {
        wxci_error(0, OPEN_NULL_FNAME_TEXT);
        return 0;
    }
    if (rw != CVFS_OPEN_READ) {
        wxci_error(0, OPEN_RW_TEXT);
        return 0;
    }
    kind = 0;
    handle = wxci_find_free_handle();
    if (handle == 0) {
        wxci_error(0, OPEN_NO_HANDLE_TEXT);
        return 0;
    }
    memset(handle, 0, sizeof(*handle));
    wxci_full_name(full, fname);
    strcpy(handle->name, full);
    hook_file = 0;
    if (wxci_open_hook != 0) {
        hook_file = wxci_open_hook(full, &hook_size, &kind);
        size = hook_size;
    }
    if (hook_file == 0) {
        file = 0;
        size = SIZE_UNKNOWN;
    } else {
        file = hook_file;
        handle->from_hook = 1;
    }
    if (kind == WXCI_KIND_DRIVE_Z) {
        file = 0;
        handle->kind = WXCI_KIND_DRIVE_Z;
        handle->from_hook = 0;
    }
    handle->file = file;
    handle->size = size;
    wxci_reset_handle(handle);
    if (handle->file == 0) {
        if (handle->kind == WXCI_KIND_DRIVE_Z) {
            drive = handle->name[0];
            handle->name[0] = DRIVE_Z;
            handle->file = wxci_open_file(handle->name);
            handle->name[0] = drive;
        }
        if (handle->file == 0) {
            handle->file = wxci_open_file(handle->name);
        }
        if (handle->file == 0) {
            // @hack redundant: stat and busy, which wxci_free_handle clears
            handle->stat = CVFS_STAT_ERROR;
            handle->busy = 0;
            wxci_free_handle(handle);
            return 0;
        }
        handle->size = wxci_open_file_size(handle->file);
        wxci_count_sectors(handle);
    }
    return handle;
}

// what a read without buffering must keep to, in bytes
#define DISC_SCT_LEN 2048
#define BUFFER_ALIGN 4
#define REQUEST_SCT_MAX 512 // the most sectors that a request reads

// only one file can have a pending read. while busy, positive sector requests
// return zero without changing state. a zero-sector request sets
// CVFS_STAT_READEND. a read at EOF does the same unless the handle is in
// CVFS_STAT_ERROR
int wxCiReqRd(WxCiHandle *handle, int nsct, void *buf)
{
    __int64 offset;
    int bytes;
    if (handle == 0) {
        wxci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    if (nsct < 0) {
        wxci_error(handle, REQ_RD_NEGATIVE_NSCT_TEXT);
        return 0;
    }
    if (nsct == 0) {
        handle->stat = CVFS_STAT_READEND;
        return 0;
    }
    sj_lock();
    if (wxci_is_transferring() == 1) {
        sj_unlock();
        return 0;
    }
    // wxCiOpen has set the size, so neither test is ever true
    if (handle->size == SIZE_UNKNOWN) {
        handle->size = wxci_get_file_size(handle->name);
        wxci_count_sectors(handle);
    }
    if (handle->size == SIZE_UNKNOWN) {
        nsct = 0;
    }
    handle->buffer = buf;
    handle->transferred = 0;
    handle->request = min(nsct, handle->sectors - handle->position);
    handle->request = min(handle->request, REQUEST_SCT_MAX);
    offset = (__int64)handle->position * handle->sector_size;
    bytes = handle->sector_size * handle->request;
    if (bytes == 0) {
        if (handle->stat != CVFS_STAT_ERROR) {
            handle->stat = CVFS_STAT_READEND;
        }
        sj_unlock();
        return 0;
    }
    handle->offset = offset;
    handle->bytes = bytes;
    handle->stat = CVFS_STAT_READING;
    handle->start_request = 1;
    handle->reading = 0;
    sj_unlock();
    // @bug logic: the server already has the request and can start the read
    // even if the following checks reject it
    if (wxci_sync_mode == 0) {
        if (bytes % DISC_SCT_LEN != 0 || bytes < 0) {
            wxci_error(0, REQ_RD_SIZE_TEXT);
            return 0;
        }
        if (offset % DISC_SCT_LEN != 0) {
            wxci_error(0, REQ_RD_OFFSET_TEXT);
            return 0;
        }
        if ((int)buf & (BUFFER_ALIGN - 1)) {
            wxci_error(0, REQ_RD_ALIGNMENT_TEXT);
            return 0;
        }
    }
    if (buf == 0) {
        wxci_error(handle, REQ_RD_NULL_BUF_TEXT);
        return 0;
    }
    return handle->request;
}

void wxci_close(WxCiHandle *handle)
{
    if (handle->from_hook == 0 && handle->file != 0) {
        wxci_close_file(handle->file);
        handle->file = 0;
    }
    sj_lock();
    // @hack redundant: the store to used, which wxci_free_handle clears
    handle->used = 0;
    wxci_free_handle(handle);
    sj_unlock();
}

#define FINISH_PASSES 25000 // maximum server passes during wxCiFinish

void wxCiFinish(void)
{
    int pass;
    int i;
    for (pass = 0; pass < FINISH_PASSES; pass++) {
        wxCiExecServer();
        for (i = 0; i < WXCI_HANDLE_MAX; i++) {
            if (wxci_handles[i].used != 0) {
                break;
            }
        }
        if (i == WXCI_HANDLE_MAX) {
            break;
        }
    }
    if (pass == FINISH_PASSES) {
        wxci_error(0, FINISH_TIMEOUT_TEXT);
    }
}

// obj is a handle, or for the options 203 and 205 a file's name. CVFS itself
// asks only for CVFS_OPT_FULL_NAME, which gets -1
int wxCiOptFn1(void *obj, int opt)
{
    WxCiHandle *handle = obj;
    switch (opt) {
    case CVFS_OPT_FILE_SIZE:
        return (int)handle->size;
    case CVFS_OPT_NUM_TR_HIGH:
        return (int)((unsigned __int64)handle->transferred >> 32);
    case CVFS_OPT_NUM_TR:
        return (int)handle->transferred;
    case 202:
    case 204:
        return 0;
    case 203:
        return wxCiGetFileSize(obj);
    case 205:
        return wxCiGetFileSize(obj);
    case 299:
        return 1;
    }
    return -1;
}

void wxCiClose(WxCiHandle *handle)
{
    if (handle == 0) {
        return;
    }
    wxCiStopTr(handle);
    if (handle->from_hook == 0) {
        wxci_close(handle);
        return;
    }
    if (handle->used == 1) {
        // @hack redundant: the store to used, which wxci_free_handle clears
        handle->used = 0;
        wxci_free_handle(handle);
    }
}
