// WXFIC opens every file under a directory and keeps the handles for WXCI.
// errors go to wxci_error
#ifndef ADX_WXFIC_H
#define ADX_WXFIC_H

#define WXFIC_CACHE_MAX 16

// a file of a cache. its name follows it in memory, and then the next file
typedef struct WxFicEntry {
    void *file; // or null once it is closed
    int size; // in bytes
    int kind; // what WXCI's open hook gives. it is always 0
    // even the final entry has a next pointer. stop after count entries
    struct WxFicEntry *next;
    char *name; // the path below the directory, from its first backslash
} WxFicEntry;

// a cache's states
#define WXFIC_STAT_LOADING 1 // its files are still being opened
#define WXFIC_STAT_READY 2
// a file was left out. the others may still be loading
#define WXFIC_STAT_ERROR 6

typedef struct WxFicCache {
    int used;
    int stat; // a WXFIC_STAT_
    int failed; // 1 once stat is WXFIC_STAT_ERROR. nothing reads it
    int owns_memory; // 1 for memory that WXFIC took from heap
    void *heap;
    int load_request; // 1 while WXFIC's thread has the files to open
    void *memory; // the directory's name, and then the files
    int size; // the bytes at memory
    int used_size; // the bytes in use. a file that didn't fit counts too
    char *name; // the directory's full name, with no backslash at its end
    int name_length;
    int depth; // as wxFicCreate takes it
    int count; // the files
    WxFicEntry *first;
    WxFicEntry *current; // where the next file goes, or a search looks next
    int unk_3c; // never set
    int unk_40; // never set
} WxFicCache;

#ifdef __cplusplus
extern "C" {
#endif

// startup calls nest. each cache keeps WXFIC active until destroyed. after a
// shutdown and restart, caches created by wxFicCreateNw never fill and
// wxFicDestroy waits forever
void wxFicInit(void);
void wxFicFinish(void);
// cache files in dirname and up to depth levels below. a negative depth removes
// the limit. wxCiGetFullName resolves dirname. the caller can supply a
// size-byte buffer at memory, large enough for the directory name. a null
// memory pointer selects heap storage. heap exhaustion causes a crash
//
// if all WXFIC_CACHE_MAX slots are busy, creation returns null but still counts
// as a startup, preventing shutdown. files that fail to open or reach 2 GB are
// skipped and reported. the cache enters WXFIC_STAT_ERROR
//
// an entry that exceeds the buffer also stops further opens. all caches then
// stop opening files. wxFicCreate hangs, as does wxFicCreateNw with a null
// memory pointer
WxFicCache *wxFicCreate(const char *dirname, int depth, void *memory, int size);
// return a WXFIC_STAT_LOADING cache for the worker thread to fill. if the state
// reaches WXFIC_STAT_ERROR with load_request still set, avoid opening,
// disabling or querying file sizes. a successful lookup moves the insertion
// point and subsequent writes overwrite the entries after the file found
WxFicCache *wxFicCreateNw(const char *dirname, int depth, void *memory,
                          int size);
int wxFicGetStat(WxFicCache *cache); // returns a WXFIC_STAT_
// close the cache's files, once they are all open, and free it. its memory is
// cleared, the caller's too. a file that WXCI still has open from the cache can
// no longer be read
void wxFicDestroy(WxFicCache *cache);
// close fname in the first cache that has it, so that WXCI opens it from the
// file system. a file that WXCI has open from that cache can no longer be read.
// cache is ignored: all are searched but those that are WXFIC_STAT_LOADING. a
// file that none has is reported
void wxFicDisableFile(WxFicCache *cache, const char *fname);

#ifdef __cplusplus
}
#endif

#endif
