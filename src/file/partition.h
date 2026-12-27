// ADX opens a partition for each archive from the disc, the utility drive or an
// alternate path
#ifndef FILE_PARTITION_H
#define FILE_PARTITION_H

struct ADXF_PTINFO;
struct ADX_FS;
struct WxFicCache;

// partition source and load status. zero means no source selected
#define PARTITION_FROM_DISC 0x01
// the archive's copy on the utility drive. a load that falls back to the disc
// leaves this set beside PARTITION_FROM_DISC
#define PARTITION_FROM_COPY 0x02
#define PARTITION_FROM_PATH 0x04 // another path
#define PARTITION_LOADING 0x40
#define PARTITION_ASKED 0x80 // waits to be loaded

#define PARTITIONS 256
// the partition the online archive is opened into
#define ONLINE_ARCHIVE_PARTITION 0x5c

// the indices of PartitionTable.flags. nothing reads the flags left out
enum PartitionFlag {
    // 0 until archive_hooks_init, then a PARTITIONS_SET_UP_ value
    PARTITIONS_SET_UP,
    PARTITIONS_CACHED, // nonzero to make the ADX file caches
    PARTITIONS_UNCACHED_COUNT = 5, // how many files uncached has
    PARTITIONS_ARCHIVE_COUNT = 7
};

#define PARTITIONS_SET_UP_FILLED 1
#define PARTITIONS_SET_UP_SOUND_STARTED 2 // sound_system_start has run

// partition records and ADX configuration
struct PartitionTable {
    unsigned char flags[8]; // by PartitionFlag
    char **unk_8; // set to title_save_path's address. nothing reads it
    // root_file_cache retains even these excluded files
    char **uncached;
    int unk_10[2]; // set to 0. nothing reads them
    struct ADXF_PTINFO *partitions[PARTITIONS]; // by archive, null for none
    char *root; // becomes stream_root (sound/stream.h)
    unsigned char states[PARTITIONS]; // PARTITION_ bits
};

// a file's place in the archives
struct AfsPlace {
    int partition;
    int file; // its index in the archive
};

typedef const char *(*ArchiveNameHook)(short archive);
typedef int (*ArchiveFromDiscHook)(short archive);
typedef void (*ReadFailureHook)(void);

// the states of partitions_load_status
#define PARTITIONS_LOAD_IDLE 0 // every partition asked for is loaded
#define PARTITIONS_LOAD_RUNNING 1
#define PARTITIONS_LOAD_ASKED 2 // a load waits to start

#define ARCHIVE_READS 5 // the reads that can be under way at once
#define ARCHIVE_OPEN_RETRIES 30 // the retries before an open has failed

extern PartitionTable partitions;
extern int partitions_load_status; // a PARTITIONS_LOAD_ state
extern ArchiveNameHook archive_name_hook;
extern ArchiveFromDiscHook archive_stays_on_disc_hook;
// fatal error handler for other drives. notice_fatal_show never returns
extern ReadFailureHook read_failure_hook;
extern struct WxFicCache *root_file_cache; // ADX's cache of the game's root
extern struct ADX_FS *archive_reads[ARCHIVE_READS]; // null for a free slot
// last archive_file_request slot. -1 while waiting for a disc fallback
extern int archive_read_current;

// set up hooks and allocate a partition per archive in the loaded directory
void archive_hooks_init(void);
// reset the root to the game directory. leave partition states intact
void partitions_reset(void);
// create root_file_cache and wait for it unless PARTITIONS_CACHED is zero. a
// root file that fails to open hangs the wait
void root_file_cache_open(void);
// D: selects the disc archive and Z: its installed copy. all other paths share
// one 64-byte buffer across partitions. a new path replaces the previous one
void partition_set_path(int partition, const char *path);
// wait for all partition loads to finish. calls share one buffer, so only the
// last partition stays open
void partition_open_wait(int partition, const char *path);
// load one partition at a time, pausing during movies. after 10 seconds retry
// from disc or stop the game if already reading from disc
//
// reads can miss the retry and trigger a disc error before it starts
void partitions_load_step(void);

// a file of a partition that won't open or read stops the game for good, on the
// disc error (system/disc_error.h) or in read_failure_hook

// claim a free archive_reads slot and wait for the partition if needed. fall
// back to disc if the utility drive copy fails to open
//
// name must be valid even for archive reads. negative partitions select a path
// under the game root. failure to open that file hangs silently
void archive_file_request(const char *name, void *buffer, int partition,
                          int file);
// return true while slot is busy. completion frees the slot. a failed utility
// drive read also frees it and retries the last request from disc. the caller
// may wait for the retry in the same slot, so all lower slots must be occupied
bool archive_file_busy(int slot);
// file size in bytes rounded up to whole sectors. requires a loaded,
// nonnegative partition and a free archive_reads slot. failure to open a copy
// halts the game without retrying from disc. name must be a valid string even
// though it doesn't affect the result
int archive_file_size(const char *name, int partition, int file);
// read the whole file relative to the game root or pass a null buffer to query
// its size. a missing name or unknown size returns INVALID_FILE_SIZE. open
// failure stops the game. a failed read still returns the file size
unsigned long file_read_named(const char *name, void *buffer);
// whether archive's copy is on the utility drive
int archive_copy_exists(int archive);

#endif
