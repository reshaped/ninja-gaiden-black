// the caches: files on the hard disk that keep users, tickets, friends and
// mute lists. CXo's cache_ members open one and find its entries by key
#ifndef XONLINE_CACHE_H
#define XONLINE_CACHE_H

#include <xonline.h>
#include "xonline/io_task.h"

class CXo;
class CXoCache;

// returns TRUE where key, the one looked for, matches stored
typedef BOOL(__stdcall *XoCacheCompare)(const BYTE *key, const BYTE *stored);

// the caches the library opens. each is an index in xo_cache_layouts, and the
// number in its file's name
#define XO_CACHE_USERS 0
#define XO_CACHE_ACCOUNT_TICKETS 1
#define XO_CACHE_SERVICE_TICKETS 2
#define XO_CACHE_FRIENDS 3
#define XO_CACHE_MUTELISTS 4
#define XO_CACHES 13 // xo_cache_layouts' count. nothing opens the rest

// a sector is XO_CACHE_SECTOR_DATA bytes of data and then a signature. the
// signature is the first 12 bytes of the data's HMAC under the hard disk's
// key
#define XO_CACHE_SECTOR_SIZE 512U
#define XO_CACHE_SECTOR_DATA 500U

#define XO_CACHE_BUFFER_SECTORS 4

// first byte of a free entry or journal. no active record starts with it
#define XO_CACHE_FREE 0x2a

enum XoCacheRequestKind {
    XO_CACHE_REQUEST_OPEN,
    XO_CACHE_REQUEST_UPDATE,
    XO_CACHE_REQUEST_SAVE,
    XO_CACHE_REQUEST_RETRIEVE,
    XO_CACHE_REQUEST_FORMAT, // an open of a new or bad file turns into it
    XO_CACHE_REQUEST_SAVE_AND_CLOSE,
    // an update's writes, which run on CXoCache.request
    XO_CACHE_REQUEST_SAVE_ENTRY_DATA,
    XO_CACHE_REQUEST_SAVE_ENTRY_KEY,
    XO_CACHE_REQUEST_SAVE_JOURNAL
};

enum XoCacheRequestState {
    XO_CACHE_STATE_NEW,
    XO_CACHE_STATE_DONE,
    XO_CACHE_STATE_READING,
    XO_CACHE_STATE_WRITING,
    // a retrieve reads the last sectors of data too large for sector_buffer
    XO_CACHE_STATE_READING_TAIL,
    // an update waits for CXoCache.request to write one of these
    XO_CACHE_STATE_SAVING_JOURNAL,
    XO_CACHE_STATE_SAVING_KEY,
    XO_CACHE_STATE_SAVING_DATA
};

// an OPENING, UPDATING or SAVING slot has a request running. the continue that
// ends it moves the slot to OPEN, UPDATED or SAVED. a request that fails closes
// its slot
enum XoCacheSlotState {
    XO_CACHE_SLOT_NONE,
    XO_CACHE_SLOT_OPENING,
    XO_CACHE_SLOT_OPEN,
    XO_CACHE_SLOT_UPDATING,
    XO_CACHE_SLOT_UPDATED,
    XO_CACHE_SLOT_SAVING,
    XO_CACHE_SLOT_SAVED,
    XO_CACHE_SLOT_CLOSED = 8
};

// a run of a cache's data. its first byte is at sector and offset, and its
// last is at end_sector and end_offset
class XoCacheRange
{
  public:
    DWORD entry; // the index of the run's entry, or of its journal entry
    DWORD remaining; // the run's length in bytes
    DWORD sector;
    DWORD offset; // in bytes, from the start of the sector
    DWORD end_sector;
    DWORD end_offset;

    XoCacheRange()
    {
        entry = 0;
        remaining = 0;
        sector = 0;
        offset = 0;
        end_sector = 0;
        end_offset = 0;
    }
    XoCacheRange(const XoCacheRange &other);
    XoCacheRange &operator=(const XoCacheRange &other);
    // take count bytes off the start
    void advance(DWORD count);
    // take count bytes, at most a sector's data, off the end
    void retreat(DWORD count);
    // drop the range's first count sectors, and number the rest from 0. the
    // range then begins at a sector's start
    void rebase_tail(DWORD count);
    // drop all but the range's first count sectors, and number those from 0.
    // the range then ends at a sector's end
    void rebase_head(DWORD count);
};

// the start of a cache's file. after it come the journal, the entries' keys
// and the entries' data, in that order. the journal is a copy of the entry
// last read or written
struct XoCacheHeader {
    // the XoCacheLayout the file was made with
    DWORD entries;
    DWORD journal_entries;
    DWORD key_size;
    DWORD compare_size;
    DWORD data_size;
    // the serial number of the next key written. with no entry free, an update
    // writes over the entry with the lowest
    DWORD next_serial;
};

// the shape of a cache. the sizes are in bytes
struct XoCacheLayout {
    WORD entries;
    WORD journal_entries; // 0 for a cache without a journal
    WORD key_size;
    WORD compare_size; // how much of a key's start a lookup compares
    WORD data_size; // 0 where an entry is only a key
};

// each cache's layout, by its XO_CACHE_ index
extern const XoCacheLayout xo_cache_layouts[XO_CACHES];

// what a lookup asks for and finds
struct XoCacheItem {
    BOOL found;
    // the lookup left the data for CXo::cache_retrieve to read. it means
    // nothing unless found is TRUE
    BOOL data_pending;
    // the key to find, with room for the layout's key_size bytes. a lookup
    // that matches it copies the whole stored key over it. a journal whose
    // write was cut short can fill key and data and still leave found FALSE
    BYTE *key;
    DWORD data_size; // the layout's data_size
    // where the entry's data goes. with null, a lookup leaves data pending
    BYTE *data;
};

// a request on a cache, run as a task. CXo::cache_open makes one, and its
// caller passes it to each later call that takes a request. close it with
// CXo::task_close before CXo::cache_close, for its close reads the cache. a
// cache also has a request of its own, for an update's writes
class CXoCacheRequest
{
  public:
    XONLINETASK_CONTEXT context;
    XoCacheRequestKind kind;
    CXoCache *cache; // null once the request has closed it
    XoCacheRequestState state;
    XONLINETASK_HANDLE task; // the cache's file_task or request, or null
    // what a retrieve fills. the caller keeps it, its key and its data until
    // the retrieve ends
    XoCacheItem *item;
    // what an update writes. the caller keeps both until the update ends
    const BYTE *key;
    const BYTE *data;
    // an update writes the key and journal to the file, not just the buffer
    BOOL flush;
    HRESULT result;
    CXo *xo;
    BOOL from_heap;

    void init(CXoCache *cache, void *event, CXo *xo);
    void set_up(XoCacheRequestKind kind, const BYTE *key, const BYTE *data,
                XoCacheItem *item, BOOL flush);
    HRESULT check_transferred(DWORD expected);
    void task_clear_and_release_cache();
    void finish();
    HRESULT check_sectors_read(BOOL tail);
    HRESULT start_data_step(XoCacheRange *at);

    HRESULT start_open();
    HRESULT continue_open();
    HRESULT start_update();
    HRESULT continue_update();
    HRESULT start_save();
    HRESULT continue_save();
    HRESULT start_retrieve();
    HRESULT continue_retrieve();
    HRESULT start_format();
    HRESULT continue_format();
    HRESULT start_save_and_close();
    HRESULT continue_save_and_close();
    HRESULT start_save_entry_data();
    HRESULT continue_save_entry_data();
    HRESULT start_save_entry_key();
    HRESULT continue_save_entry_key();
    HRESULT start_save_journal();
    HRESULT continue_save_journal();
};

// an open cache, which CXo::caches holds at its index
class CXoCache
{
  public:
    DWORD index; // XO_CACHE_USERS to XO_CACHE_MUTELISTS
    HANDLE file; // INVALID_HANDLE_VALUE before the file opens
    BOOL busy; // a request holds the cache
    BYTE *buffer; // the file, up to the last sector that holds a key
    DWORD sectors; // how many sectors buffer holds
    XoCacheHeader *header; // at buffer's start
    // where the entries' keys and their data begin. both count bytes of data,
    // and not the signatures between
    DWORD entries_offset;
    DWORD data_offset;
    XoCacheCompare compare; // null to compare compare_size bytes
    BYTE sector_buffer[XO_CACHE_BUFFER_SECTORS * XO_CACHE_SECTOR_SIZE];
    XoCacheRange position; // the run of data the cache works on now
    // the mark byte last written before and after an entry's data, or before
    // and after the journal's entry. a key is written with its data's mark, so
    // a write cut short leaves marks that differ. a retrieve sets this to the
    // key's mark
    BYTE mark;
    BYTE pad_83d[3];
    BOOL mark_pending; // the next write of data begins with a new mark
    // the index of the entry a search found, or of the one to write where the
    // search missed. free_entry sets it to the count of entries
    DWORD entry;
    BOOL journal_found; // the last search found its key in the journal
    XoFileTask file_task;
    CXoCacheRequest request;
    HANDLE event;
    CXo *xo;
    BOOL from_heap;
    XONLINETASK_HANDLE open_task; // the request cache_open made

    HRESULT init(DWORD index, XoCacheCompare compare, void *event, CXo *xo);
    // close the file, clear the entry in CXo::caches and free the cache
    void close();
    BOOL seek_journal_entry(DWORD n);
    BOOL seek_entry_key(DWORD n);
    BOOL seek_entry_data();
    void sign_sectors(BYTE *buffer, DWORD first, DWORD last);
    DWORD sector_count(DWORD size);
    void place_entries();
    void buffered_range(XoCacheRange *buffered);
    void read_from_sectors(BYTE *buffer, XoCacheRange *from, DWORD count,
                           BYTE *to);
    const BYTE *write_to_sectors(const BYTE *from, XoCacheRange *to,
                                 BYTE *buffer);
    DWORD bytes_to_read(XoCacheItem *item, BOOL tail);
    HRESULT take_entry_data(XoCacheItem *item);
    HRESULT verify_sectors(XoCacheItem *item, BOOL tail);
    void write_start_mark(BYTE *buffer, XoCacheRange *at);
    void write_end_mark(BYTE *buffer, XoCacheRange *at);
    BOOL keys_match(const BYTE *key, const BYTE *stored);
    void format();
    HRESULT open_file();
    DWORD file_sectors();
    // set *invalid to whether the file's length, its layout or a signature
    // in the buffer is wrong. a wrong length is also set right, and *invalid
    // stays TRUE. it returns S_OK, or CXo::file_size_set's failure
    HRESULT validate_file_or_set_length(BOOL *invalid);
    HRESULT set_file_length();
    BOOL find_journal_entry(BOOL copy_key, XoCacheItem *item);
    BOOL find_entry(BOOL copy_key, XoCacheItem *item, BOOL first);
    void free_entry();
    HRESULT start_read_sectors(XoCacheRange *at, XoFileTask *task);
    HRESULT start_read_entry(XoCacheItem *item, XoFileTask *task);
    HRESULT start_read_tail(XoCacheItem *item, XoFileTask *task);
    const BYTE *write_entry_data(const BYTE *from, XoCacheRange *at,
                                 DWORD buffer_sectors, BOOL last, BYTE *buffer);
    HRESULT start_write_data_sectors(const XoCacheRange *at, const BYTE **data,
                                     XoFileTask *task);
    void write_entry_key(const BYTE *key);
    HRESULT save_entry_key(const BYTE *key, XoFileTask *task);
    void write_journal_entry(const BYTE *key, const BYTE *data);
};

// a cache that CXo keeps open across calls
struct XoCacheSlot {
    CXoCache *cache;
    XONLINETASK_HANDLE task; // the request CXo::cache_open made
    XoCacheSlotState state;
};

#endif
