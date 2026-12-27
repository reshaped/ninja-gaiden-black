#include <string.h>
#include <cri_adxf.h>
#include "file/directory.h"
#include "file/install.h"
#include "file/partition.h"
#include "game/screens.h"
#include "file/archive_hooks/text.inc"

typedef short (*ArchiveCountHook)(void);
typedef short (*ArchiveFileIndexHook)(short archive, short file);

char *title_save_path = TITLE_SAVE_PATH_TEXT;

char *game_image_path = GAME_IMAGE_PATH_TEXT;

char *music_path = MUSIC_PATH_TEXT;

ArchiveCountHook archive_count_hook = 0; // nothing reads it

ArchiveNameHook archive_name_hook = 0;

ArchiveFileIndexHook archive_file_index_hook = 0; // nothing reads it

ArchiveFromDiscHook archive_stays_on_disc_hook = 0;

ReadFailureHook read_failure_hook = 0;

void archive_hooks_init(void)
{
    PartitionTable table = partitions;
    short count = archive_count();

    archive_count_hook = archive_count;
    archive_name_hook = archive_name;
    archive_file_index_hook = archive_file_index;
    archive_stays_on_disc_hook = archive_stays_on_disc;
    read_failure_hook = notice_fatal_show;
    table.flags[PARTITIONS_CACHED] = 1;
    table.flags[2] = 1;
    table.flags[3] = 1;
    table.flags[4] = 1;
    table.unk_8 = &title_save_path;
    table.flags[PARTITIONS_UNCACHED_COUNT] = 1;
    table.uncached = &game_image_path;
    table.flags[PARTITIONS_ARCHIVE_COUNT] = count;
    // each partition table needs one more 16-bit entry than the archive has
    // files. ADXF_PTINFO already includes two entries, so rounding down still
    // leaves enough space
    for (int i = 0; i < count; i++) {
        // @hack type: index archives with (short)i instead of i
        const unsigned int &size =
            (sizeof(ADXF_PTINFO) +
             loaded_directory->directory->archives[(short)i].count *
                 sizeof(unsigned short)) /
            4 * 4;
        table.partitions[i] = (ADXF_PTINFO *)operator new(size);
    }
    table.root = music_path;
    memset(table.states, 0, sizeof(table.states));
    partitions = table;
    partitions.flags[PARTITIONS_SET_UP] = PARTITIONS_SET_UP_FILLED;
}
