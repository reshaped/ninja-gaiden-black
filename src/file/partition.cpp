#include <cri_adxf.h>
#include <stdio.h>
#include <winbase.h>
#include "adx/wxfic.h"
#include "file/partition.h"
#include "file/root.h"
#include "movie/movie.h"
#include "system/disc_error.h"
#include "file/partition/text.inc"
#include "file/partition/values.inc"

#define PARTITION_PATH_OTHER_SIZE 0x40

// current or most recent partition. the next search begins here, initially at
// -1
int partitions_load_current = PARTITIONS_LOAD_CURRENT_INITIAL;

// the path every partition of PARTITION_FROM_PATH loads from
char partition_path_other[PARTITION_PATH_OTHER_SIZE];

struct WxFicCache *root_file_cache;

PartitionTable partitions;

int partitions_load_status = PARTITIONS_LOAD_IDLE;

// GetTickCount at load start or the most recent timeout
unsigned long partitions_load_ticks = 0;

void root_file_cache_open(void)
{
    char path[128];
    if (!partitions.flags[PARTITIONS_CACHED]) {
        return;
    }
    root_path_join(path, "");
    // with a null memory, WXFIC sizes the storage and takes it from the heap
    root_file_cache = adx_fic_create_nw(path, ADX_FIC_TOP_LEVEL, 0, 0);
    // @bug logic: a file of the root that won't open leaves the cache
    // WXFIC_STAT_ERROR, and this waits for good
    while (adx_fic_get_stat(root_file_cache) != WXFIC_STAT_READY)
        ;
    // sound_system_start gives these three archives caches of their own
    root_path_join(path, FILE_CACHE_BGM_PATH_TEXT);
    adx_fic_disable_file(root_file_cache, path);
    root_path_join(path, FILE_CACHE_SSE_PATH_TEXT);
    adx_fic_disable_file(root_file_cache, path);
    root_path_join(path, FILE_CACHE_SPR_PATH_TEXT);
    adx_fic_disable_file(root_file_cache, path);
}

void partition_set_path(int partition, const char *path)
{
    if (path[0] == 'd' || path[0] == 'D') {
        partitions.states[partition] = PARTITION_ASKED | PARTITION_FROM_DISC;
    } else if (path[0] == 'z' || path[0] == 'Z') {
        partitions.states[partition] = PARTITION_ASKED | PARTITION_FROM_COPY;
    } else {
        partitions.states[partition] = PARTITION_ASKED | PARTITION_FROM_PATH;
        for (int i = 0; i < PARTITION_PATH_OTHER_SIZE; i++) {
            partition_path_other[i] = *path++;
        }
    }
    if (partitions_load_status == PARTITIONS_LOAD_IDLE) {
        partitions_load_status = PARTITIONS_LOAD_ASKED;
    }
}

#define PARTITION_LOAD_TIMEOUT 10000 // milliseconds

void partitions_load_step(void)
{
    char name[32];
    char path[128];
    if (movie_playing_index != MOVIE_INDEX_NONE) {
        return;
    }
    if (partitions_load_status == PARTITIONS_LOAD_ASKED) {
        partitions_load_status = PARTITIONS_LOAD_IDLE;
    } else if (partitions_load_status == PARTITIONS_LOAD_RUNNING) {
        if (ADXF_GetPtStat(partitions_load_current) == ADXF_STAT_READEND) {
            partitions_load_status = PARTITIONS_LOAD_IDLE;
        } else if (GetTickCount() - partitions_load_ticks >
                   PARTITION_LOAD_TIMEOUT) {
            ADXF_StopPtLd();
            sprintf(name, ARCHIVE_FILE_FORMAT_TEXT,
                    archive_name_hook(partitions_load_current));
            unsigned char state = partitions.states[partitions_load_current];
            if (state & PARTITION_FROM_DISC) {
                disc_error_show();
            } else if (state & PARTITION_FROM_COPY) {
                root_path_join(path, name);
                // stopping an active read leaves ADXF_STAT_READING set, so ADXF
                // refuses the next load
                ADXF_LoadPartitionNw(
                    partitions_load_current, path, 0,
                    partitions.partitions[partitions_load_current]);
                // @bug logic: the state lacks PARTITION_LOADING, so a read of
                // this partition doesn't wait for the load. ADXF refuses the
                // read until a later step has read the archive's count of
                // files, and archive_file_request retries without giving that
                // step a turn. the disc error then appears
                // @hack redundant: the code rereads and masks the state before
                // adding PARTITION_FROM_DISC, though PARTITION_FROM_COPY |
                // PARTITION_FROM_DISC is the whole result
                partitions.states[partitions_load_current] =
                    (partitions.states[partitions_load_current] &
                     PARTITION_FROM_COPY) |
                    PARTITION_FROM_DISC;
            } else {
                read_failure_hook();
            }
            partitions_load_ticks = GetTickCount();
        }
        if (partitions_load_status == PARTITIONS_LOAD_IDLE) {
            partitions.states[partitions_load_current] &= ~PARTITION_LOADING;
        }
    }
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return;
    }

    for (;;) {
        int start = partitions_load_current;
        // @bug memory: the first search reads states[-1], the high byte of
        // partitions.root. the pointer is null or below 0x1000000, so the
        // search sees zero and moves on
#ifdef NGB_ARM64
        // the first pass skips the zero byte before states on Xbox
        // without indexing outside the array here
        for (int i = start < 0 ? 0 : start; PARTITIONS > i; i++) {
#else
        for (int i = start; PARTITIONS > i; i++) {
#endif
            if ((partitions.states[i] & PARTITION_ASKED) &&
                partitions.partitions[i]) {
                partitions_load_status = PARTITIONS_LOAD_RUNNING;
                partitions_load_current = i;
                break;
            }
        }
        if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
            break;
        }
        if (start <= 0) {
            return;
        }
        partitions_load_current = 0;
    }

    sprintf(name, ARCHIVE_FILE_FORMAT_TEXT,
            archive_name_hook(partitions_load_current));
    unsigned char state = partitions.states[partitions_load_current];
    if (state & PARTITION_FROM_DISC) {
        root_path_join(path, name);
    } else if (state & PARTITION_FROM_COPY) {
        sprintf(path, ARCHIVE_FILE_COPY_PATH_FORMAT_TEXT, name);
        if (!archive_copy_exists(partitions_load_current)) {
            root_path_join(path, name);
            // @hack redundant: the code rereads and masks the state before
            // adding PARTITION_FROM_DISC, though PARTITION_FROM_COPY |
            // PARTITION_FROM_DISC is the whole result
            partitions.states[partitions_load_current] =
                (partitions.states[partitions_load_current] &
                 PARTITION_FROM_COPY) |
                PARTITION_FROM_DISC;
        }
    } else {
        sprintf(path, NAME_AS_PATH_FORMAT_TEXT, partition_path_other);
    }
    partitions_load_ticks = GetTickCount();
    ADXF_LoadPartitionNw(partitions_load_current, path, 0,
                         partitions.partitions[partitions_load_current]);
    partitions.states[partitions_load_current] =
        (partitions.states[partitions_load_current] & ~PARTITION_ASKED) |
        PARTITION_LOADING;
}
