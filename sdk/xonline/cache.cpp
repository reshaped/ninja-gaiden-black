// the file behind a cache and the requests that read and write it. positions in
// the file count data bytes only and skip the signature in each sector

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include <xonline.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/io_task.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/users.h"
#include "xonline/cache/text.inc"

#define XO_CACHE_SIGNATURE_SIZE (XO_CACHE_SECTOR_SIZE - XO_CACHE_SECTOR_DATA)
#define XO_CACHE_BUFFER_DATA (XO_CACHE_BUFFER_SECTORS * XO_CACHE_SECTOR_DATA)
#define XO_CACHE_DATA_MARKS 2 // one before an entry's data, and one after
#define XO_CACHE_PATH_SIZE 100

// the allocations' tags
#define XO_CACHE_TAG 0x8012
#define XO_CACHE_REQUEST_TAG 0x8011
#define XO_CACHE_BUFFER_TAG 0x13

// a sector of a cache's file
struct XoCacheSector {
    BYTE data[XO_CACHE_SECTOR_DATA];
    BYTE signature[XO_CACHE_SIGNATURE_SIZE];
};

#pragma pack(push, 1)
// what comes before each entry's key
struct XoCacheKeyHead {
    BYTE mark; // its data's, or XO_CACHE_FREE
    DWORD serial; // the header's next_serial as the key was written
};
// how the journal begins. a key, its data and an end mark follow
struct XoCacheJournalHead {
    BYTE mark; // XO_CACHE_FREE where the journal is free
    DWORD entry; // the index of the entry the journal copies
};
#pragma pack(pop)

// the bytes of the journal's head and end mark
#define XO_CACHE_JOURNAL_EXTRA (sizeof(XoCacheJournalHead) + sizeof(BYTE))

const XoCacheLayout xo_cache_layouts[XO_CACHES] = {
#include "xonline/cache/xo_cache_layouts.inc"
};

static HRESULT xo_file_write_start(CXo *xo, XoFileTask *task)
{
    return xo->file_task_start(task, FALSE);
}

// the service a cache's path names: service_name where that is GSRV, and
// the empty string for any other
static const char *xo_cache_service(const CXo *xo)
{
    return *(const DWORD *)xo->service_name == XO_SERVICE_GSRV
               ? xo->service_name
               : "";
}

// the bytes of data a journal entry takes
static DWORD xo_cache_journal_entry_size(const CXoCache *cache)
{
    return xo_cache_layouts[cache->index].key_size +
           xo_cache_layouts[cache->index].data_size + XO_CACHE_JOURNAL_EXTRA;
}

// the byte range [start, end] includes both endpoints
static __forceinline void xo_cache_range_set(XoCacheRange *range, DWORD n,
                                             DWORD start, DWORD end)
{
    range->sector = start / XO_CACHE_SECTOR_DATA;
    range->offset = start % XO_CACHE_SECTOR_DATA;
    range->end_sector = end / XO_CACHE_SECTOR_DATA;
    range->end_offset = end % XO_CACHE_SECTOR_DATA;
    range->entry = n;
    range->remaining = end - start + 1;
}

// the bytes of data an entry takes: its data and two marks, rounded up to
// whole sectors
static __forceinline DWORD xo_cache_data_span(const CXoCache *cache)
{
    DWORD size = xo_cache_layouts[cache->index].data_size + XO_CACHE_DATA_MARKS;
    if (size % XO_CACHE_SECTOR_DATA != 0) {
        size = (size / XO_CACHE_SECTOR_DATA + 1) * XO_CACHE_SECTOR_DATA;
    }
    return size;
}

static __forceinline DWORD xo_cache_entry_data_offset(const CXoCache *cache,
                                                      DWORD n)
{
    return n * xo_cache_data_span(cache) + cache->data_offset;
}

// move position's start past the XO_CACHE_BUFFER_SECTORS sectors it
// begins with. where position ends within them, it returns FALSE and
// leaves position as it was
static BOOL xo_cache_seek_next_sectors(CXoCache *cache)
{
    if (cache->position.end_sector - cache->position.sector <
        XO_CACHE_BUFFER_SECTORS) {
        return FALSE;
    }
    cache->position.sector += XO_CACHE_BUFFER_SECTORS;
    cache->position.offset = 0;
    return TRUE;
}

XONLINETASK_HANDLE CXo::cache_open_task(CXoCache *cache)
{
    return cache->open_task;
}

// @hack spelling: XoCacheRange spells out its copy constructor and assignment
// operator. the compiler would generate both
XoCacheRange::XoCacheRange(const XoCacheRange &other)
{
    sector = other.sector;
    offset = other.offset;
    end_sector = other.end_sector;
    end_offset = other.end_offset;
    entry = other.entry;
    remaining = other.remaining;
}

XoCacheRange &XoCacheRange::operator=(const XoCacheRange &other)
{
    if (&other != this) {
        sector = other.sector;
        offset = other.offset;
        end_sector = other.end_sector;
        end_offset = other.end_offset;
        entry = other.entry;
        remaining = other.remaining;
    }
    return *this;
}

void XoCacheRange::advance(DWORD count)
{
    offset += count;
    while (offset >= XO_CACHE_SECTOR_DATA) {
        offset -= XO_CACHE_SECTOR_DATA;
        sector++;
    }
    remaining -= count;
}

void XoCacheRange::retreat(DWORD count)
{
    if (count > end_offset) {
        end_offset += XO_CACHE_SECTOR_DATA;
        end_sector--;
    }
    end_offset -= count;
    remaining -= count;
}

void XoCacheRange::rebase_tail(DWORD count)
{
    end_sector -= sector;
    sector = 0;
    end_sector -= count;
    offset = 0;
    remaining = end_sector * XO_CACHE_SECTOR_DATA + end_offset + 1;
}

void XoCacheRange::rebase_head(DWORD count)
{
    end_sector -= sector;
    sector = 0;
    remaining += (count - end_sector) * XO_CACHE_SECTOR_DATA - end_offset - 1;
    end_offset = XO_CACHE_SECTOR_DATA - 1;
    end_sector = count - 1;
}

// the mark in the cache's buffer at its position
static inline BYTE &xo_cache_position_mark(CXoCache *cache)
{
    return cache->buffer[cache->position.sector * XO_CACHE_SECTOR_SIZE +
                         cache->position.offset];
}

void CXoCacheRequest::set_up(XoCacheRequestKind kind, const BYTE *key,
                             const BYTE *data, XoCacheItem *item, BOOL flush)
{
    this->kind = kind;
    this->key = key;
    this->data = data;
    this->item = item;
    this->flush = flush;
    result = XONLINETASK_S_RUNNING;
    state = XO_CACHE_STATE_NEW;
    task = 0;
}

// return the file task result or E_FAIL if a successful transfer moved a
// different number of bytes than expected
HRESULT CXoCacheRequest::check_transferred(DWORD expected)
{
    DWORD transferred = 0;
    HRESULT hr = xo->file_task_results((XoFileTask *)task, &transferred, 0);
    if (hr >= 0 && transferred != expected) {
        hr = E_FAIL;
    }
    return hr;
}

void CXoCacheRequest::task_clear_and_release_cache()
{
    task = 0;
    if (cache != 0) {
        cache->busy = FALSE;
    }
}

// if the cache is busy, finish the pending task and clear busy. for updates,
// follow the cache request to its underlying task
void CXoCacheRequest::finish()
{
    if (cache != 0 && cache->busy) {
        XONLINETASK_HANDLE pending = task;
        if (pending != 0) {
            if (state < XO_CACHE_STATE_READING ||
                state > XO_CACHE_STATE_READING_TAIL) {
                pending = cache->request.task;
            }
            if (pending != 0) {
                do {
                    result = xo->task_continue(pending);
                } while (result == XONLINETASK_S_RUNNING);
            }
        }
        cache->busy = FALSE;
    }
}

void CXoCache::close()
{
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    if (buffer != 0) {
        if (from_heap) {
            xo->heap_free(buffer);
        } else {
            xo->mem_free(buffer, XO_CACHE_BUFFER_TAG);
        }
    }
    xo->caches[index] = 0;
    if (from_heap) {
        xo->heap_free(this);
    } else {
        xo->mem_free(this, XO_CACHE_TAG);
    }
}

// FALSE where the journal has no entry n
BOOL CXoCache::seek_journal_entry(DWORD n)
{
    if (n < header->journal_entries) {
        DWORD start =
            xo_cache_journal_entry_size(this) * n + sizeof(XoCacheHeader);
        DWORD end = start + xo_cache_journal_entry_size(this) - 1;
        xo_cache_range_set(&position, n, start, end);
        return TRUE;
    }
    return FALSE;
}

// a key that would run past the end of its sector begins the next. FALSE
// where the cache has no entry n
BOOL CXoCache::seek_entry_key(DWORD n)
{
    if (n < header->entries) {
        DWORD size = xo_cache_layouts[index].key_size + sizeof(XoCacheKeyHead);
        DWORD start = entries_offset;
        DWORD offset = size * n;
        // left counts the data bytes remaining in the sector that holds start.
        // the keys that fit there whole take left - left % size of those bytes
        DWORD left = XO_CACHE_SECTOR_DATA - start % XO_CACHE_SECTOR_DATA;
        while (offset > left) {
            start += left;
            offset -= left - left % size;
            left = XO_CACHE_SECTOR_DATA;
        }
        if (left - offset >= size) {
            start += offset;
        } else {
            start += left;
        }
        DWORD end = start + size - 1;
        xo_cache_range_set(&position, n, start, end);
        return TRUE;
    }
    return FALSE;
}

// FALSE where the current entry is past the last
BOOL CXoCache::seek_entry_data()
{
    if (entry < header->entries) {
        DWORD start = xo_cache_entry_data_offset(this, entry);
        DWORD end = start + xo_cache_data_span(this) - 1;
        xo_cache_range_set(&position, entry, start, end);
        return TRUE;
    }
    return FALSE;
}

void CXoCache::sign_sectors(BYTE *buffer, DWORD first, DWORD last)
{
    XoCacheSector *sector = (XoCacheSector *)buffer;
    for (DWORD i = first; i <= last; i++) {
        BYTE digest[XC_SERVICE_DIGEST_SIZE];
        XcHMAC(XboxHDKey, sizeof(XboxHDKey), sector[i].data,
               sizeof(sector[i].data), 0, 0, digest);
        memcpy(sector[i].signature, digest, sizeof(sector[i].signature));
    }
}

// the sectors that size bytes of data take
DWORD CXoCache::sector_count(DWORD size)
{
    DWORD last = size - 1;
    DWORD count = last / XO_CACHE_SECTOR_DATA;
    // @bug logic: a size one past a multiple of XO_CACHE_SECTOR_DATA counts
    // a sector short. no layout gives such a size
    if (last % XO_CACHE_SECTOR_DATA) {
        count++;
    }
    return count;
}

// set where the keys and the data begin. the keys follow the journal, and
// a key never runs past the end of its sector. the data begins in the
// sector after the last key's
void CXoCache::place_entries()
{
    DWORD size = xo_cache_layouts[index].key_size + sizeof(XoCacheKeyHead);
    entries_offset = xo_cache_journal_entry_size(this) *
                         xo_cache_layouts[index].journal_entries +
                     sizeof(XoCacheHeader);
    DWORD left = XO_CACHE_SECTOR_DATA - entries_offset % XO_CACHE_SECTOR_DATA;
    if (left < size) {
        entries_offset += left;
        left = XO_CACHE_SECTOR_DATA;
    }
    data_offset = entries_offset;
    DWORD bytes = xo_cache_layouts[index].entries * size;
    while (bytes > left) {
        data_offset += left;
        bytes -= left - left % size;
        left = XO_CACHE_SECTOR_DATA;
    }
    data_offset += left;
}

// buffered gets position, cut to the sectors sector_buffer holds
void CXoCache::buffered_range(XoCacheRange *buffered)
{
    *buffered = position;
    if (buffered->end_sector - buffered->sector >= XO_CACHE_BUFFER_SECTORS) {
        buffered->end_sector = buffered->sector + XO_CACHE_BUFFER_SECTORS - 1;
        buffered->end_offset = XO_CACHE_SECTOR_DATA - 1;
    }
    buffered->remaining =
        (buffered->end_sector - buffered->sector) * XO_CACHE_SECTOR_DATA -
        buffered->offset + buffered->end_offset + 1;
}

// copy count bytes starting at the sector and offset specified by from.
// take_entry_data packs item->data in place, so the destination may overlap the
// source at a lower address
void CXoCache::read_from_sectors(BYTE *buffer, XoCacheRange *from, DWORD count,
                                 BYTE *to)
{
    DWORD chunk = XO_CACHE_SECTOR_DATA - from->offset;
    BYTE *data = buffer + from->sector * XO_CACHE_SECTOR_SIZE + from->offset;
    while (chunk < count) {
        memmove(to, data, chunk);
        count -= chunk;
        to += chunk;
        data += chunk + XO_CACHE_SIGNATURE_SIZE;
        chunk = XO_CACHE_SECTOR_DATA;
    }
    memmove(to, data, count);
}

// copy to->remaining bytes from the source to the specified sector and offset
// in buffer. return the next unread source byte
const BYTE *CXoCache::write_to_sectors(const BYTE *from, XoCacheRange *to,
                                       BYTE *buffer)
{
    DWORD count = to->remaining;
    DWORD chunk = XO_CACHE_SECTOR_DATA - to->offset;
    BYTE *data = buffer + to->sector * XO_CACHE_SECTOR_SIZE + to->offset;
    while (chunk < count) {
        memcpy(data, from, chunk);
        from += chunk;
        count -= chunk;
        data += chunk + XO_CACHE_SIGNATURE_SIZE;
        chunk = XO_CACHE_SECTOR_DATA;
    }
    memcpy(data, from, count);
    return from + count;
}

// the bytes a read of the current entry's data moves. data too large for
// sector_buffer is read in two. the first read fills item->data with as many
// whole sectors as fit there. the second, with tail, reads the rest into
// sector_buffer
DWORD CXoCache::bytes_to_read(XoCacheItem *item, BOOL tail)
{
    DWORD count;
    if (position.end_sector - position.sector >= XO_CACHE_BUFFER_SECTORS) {
        if (tail) {
            count = position.end_sector - position.sector -
                    item->data_size / XO_CACHE_SECTOR_SIZE + 1;
        } else {
            count = item->data_size / XO_CACHE_SECTOR_SIZE;
        }
    } else {
        count = position.end_sector - position.sector + 1;
    }
    return count * XO_CACHE_SECTOR_SIZE;
}

// copy the current entry's data, without its sectors' signatures, from the
// sectors read to item->data. sectors read into item->data itself are
// packed in place. where the data's two marks differ from each other or
// from mark, the key's, it clears item->found and returns E_FAIL
HRESULT CXoCache::take_entry_data(XoCacheItem *item)
{
    XoCacheRange at(position);
    BYTE *data = item->data;
    HRESULT hr = S_OK;
    BYTE start_mark, end_mark;
    if (position.end_sector - position.sector >= XO_CACHE_BUFFER_SECTORS) {
        at.rebase_head(item->data_size / XO_CACHE_SECTOR_SIZE);
        read_from_sectors(data, &at, sizeof(start_mark), &start_mark);
        at.advance(sizeof(start_mark));
        read_from_sectors(data, &at, at.remaining, data);
        data += at.remaining;
        at = position;
        at.rebase_tail(item->data_size / XO_CACHE_SECTOR_SIZE);
        read_from_sectors(sector_buffer, &at,
                          at.end_sector * XO_CACHE_SECTOR_DATA +
                              (item->data_size + sizeof(start_mark)) %
                                  XO_CACHE_SECTOR_DATA,
                          data);
        at.advance(at.remaining - 1);
        read_from_sectors(sector_buffer, &at, sizeof(end_mark), &end_mark);
    } else {
        at.end_sector -= at.sector;
        at.sector = 0;
        read_from_sectors(sector_buffer, &at, sizeof(start_mark), &start_mark);
        at.advance(sizeof(start_mark));
        read_from_sectors(sector_buffer, &at, item->data_size, data);
        at.advance(at.remaining - 1);
        read_from_sectors(sector_buffer, &at, sizeof(end_mark), &end_mark);
    }
    if (end_mark != start_mark || start_mark != mark) {
        item->found = FALSE;
        hr = E_FAIL;
    }
    return hr;
}

// check the signatures of the sectors that a read of the current entry's
// data gave, the second read with tail. a wrong one clears item->found and
// returns E_FAIL
HRESULT CXoCache::verify_sectors(XoCacheItem *item, BOOL tail)
{
    XoCacheRange at(position);
    BYTE *base = sector_buffer;
    if (position.end_sector - position.sector >= XO_CACHE_BUFFER_SECTORS) {
        if (!tail) {
            at.rebase_head(item->data_size / XO_CACHE_SECTOR_SIZE);
            base = item->data;
        } else {
            at.rebase_tail(item->data_size / XO_CACHE_SECTOR_SIZE);
        }
    } else {
        at.end_sector -= at.sector;
        at.sector = 0;
    }
    XoCacheSector *sector = (XoCacheSector *)base;
    // @bug logic: the loop ends before at.end_sector, which is at's last
    // sector and not the one past it. each read's last sector goes
    // unchecked, and data of a single sector isn't checked at all
    for (DWORD i = at.sector; i < at.end_sector; i++) {
        BYTE digest[XC_SERVICE_DIGEST_SIZE];
        XcHMAC(XboxHDKey, sizeof(XboxHDKey), sector[i].data,
               sizeof(sector[i].data), 0, 0, digest);
        if (memcmp(digest, sector[i].signature, sizeof(sector[i].signature)) !=
            0) {
            item->found = FALSE;
            return E_FAIL;
        }
    }
    return S_OK;
}

void CXoCache::write_start_mark(BYTE *buffer, XoCacheRange *at)
{
    mark = buffer[at->sector * XO_CACHE_SECTOR_SIZE + at->offset] + 1;
    if (mark == XO_CACHE_FREE) {
        mark = XO_CACHE_FREE + 1;
    }
    buffer[at->sector * XO_CACHE_SECTOR_SIZE + at->offset] = mark;
    at->advance(sizeof(mark));
}

void CXoCache::write_end_mark(BYTE *buffer, XoCacheRange *at)
{
    buffer[at->end_sector * XO_CACHE_SECTOR_SIZE + at->end_offset] = mark;
    at->retreat(sizeof(mark));
}

BOOL CXoCache::keys_match(const BYTE *key, const BYTE *stored)
{
    if (compare == 0) {
        int difference =
            memcmp(key, stored, xo_cache_layouts[index].compare_size);
        return difference == 0;
    }
    return compare(key, stored);
}

HRESULT CXo::cache_delete(DWORD index)
{
    CXoCache **slot = &caches[index];
    HRESULT hr = S_OK;
    if (*slot != 0) {
        (*slot)->close();
        // @hack redundant: the slot cleared, which close has cleared
        *slot = 0;
    }
    char path[XO_CACHE_PATH_SIZE];
    xo_snprintf(path, sizeof(path), CACHE_FILE_PATH_FORMAT_TEXT,
                xo_cache_service(this), index);
    STRING name;
    RtlInitAnsiString(&name, path);
    OBJECT_ATTRIBUTES attributes;
    attributes.RootDirectory = 0;
    attributes.ObjectName = &name;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    NTSTATUS status = NtDeleteFile(&attributes);
    if (!NT_SUCCESS(status)) {
        hr = HRESULT_FROM_WIN32(RtlNtStatusToDosError(status));
    }
    return hr;
}

HRESULT CXo::cache_close(CXoCache *cache)
{
    HRESULT hr = S_OK;
    if (cache->busy) {
        hr = E_FAIL;
    } else {
        cache->close();
    }
    return hr;
}

void CXo::cache_request_close(XONLINETASK_HANDLE task)
{
    CXoCacheRequest *request = (CXoCacheRequest *)task;
    request->finish();
    if (request->from_heap) {
        heap_free(request);
    } else {
        mem_free(request, XO_CACHE_REQUEST_TAG);
    }
}

// sign the buffer and write it at file offset zero
static __forceinline HRESULT xo_cache_write_start(CXoCacheRequest *request)
{
    CXoCache *cache = request->cache;
    LARGE_INTEGER offset;
    offset.QuadPart = 0;
    XoFileTask *file_task = &cache->file_task;
    request->task = &file_task->context;
    DWORD sectors = cache->sectors;
    cache->sign_sectors(cache->buffer, 0, sectors - 1);
    cache->xo->file_task_init(cache->file, cache->buffer,
                              sectors * XO_CACHE_SECTOR_SIZE, offset,
                              cache->event, file_task);
    return xo_file_write_start(cache->xo, file_task);
}

HRESULT CXoCacheRequest::start_save()
{
    HRESULT hr = xo_cache_write_start(this);
    if (hr < 0) {
        task = 0;
        state = XO_CACHE_STATE_DONE;
        result = hr;
    } else {
        state = XO_CACHE_STATE_WRITING;
    }
    return hr;
}

HRESULT CXoCacheRequest::continue_save()
{
    if (state != XO_CACHE_STATE_DONE) {
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            state = XO_CACHE_STATE_DONE;
            if (result >= 0) {
                HRESULT hr =
                    check_transferred(cache->sectors * XO_CACHE_SECTOR_SIZE);
                if (hr < 0) {
                    result = hr;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task_clear_and_release_cache();
        }
    }
    return result;
}

// @hack link: continue_format repeats continue_save, though both request kinds
// could call continue_save. the duplicate keeps the two cases in
// cache_request_continue separate
HRESULT CXoCacheRequest::continue_format()
{
    if (state != XO_CACHE_STATE_DONE) {
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            state = XO_CACHE_STATE_DONE;
            if (result >= 0) {
                HRESULT hr =
                    check_transferred(cache->sectors * XO_CACHE_SECTOR_SIZE);
                if (hr < 0) {
                    result = hr;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task_clear_and_release_cache();
        }
    }
    return result;
}

// start_save, but a write that can't start closes the cache
HRESULT CXoCacheRequest::start_save_and_close()
{
    HRESULT hr = xo_cache_write_start(this);
    if (hr < 0) {
        cache->close();
        cache = 0;
        state = XO_CACHE_STATE_DONE;
        result = hr;
        task = 0;
    } else {
        state = XO_CACHE_STATE_WRITING;
    }
    return hr;
}

// the cache closes once the write ends, however it ends
HRESULT CXoCacheRequest::continue_save_and_close()
{
    if (state != XO_CACHE_STATE_DONE) {
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            state = XO_CACHE_STATE_DONE;
            if (result >= 0) {
                HRESULT hr =
                    check_transferred(cache->sectors * XO_CACHE_SECTOR_SIZE);
                if (hr < 0) {
                    result = hr;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task_clear_and_release_cache();
            cache->close();
            cache = 0;
        }
    }
    return result;
}

// the cache's own request runs this for an update, which holds the cache. its
// end leaves the cache busy, as those of continue_save_entry_key and
// continue_save_entry_data do
HRESULT CXoCacheRequest::continue_save_journal()
{
    if (state != XO_CACHE_STATE_DONE) {
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            state = XO_CACHE_STATE_DONE;
            if (result >= 0) {
                HRESULT hr = check_transferred(
                    cache->sector_count(cache->entries_offset) *
                    XO_CACHE_SECTOR_SIZE);
                if (hr < 0) {
                    result = hr;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task = 0;
        }
    }
    return result;
}

HRESULT CXoCacheRequest::continue_save_entry_key()
{
    if (state != XO_CACHE_STATE_DONE) {
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            state = XO_CACHE_STATE_DONE;
            if (result >= 0) {
                HRESULT hr = check_transferred(XO_CACHE_SECTOR_SIZE);
                if (hr < 0) {
                    result = hr;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task = 0;
        }
    }
    return result;
}

HRESULT CXoCacheRequest::check_sectors_read(BOOL tail)
{
    HRESULT hr = check_transferred(cache->bytes_to_read(item, tail));
    if (hr >= 0) {
        hr = cache->verify_sectors(item, tail);
    }
    return hr;
}

// clear the buffer and write its header, with the journal and entries free
void CXoCache::format()
{
    memset(buffer, 0, sectors * XO_CACHE_SECTOR_SIZE);
    header->entries = xo_cache_layouts[index].entries;
    header->journal_entries = xo_cache_layouts[index].journal_entries;
    header->key_size = xo_cache_layouts[index].key_size;
    header->compare_size = xo_cache_layouts[index].compare_size;
    header->data_size = xo_cache_layouts[index].data_size;
    header->next_serial = 1;
    for (DWORD i = 0; i < header->journal_entries; i++) {
        seek_journal_entry(i);
        xo_cache_position_mark(this) = XO_CACHE_FREE;
    }
    for (DWORD i = 0; i < header->entries; i++) {
        seek_entry_key(i);
        xo_cache_position_mark(this) = XO_CACHE_FREE;
    }
}

// open the cache's file, or make it, and the caches' directory where that
// is missing. the last error is ERROR_ALREADY_EXISTS where the file was
// there
HRESULT CXoCache::open_file()
{
    HRESULT hr = S_OK;
    const char *service = xo_cache_service(xo);
    char path[XO_CACHE_PATH_SIZE];
    xo_snprintf(path, sizeof(path), CACHE_FILE_PATH_FORMAT_TEXT, service,
                index);
    BOOL retry;
    do {
        retry = FALSE;
        STRING name;
        RtlInitAnsiString(&name, path);
        OBJECT_ATTRIBUTES attributes;
        attributes.RootDirectory = 0;
        attributes.ObjectName = &name;
        attributes.Attributes = OBJ_CASE_INSENSITIVE;
        IO_STATUS_BLOCK io_status;
        NTSTATUS status = NtCreateFile(
            &file,
            GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE | FILE_READ_ATTRIBUTES,
            &attributes, &io_status, 0, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ,
            FILE_OPEN_IF,
            FILE_NO_INTERMEDIATE_BUFFERING | FILE_SYNCHRONOUS_IO_NONALERT |
                FILE_NON_DIRECTORY_FILE);
        if (file == INVALID_HANDLE_VALUE) {
            if (status == STATUS_OBJECT_PATH_NOT_FOUND) {
                // @hack redundant: xo_cache_service looks up the service a
                // second time. the service found for path is enough
                service = xo_cache_service(xo);
                char directory[XO_CACHE_PATH_SIZE];
                xo_snprintf(directory, sizeof(directory),
                            CACHE_DIRECTORY_PATH_FORMAT_TEXT, service);
                RtlInitAnsiString(&name, directory);
                attributes.RootDirectory = 0;
                attributes.ObjectName = &name;
                attributes.Attributes = OBJ_CASE_INSENSITIVE;
                HANDLE handle;
                status = NtCreateFile(
                    &handle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes,
                    &io_status, 0, FILE_ATTRIBUTE_NORMAL,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE,
                    FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT |
                        FILE_OPEN_FOR_BACKUP_INTENT);
                if (NT_SUCCESS(status)) {
                    NtClose(handle);
                    retry = TRUE;
                } else {
                    hr = HRESULT_FROM_WIN32(RtlNtStatusToDosError(status));
                }
            } else {
                hr = HRESULT_FROM_WIN32(RtlNtStatusToDosError(status));
            }
        } else if (io_status.Information == FILE_OPENED) {
            // @bug logic: a file made here leaves the last error as it was.
            // where that was ERROR_ALREADY_EXISTS, start_open reads the new,
            // empty file. a read that starts and then fails also fails the
            // open. one that comes back short formats the file with its length
            // never set
            SetLastError(ERROR_ALREADY_EXISTS);
        }
    } while (retry);
    return hr;
}

// the sectors of the whole file, to the end of the last entry's data
DWORD CXoCache::file_sectors()
{
    DWORD size = data_offset;
    if (xo_cache_layouts[index].data_size != 0) {
        size =
            xo_cache_entry_data_offset(this, xo_cache_layouts[index].entries);
    }
    return sector_count(size);
}

HRESULT CXoCache::validate_file_or_set_length(BOOL *invalid)
{
    *invalid = TRUE;
    DWORD size = GetFileSize(file, 0);
    DWORD length = file_sectors() * XO_CACHE_SECTOR_SIZE;
    if (size != length) {
        return xo->file_size_set(file, length);
    }
    if (header->entries == xo_cache_layouts[index].entries &&
        header->journal_entries == xo_cache_layouts[index].journal_entries &&
        header->key_size == xo_cache_layouts[index].key_size &&
        header->compare_size == xo_cache_layouts[index].compare_size &&
        header->data_size == xo_cache_layouts[index].data_size) {
        for (DWORD i = 0; i < sectors; i++) {
            // @hack spelling: the loop casts buffer to XoCacheSector * on every
            // pass. one cast before the loop gives the same pointer
            XoCacheSector *sector = (XoCacheSector *)buffer;
            BYTE digest[XC_SERVICE_DIGEST_SIZE];
            XcHMAC(XboxHDKey, sizeof(XboxHDKey), sector[i].data,
                   sizeof(sector[i].data), 0, 0, digest);
            if (memcmp(digest, sector[i].signature,
                       sizeof(sector[i].signature)) != 0) {
                return S_OK;
            }
        }
        *invalid = FALSE;
    }
    return S_OK;
}

// look item's key up in the journal. a match makes the journal's entry the
// current one. it copies the stored key to item->key, with copy_key, and the
// data to item->data, where that is not null. a journal whose two marks
// differ, as a write cut short leaves them, is then freed and not found
BOOL CXoCache::find_journal_entry(BOOL copy_key, XoCacheItem *item)
{
    // @hack spelling: local key serves only the match, so item->key could
    // replace it. stored gets sector_buffer before the journal_entries test,
    // although setting it after the test is enough
    BYTE *key = item->key;
    item->found = FALSE;
    BYTE *stored = sector_buffer;
    if (xo_cache_layouts[index].journal_entries == 0) {
        return FALSE;
    }
    seek_journal_entry(0);
    if (xo_cache_position_mark(this) != XO_CACHE_FREE) {
        read_from_sectors(buffer, &position,
                          sizeof(XoCacheJournalHead) +
                              xo_cache_layouts[index].key_size,
                          stored);
        stored += sizeof(XoCacheJournalHead);
        item->found = keys_match(key, stored);
        if (item->found) {
            if (copy_key) {
                memcpy(item->key, stored, xo_cache_layouts[index].key_size);
            }
            BYTE start_mark, end_mark;
            read_from_sectors(buffer, &position, sizeof(start_mark),
                              &start_mark);
            position.advance(sizeof(start_mark));
            read_from_sectors(buffer, &position, sizeof(entry), (BYTE *)&entry);
            item->data_pending = TRUE;
            position.advance(sizeof(entry) + xo_cache_layouts[index].key_size);
            if (xo_cache_layouts[index].data_size > 0) {
                if (item->data != 0) {
                    read_from_sectors(buffer, &position, item->data_size,
                                      item->data);
                    item->data_pending = FALSE;
                }
            } else {
                item->data_pending = FALSE;
            }
            position.advance(xo_cache_layouts[index].data_size);
            read_from_sectors(buffer, &position, sizeof(end_mark), &end_mark);
            if (start_mark != end_mark) {
                item->found = FALSE;
                seek_journal_entry(0);
                xo_cache_position_mark(this) = XO_CACHE_FREE;
            }
        }
    }
    journal_found = item->found;
    return item->found;
}

#define XO_CACHE_SERIAL_MAX 0xffffffff

// look item's key up among the entries' keys, from the first entry with
// first, else from the one after the current entry. where it is missing, the
// current entry becomes the one to write it in: the first free entry, or
// else the one with the lowest serial number
BOOL CXoCache::find_entry(BOOL copy_key, XoCacheItem *item, BOOL first)
{
    DWORD lowest = XO_CACHE_SERIAL_MAX;
    BOOL free_found = FALSE;
    XoCacheRange chosen;
    BYTE *key = item->key;
    item->found = FALSE;
    if (first == TRUE) {
        entry = 0;
    } else {
        entry++;
    }
    for (DWORD n = entry; n < xo_cache_layouts[index].entries && !item->found;
         n++) {
        seek_entry_key(n);
        if (xo_cache_position_mark(this) == XO_CACHE_FREE) {
            if (!free_found) {
                chosen = position;
                free_found = TRUE;
            }
        } else {
            BYTE *stored = sector_buffer;
            read_from_sectors(buffer, &position,
                              sizeof(XoCacheKeyHead) +
                                  xo_cache_layouts[index].key_size,
                              stored);
            BYTE *stored_key = stored + sizeof(XoCacheKeyHead);
            item->found = keys_match(key, stored_key);
            if (item->found) {
                entry = position.entry;
                if (copy_key) {
                    memcpy(item->key, stored_key,
                           xo_cache_layouts[index].key_size);
                }
                item->data_pending = xo_cache_layouts[index].data_size > 0;
            } else if (!free_found) {
                DWORD serial = ((XoCacheKeyHead *)stored)->serial;
                if (lowest > serial) {
                    chosen = position;
                    lowest = serial;
                } else if (serial >= header->next_serial) {
                    // @bug logic: a serial not below next_serial is taken for
                    // one from before next_serial wrapped, and so for the
                    // oldest. a flush cut short between the key's write and the
                    // header's leaves such a serial on the newest entry, which
                    // is then the first written over. with lowest 0, only
                    // another such entry takes its place
                    chosen = position;
                    lowest = 0;
                }
            }
        }
    }
    if (!item->found) {
        position = chosen;
        entry = position.entry;
    }
    return item->found;
}

HRESULT CXoCache::start_read_sectors(XoCacheRange *at, XoFileTask *task)
{
    LARGE_INTEGER offset;
    offset.QuadPart = at->sector * XO_CACHE_SECTOR_SIZE;
    xo->file_task_init(file, sector_buffer,
                       (at->end_sector - at->sector + 1) * XO_CACHE_SECTOR_SIZE,
                       offset, event, task);
    return xo->file_task_start(task, TRUE);
}

// copy the next part of the entry into buffer at the specified sector and
// offset. return the next unread position in from. mark_pending adds a leading
// mark. if last is set and the remaining sectors fit, write the end mark and
// clear the padding
const BYTE *CXoCache::write_entry_data(const BYTE *from, XoCacheRange *at,
                                       DWORD buffer_sectors, BOOL last,
                                       BYTE *buffer)
{
    BOOL marked = FALSE;
    if (mark_pending) {
        write_start_mark(buffer, at);
        mark_pending = FALSE;
        marked = TRUE;
    }
    if (last && position.end_sector - position.sector < buffer_sectors) {
        write_end_mark(buffer, at);
        // @bug logic: each memset below counts bytes of data, but buffer
        // holds a signature after each sector's. the clear stops
        // XO_CACHE_SIGNATURE_SIZE bytes short of the end mark for each sector
        // after the first. what it misses past the data keeps what
        // sector_buffer held, and goes to the file
        if (marked) {
            memset(buffer + sizeof(mark), 0, at->remaining);
            at->remaining =
                xo_cache_layouts[index].data_size % XO_CACHE_BUFFER_DATA;
        } else {
            memset(buffer, 0, at->remaining);
            at->remaining = (xo_cache_layouts[index].data_size + sizeof(mark)) %
                            XO_CACHE_BUFFER_DATA;
        }
    }
    return write_to_sectors(from, at, buffer);
}

// write key over the entry's in buffer, with mark and the next serial number
void CXoCache::write_entry_key(const BYTE *key)
{
    seek_entry_key(entry);
    XoCacheKeyHead *head =
        (XoCacheKeyHead *)(buffer + position.sector * XO_CACHE_SECTOR_SIZE +
                           position.offset);
    head->mark = mark;
    memcpy(head + 1, key, xo_cache_layouts[index].key_size);
    DWORD serial = header->next_serial++;
    head->serial = serial;
}

// write key in the buffer, and start writing its one sector to the file
HRESULT CXoCache::save_entry_key(const BYTE *key, XoFileTask *task)
{
    write_entry_key(key);
    sign_sectors(buffer, position.sector, position.end_sector);
    LARGE_INTEGER offset;
    offset.QuadPart = position.sector * XO_CACHE_SECTOR_SIZE;
    xo->file_task_init(file, buffer + position.sector * XO_CACHE_SECTOR_SIZE,
                       XO_CACHE_SECTOR_SIZE, offset, event, task);
    return xo->file_task_start(task, FALSE);
}

// return E_FAIL if the key of the current entry no longer matches item.
// otherwise set mark to the mark in the key and start reading the entry data.
// data that fits goes whole into sector_buffer. for data that doesn't fit, the
// first sectors go into item->data
HRESULT CXoCache::start_read_entry(XoCacheItem *item, XoFileTask *task)
{
    BYTE *stored = sector_buffer;
    seek_entry_key(entry);
    read_from_sectors(buffer, &position,
                      sizeof(XoCacheKeyHead) + xo_cache_layouts[index].key_size,
                      stored);
    if (!keys_match(item->key, stored + sizeof(XoCacheKeyHead))) {
        return E_FAIL;
    }
    mark = ((XoCacheKeyHead *)stored)->mark;
    seek_entry_data();
    LARGE_INTEGER offset;
    offset.QuadPart = position.sector * XO_CACHE_SECTOR_SIZE;
    DWORD count = position.end_sector - position.sector;
    BYTE *to = stored;
    if (count >= XO_CACHE_BUFFER_SECTORS) {
        count = item->data_size / XO_CACHE_SECTOR_SIZE;
        to = item->data;
    } else {
        count++;
    }
    xo->file_task_init(file, to, count * XO_CACHE_SECTOR_SIZE, offset, event,
                       task);
    return xo->file_task_start(task, TRUE);
}

// start reading the entry's data sectors after those read into item->data
HRESULT CXoCache::start_read_tail(XoCacheItem *item, XoFileTask *task)
{
    LARGE_INTEGER offset;
    offset.QuadPart =
        (position.sector + item->data_size / XO_CACHE_SECTOR_SIZE) *
        XO_CACHE_SECTOR_SIZE;
    xo->file_task_init(file, sector_buffer,
                       (position.end_sector - position.sector -
                        item->data_size / XO_CACHE_SECTOR_SIZE + 1) *
                           XO_CACHE_SECTOR_SIZE,
                       offset, event, task);
    return xo->file_task_start(task, TRUE);
}

// copy the current entry's index, key and data into the journal in the
// buffer, with a new mark. without data the journal keeps the data it
// had
void CXoCache::write_journal_entry(const BYTE *key, const BYTE *data)
{
    if (xo_cache_layouts[index].journal_entries == 0) {
        return;
    }
    seek_journal_entry(0);
    XoCacheRange *at = &position;
    XoCacheJournalHead *head =
        (XoCacheJournalHead *)(buffer + at->sector * XO_CACHE_SECTOR_SIZE +
                               at->offset);
    write_start_mark(buffer, at);
    head->entry = entry;
    at->advance(sizeof(head->entry));
    position.remaining = xo_cache_layouts[index].key_size;
    write_to_sectors(key, at, buffer);
    if (data != 0) {
        at->advance(xo_cache_layouts[index].key_size);
        position.remaining = xo_cache_layouts[index].data_size + sizeof(mark);
        write_end_mark(buffer, at);
        write_to_sectors(data, at, buffer);
    } else {
        // @hack redundant: at's start moved on by the data's size, though
        // write_end_mark uses only at's end
        at->advance(xo_cache_layouts[index].data_size);
        write_end_mark(buffer, at);
    }
}

// free the current entry's key in the buffer, and the journal where the
// last search found the key there. entry becomes the count of entries
void CXoCache::free_entry()
{
    seek_entry_key(entry);
    xo_cache_position_mark(this) = XO_CACHE_FREE;
    if (xo_cache_layouts[index].journal_entries != 0 && journal_found) {
        seek_journal_entry(0);
        xo_cache_position_mark(this) = XO_CACHE_FREE;
    }
    entry = xo_cache_layouts[index].entries;
}

HRESULT CXo::cache_save(CXoCache *cache, CXoCacheRequest *request)
{
    if (cache->busy) {
        return E_FAIL;
    }
    request->set_up(XO_CACHE_REQUEST_SAVE, 0, 0, 0, TRUE);
    HRESULT hr = request->start_save();
    if (hr >= 0) {
        cache->busy = TRUE;
    }
    return hr;
}

HRESULT CXo::cache_lookup(CXoCache *cache, XoCacheItem *item)
{
    HRESULT hr = S_OK;
    if (cache->busy) {
        hr = E_FAIL;
    } else {
        cache->busy = TRUE;
        if (!cache->find_journal_entry(TRUE, item)) {
            cache->find_entry(TRUE, item, TRUE);
        }
        if (item->found && !item->data_pending) {
            cache->write_journal_entry(item->key, item->data);
        }
        cache->busy = FALSE;
    }
    return hr;
}

HRESULT CXo::cache_remove(CXoCache *cache, XoCacheItem *item)
{
    HRESULT hr = S_OK;
    if (cache->busy) {
        hr = E_FAIL;
    } else {
        cache->busy = TRUE;
        BOOL found = cache->find_journal_entry(FALSE, item);
        if (!found) {
            found = cache->find_entry(FALSE, item, TRUE);
        }
        if (found) {
            cache->free_entry();
        }
        cache->busy = FALSE;
    }
    return hr;
}

HRESULT CXo::cache_save_and_close(CXoCache *cache, CXoCacheRequest *request)
{
    if (cache->busy) {
        while (task_continue(&request->context) == XONLINETASK_S_RUNNING)
            ;
    }
    // @bug memory: start_save_and_close reads through a null cache where
    // request is an open that failed. continue_open has then closed and
    // freed the cache, and set request->cache to null
    request->set_up(XO_CACHE_REQUEST_SAVE_AND_CLOSE, 0, 0, 0, TRUE);
    HRESULT hr = request->start_save_and_close();
    if (hr >= 0) {
        cache->busy = TRUE;
    }
    return hr;
}

HRESULT CXoCacheRequest::start_retrieve()
{
    task = &cache->file_task.context;
    HRESULT hr = cache->start_read_entry(item, &cache->file_task);
    if (hr < 0) {
        task = 0;
        result = hr;
        state = XO_CACHE_STATE_DONE;
    } else {
        state = XO_CACHE_STATE_READING;
    }
    return hr;
}

// data larger than sector_buffer is read in two, and the first read's
// sectors are checked before the second starts. the data is taken once the
// last read is checked, and the journal copies it. a failed check, or a
// second read that can't start, frees the entry.
// @hack spelling: gotos where early returns could clear the task and
// release the cache on failure, with one free_entry after the tests
HRESULT CXoCacheRequest::continue_retrieve()
{
    HRESULT hr = S_OK;
    if (state == XO_CACHE_STATE_DONE) {
        return result;
    }
    result = xo->task_continue(task);
    if (result == XONLINETASK_S_RUNNING) {
        goto done;
    }
    if (result < 0) {
        state = XO_CACHE_STATE_DONE;
        goto done;
    }
    if (state == XO_CACHE_STATE_READING_TAIL) {
        state = XO_CACHE_STATE_DONE;
    }
    if (state == XO_CACHE_STATE_READING) {
        if (cache->position.end_sector - cache->position.sector >=
            XO_CACHE_BUFFER_SECTORS) {
            hr = check_sectors_read(FALSE);
            if (hr < 0) {
                goto bad;
            }
            task = &cache->file_task.context;
            hr = cache->start_read_tail(item, &cache->file_task);
            if (hr < 0) {
                goto bad;
            }
            result = XONLINETASK_S_RUNNING;
            state = XO_CACHE_STATE_READING_TAIL;
        } else {
            state = XO_CACHE_STATE_DONE;
        }
    }
    if (state == XO_CACHE_STATE_DONE) {
        hr = check_sectors_read(TRUE);
        if (hr >= 0) {
            hr = cache->take_entry_data(item);
        }
        if (hr < 0) {
        bad:
            cache->free_entry();
        } else {
            cache->write_journal_entry(item->key, item->data);
        }
    }
    if (hr < 0) {
        result = hr;
        state = XO_CACHE_STATE_DONE;
    }
done:
    if (state == XO_CACHE_STATE_DONE) {
        task_clear_and_release_cache();
    }
    return result;
}

HRESULT CXoCacheRequest::start_format()
{
    cache->format();
    HRESULT hr = xo_cache_write_start(this);
    if (hr < 0) {
        task = 0;
        state = XO_CACHE_STATE_DONE;
        result = hr;
    } else {
        state = XO_CACHE_STATE_WRITING;
    }
    return hr;
}

// write key and data into the journal, and start writing the sectors from
// the header to the journal's end
HRESULT CXoCacheRequest::start_save_journal()
{
    cache->write_journal_entry(key, data);
    // @hack spelling: this->cache is copied into a local, cache, only after
    // write_journal_entry. using the member throughout is enough
    CXoCache *cache = this->cache;
    LARGE_INTEGER offset;
    offset.QuadPart = 0;
    XoFileTask *file_task = &cache->file_task;
    task = &file_task->context;
    DWORD sectors = cache->sector_count(cache->entries_offset);
    cache->sign_sectors(cache->buffer, 0, sectors - 1);
    cache->xo->file_task_init(cache->file, cache->buffer,
                              sectors * XO_CACHE_SECTOR_SIZE, offset,
                              cache->event, file_task);
    HRESULT hr = xo_file_write_start(cache->xo, file_task);
    if (hr < 0) {
        task = 0;
        result = hr;
        state = XO_CACHE_STATE_DONE;
    } else {
        state = XO_CACHE_STATE_WRITING;
    }
    return hr;
}

HRESULT CXoCacheRequest::start_save_entry_key()
{
    task = &cache->file_task.context;
    HRESULT hr = cache->save_entry_key(key, &cache->file_task);
    if (hr < 0) {
        task = 0;
        result = hr;
        state = XO_CACHE_STATE_DONE;
    } else {
        state = XO_CACHE_STATE_WRITING;
    }
    return hr;
}

HRESULT CXoCache::set_file_length()
{
    return xo->file_size_set(file, file_sectors() * XO_CACHE_SECTOR_SIZE);
}

// copy the next part of an entry's data from *data into sector_buffer, and
// start writing it to the sectors at covers. *data moves past what was
// copied
HRESULT CXoCache::start_write_data_sectors(const XoCacheRange *at,
                                           const BYTE **data, XoFileTask *task)
{
    LARGE_INTEGER offset;
    offset.QuadPart = at->sector * XO_CACHE_SECTOR_SIZE;
    DWORD count = at->end_sector - at->sector + 1;
    XoCacheRange buffered(*at);
    buffered.end_sector -= buffered.sector;
    buffered.sector = 0;
    *data = write_entry_data(*data, &buffered, XO_CACHE_BUFFER_SECTORS, TRUE,
                             sector_buffer);
    // unreachable because entry data starts in the sector after the buffer
    if (at->sector == sectors - 1) {
        memcpy(buffer + at->sector * XO_CACHE_SECTOR_SIZE + at->offset,
               sector_buffer + at->offset, XO_CACHE_SECTOR_DATA - at->offset);
    }
    sign_sectors(sector_buffer, 0, count - 1);
    xo->file_task_init(file, sector_buffer, count * XO_CACHE_SECTOR_SIZE,
                       offset, event, task);
    return xo_file_write_start(xo, task);
}

HRESULT CXo::cache_retrieve(CXoCache *cache, CXoCacheRequest *request,
                            XoCacheItem *item)
{
    if (cache->busy) {
        return E_FAIL;
    }
    request->set_up(XO_CACHE_REQUEST_RETRIEVE, 0, 0, item, TRUE);
    HRESULT hr = request->start_retrieve();
    if (hr >= 0) {
        cache->busy = TRUE;
    }
    return hr;
}

HRESULT CXo::cache_save_journal(CXoCache *cache, CXoCacheRequest *request,
                                const BYTE *key, const BYTE *data)
{
    request->set_up(XO_CACHE_REQUEST_SAVE_JOURNAL, key, data, 0, TRUE);
    return request->start_save_journal();
}

HRESULT CXo::cache_save_entry_key(CXoCache *cache, CXoCacheRequest *request,
                                  const BYTE *key)
{
    request->set_up(XO_CACHE_REQUEST_SAVE_ENTRY_KEY, key, 0, 0, TRUE);
    return request->start_save_entry_key();
}

// read the existing cache file. if the file is new or the read fails to start,
// set the file size and proceed with formatting
HRESULT CXoCacheRequest::start_open()
{
    HRESULT hr = cache->open_file();
    if (hr >= 0) {
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CXoCache *cache = this->cache;
            XoFileTask *file_task = &cache->file_task;
            task = &file_task->context;
            LARGE_INTEGER offset;
            offset.QuadPart = 0;
            cache->xo->file_task_init(cache->file, cache->buffer,
                                      cache->sectors * XO_CACHE_SECTOR_SIZE,
                                      offset, cache->event, file_task);
            hr = cache->xo->file_task_start(file_task, TRUE);
            if (hr >= 0) {
                state = XO_CACHE_STATE_READING;
                goto done;
            }
        }
        hr = cache->set_file_length();
        if (hr >= 0) {
            set_up(XO_CACHE_REQUEST_FORMAT, 0, 0, 0, TRUE);
            hr = start_format();
        }
    }
done:
    if (hr < 0) {
        state = XO_CACHE_STATE_DONE;
        result = hr;
    }
    if (state == XO_CACHE_STATE_DONE) {
        task = 0;
    }
    return hr;
}

// a file read short, or whose length, header or signatures are wrong, is
// formatted: the request goes on as a format. a read that fails, or a
// format that can't start, closes the cache and sets cache to null
HRESULT CXoCacheRequest::continue_open()
{
    if (state == XO_CACHE_STATE_DONE) {
        cache->busy = FALSE;
        return result;
    }
    result = xo->task_continue(task);
    if (result != XONLINETASK_S_RUNNING) {
        state = XO_CACHE_STATE_DONE;
        if (result >= 0) {
            // @hack redundant: invalid initialized before validation sets it
            BOOL invalid = FALSE;
            if (check_transferred(cache->sectors * XO_CACHE_SECTOR_SIZE) < 0 ||
                cache->validate_file_or_set_length(&invalid) < 0 || invalid) {
                // @hack redundant: task cleared, which set_up clears
                task = 0;
                set_up(XO_CACHE_REQUEST_FORMAT, 0, 0, 0, TRUE);
                start_format();
            }
        }
    }
    if (state == XO_CACHE_STATE_DONE) {
        task_clear_and_release_cache();
        if (result < 0 && cache != 0) {
            cache->close();
            cache = 0;
        }
    }
    return result;
}

// an update waits on its cache's own request to write the data, where the
// entries have data. with flush it then writes the key, and then the
// journal where the cache has one. without flush the key and the journal
// go into the buffer only
HRESULT CXoCacheRequest::continue_update()
{
    HRESULT hr = S_OK;
    if (state == XO_CACHE_STATE_DONE) {
        cache->busy = FALSE;
        return result;
    }
    result = xo->task_continue(task);
    // @bug logic: a failure of the cache's own request leaves state as it
    // was, and the cache busy. each continue then returns the failure, and
    // the calls that test busy fail with E_FAIL until the update's task is
    // closed
    if (result != XONLINETASK_S_RUNNING && result >= 0) {
        // @hack redundant: task cleared, which every path after it sets
        task = 0;
        if (state == XO_CACHE_STATE_SAVING_DATA) {
            if (flush == TRUE) {
                task = &cache->request.context;
                hr = xo->cache_save_entry_key(cache, &cache->request, key);
                if (hr >= 0) {
                    result = XONLINETASK_S_RUNNING;
                    state = XO_CACHE_STATE_SAVING_KEY;
                }
            } else {
                cache->write_entry_key(key);
                cache->write_journal_entry(key, data);
                result = XONLINETASK_S_SUCCESS;
                state = XO_CACHE_STATE_DONE;
            }
        } else if (state == XO_CACHE_STATE_SAVING_KEY) {
            if (xo_cache_layouts[cache->index].journal_entries != 0) {
                task = &cache->request.context;
                hr = xo->cache_save_journal(cache, &cache->request, key, data);
                if (hr >= 0) {
                    result = XONLINETASK_S_RUNNING;
                    state = XO_CACHE_STATE_SAVING_JOURNAL;
                }
            } else {
                state = XO_CACHE_STATE_DONE;
            }
        } else {
            state = XO_CACHE_STATE_DONE;
        }
        if (hr < 0) {
            result = hr;
            state = XO_CACHE_STATE_DONE;
        }
    }
    if (state == XO_CACHE_STATE_DONE) {
        task_clear_and_release_cache();
    }
    return result;
}

// start writing the sectors at covers, or reading them first where at covers
// only part of one. that read never runs: entries' data takes whole sectors
HRESULT CXoCacheRequest::start_data_step(XoCacheRange *at)
{
    HRESULT hr;
    if (at->offset == 0 && at->end_offset == XO_CACHE_SECTOR_DATA - 1) {
        hr = cache->start_write_data_sectors(at, &data, (XoFileTask *)task);
        state = XO_CACHE_STATE_WRITING;
    } else {
        hr = cache->start_read_sectors(at, (XoFileTask *)task);
        state = XO_CACHE_STATE_READING;
    }
    return hr;
}

HRESULT CXoCacheRequest::start_save_entry_data()
{
    XoCacheRange at;
    cache->buffered_range(&at);
    cache->mark_pending = TRUE;
    task = &cache->file_task.context;
    HRESULT hr = start_data_step(&at);
    if (hr < 0) {
        result = hr;
        state = XO_CACHE_STATE_DONE;
        task = 0;
    }
    return hr;
}

// write the entry's data a sector_buffer at a time
HRESULT CXoCacheRequest::continue_save_entry_data()
{
    XoCacheRange at;
    HRESULT hr;
    if (state != XO_CACHE_STATE_DONE) {
        cache->buffered_range(&at);
        result = xo->task_continue(task);
        if (result != XONLINETASK_S_RUNNING) {
            if (result < 0) {
                state = XO_CACHE_STATE_DONE;
            } else {
                hr = check_transferred((at.end_sector - at.sector + 1) *
                                       XO_CACHE_SECTOR_SIZE);
                if (hr >= 0) {
                    // @hack redundant: task = 0, as every path below sets it
                    task = 0;
                    if (state == XO_CACHE_STATE_READING) {
                        task = &cache->file_task.context;
                        hr = cache->start_write_data_sectors(&at, &data,
                                                             &cache->file_task);
                        if (hr >= 0) {
                            result = XONLINETASK_S_RUNNING;
                            state = XO_CACHE_STATE_WRITING;
                        }
                    } else if (xo_cache_seek_next_sectors(cache)) {
                        cache->buffered_range(&at);
                        task = &cache->file_task.context;
                        hr = start_data_step(&at);
                        if (hr >= 0) {
                            result = XONLINETASK_S_RUNNING;
                        }
                    } else {
                        state = XO_CACHE_STATE_DONE;
                    }
                }
                if (hr < 0) {
                    result = hr;
                    state = XO_CACHE_STATE_DONE;
                }
            }
        }
        if (state == XO_CACHE_STATE_DONE) {
            task = 0;
        }
    }
    return result;
}

HRESULT CXo::cache_request_continue(XONLINETASK_HANDLE task)
{
    CXoCacheRequest *request = (CXoCacheRequest *)task;
    HRESULT hr = S_OK;
    switch (request->kind) {
    case XO_CACHE_REQUEST_OPEN:
        hr = request->continue_open();
        break;
    case XO_CACHE_REQUEST_UPDATE:
        hr = request->continue_update();
        break;
    case XO_CACHE_REQUEST_SAVE:
        hr = request->continue_save();
        break;
    case XO_CACHE_REQUEST_RETRIEVE:
        hr = request->continue_retrieve();
        break;
    case XO_CACHE_REQUEST_FORMAT:
        hr = request->continue_format();
        break;
    case XO_CACHE_REQUEST_SAVE_AND_CLOSE:
        hr = request->continue_save_and_close();
        break;
    case XO_CACHE_REQUEST_SAVE_ENTRY_DATA:
        hr = request->continue_save_entry_data();
        break;
    case XO_CACHE_REQUEST_SAVE_ENTRY_KEY:
        hr = request->continue_save_entry_key();
        break;
    case XO_CACHE_REQUEST_SAVE_JOURNAL:
        hr = request->continue_save_journal();
        break;
    }
    return hr;
}

HRESULT CXo::cache_save_entry_data(CXoCache *cache, CXoCacheRequest *request,
                                   const BYTE *data)
{
    request->set_up(XO_CACHE_REQUEST_SAVE_ENTRY_DATA, 0, data, 0, TRUE);
    cache->seek_entry_data();
    return request->start_save_entry_data();
}

void CXoCacheRequest::init(CXoCache *cache, void *event, CXo *xo)
{
    memset(this, 0, sizeof(*this));
    this->cache = cache;
    this->xo = xo;
    xo->task_context_init(&context);
    context.continue_task = &CXo::cache_request_continue;
    context.close_task = &CXo::cache_request_close;
    context.event = event;
}

// find key's entry as a lookup does, or the entry to write it in, and start
// the first write. an update with nothing to write to the file ends at
// once, and sets the cache's event as file_task_start does at each start
HRESULT CXoCacheRequest::start_update()
{
    HRESULT hr = S_OK;
    XoCacheItem item;
    memset(&item, 0, sizeof(item));
    // the finds run without copy_key, and never write through item.key
    item.key = (BYTE *)key;
    // @hack redundant: position cleared, which the finds set
    memset(&cache->position, 0, sizeof(cache->position));
    if (!cache->find_journal_entry(FALSE, &item)) {
        cache->find_entry(FALSE, &item, TRUE);
    }
    task = &cache->request.context;
    if (xo_cache_layouts[cache->index].data_size != 0) {
        hr = xo->cache_save_entry_data(cache, &cache->request, data);
        state = XO_CACHE_STATE_SAVING_DATA;
    } else if (flush == TRUE) {
        hr = xo->cache_save_entry_key(cache, &cache->request, key);
        state = XO_CACHE_STATE_SAVING_KEY;
    } else {
        cache->write_entry_key(key);
        cache->write_journal_entry(key, data);
        result = XONLINETASK_S_SUCCESS;
        state = XO_CACHE_STATE_DONE;
        if (cache->event != 0) {
            SetEvent(cache->event);
        }
    }
    if (hr < 0) {
        result = hr;
        state = XO_CACHE_STATE_DONE;
    }
    if (state == XO_CACHE_STATE_DONE) {
        task = 0;
    }
    return hr;
}

HRESULT CXoCache::init(DWORD index, XoCacheCompare compare, void *event,
                       CXo *xo)
{
    HRESULT hr = S_OK;
    file = INVALID_HANDLE_VALUE;
    this->index = index;
    this->compare = compare;
    this->event = event;
    this->xo = xo;
    request.init(this, event, xo);
    // @hack redundant: entry cleared, which cache_open allocates zeroed
    entry = 0;
    place_entries();
    DWORD count = sector_count(data_offset);
    if (from_heap) {
        buffer = (BYTE *)xo->heap_alloc(count * XO_CACHE_SECTOR_SIZE,
                                        XO_CACHE_BUFFER_TAG);
    } else {
        buffer = (BYTE *)xo->mem_alloc(count * XO_CACHE_SECTOR_SIZE,
                                       XO_CACHE_BUFFER_TAG);
    }
    if (buffer == 0) {
        hr = E_OUTOFMEMORY;
    } else {
        sectors = count;
        header = (XoCacheHeader *)buffer;
    }
    return hr;
}

HRESULT CXo::cache_open(DWORD index, XoCacheCompare compare, void *event,
                        BOOL from_heap, CXoCache **cache,
                        XONLINETASK_HANDLE *task)
{
    CXoCache *opened;
    CXoCacheRequest *request = 0;
    HRESULT hr;
    *cache = 0;
    *task = 0;
    if (from_heap) {
        opened = (CXoCache *)heap_alloc_zero(sizeof(CXoCache), XO_CACHE_TAG);
    } else {
        opened = (CXoCache *)mem_alloc_zero(sizeof(CXoCache), XO_CACHE_TAG);
    }
    caches[index] = opened;
    if (opened == 0) {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    opened->from_heap = from_heap;
    hr = opened->init(index, compare, event, this);
    if (hr < 0) {
        goto failed;
    }
    if (from_heap) {
        request = (CXoCacheRequest *)heap_alloc(sizeof(CXoCacheRequest),
                                                XO_CACHE_REQUEST_TAG);
    } else {
        request = (CXoCacheRequest *)mem_alloc(sizeof(CXoCacheRequest),
                                               XO_CACHE_REQUEST_TAG);
    }
    if (request == 0) {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    request->init(opened, event, this);
    request->from_heap = from_heap;
    opened->open_task = &request->context;
    hr = request->start_open();
    if (hr < 0) {
        goto failed;
    }
    opened->busy = TRUE;
    *task = &request->context;
    *cache = opened;
    return hr;
failed:
    opened->close();
    if (request != 0) {
        if (from_heap) {
            heap_free(request);
        } else {
            mem_free(request, XO_CACHE_REQUEST_TAG);
        }
    }
done:
    return hr;
}

HRESULT CXo::cache_update(CXoCache *cache, CXoCacheRequest *request,
                          const void *key, const void *data, BOOL flush)
{
    if (cache->busy) {
        return E_FAIL;
    }
    request->set_up(XO_CACHE_REQUEST_UPDATE, (const BYTE *)key,
                    (const BYTE *)data, 0, flush);
    HRESULT hr = request->start_update();
    if (hr >= 0) {
        cache->busy = TRUE;
    }
    return hr;
}
