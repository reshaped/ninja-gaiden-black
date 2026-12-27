// startup loads image banks 0 and 1 and the common motions into resident slots

#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#include "archive_device.h"
#endif
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "file/partition.h"
#include "file/read.h"
#include "game/difficulty.h"
#include "model/file.h"
#include "model/model.h"
#include "render/xpr.h"
#include "sound/bank.h"
#include "sound/play.h"
#include "system/main.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/image_bank.h"
#include "file/loaded/text.inc"

typedef void (*LoadStep)(const char *online_directory);

void load_step_release(const char *online_directory);
void load_step_directory(const char *online_directory);
void load_step_common_bank(const char *online_directory);
void load_step_data_file(const char *online_directory);
void load_step_sound_table(const char *online_directory);
void load_step_item_table(const char *online_directory);
void load_step_item_categories(const char *online_directory);
void load_step_install_lists(const char *online_directory);
void load_step_model(const char *online_directory);

LoadStep load_steps[LOAD_STEPS] = {
    load_step_release,         load_step_directory,     load_step_common_bank,
    load_step_data_file,       load_step_sound_table,   load_step_item_table,
    load_step_item_categories, load_step_install_lists, load_step_model,
};

// the files of places LOADED_DATA_FILE to LOADED_ITEM_CATEGORIES, by
// difficulty_for_loads
int load_step_files[DIFFICULTIES + 2]
                   [LOADED_ITEM_CATEGORIES - LOADED_DATA_FILE + 1] = {
#include "file/loaded/load_step_files.inc"
};

unsigned char load_step_current;

// loading into LOADED_STEP_FILES uses the end of LOADED_MODEL_BUFFER as its
// limit
FileAddress load_step_buffer_end;

unsigned char load_step_state;

// where the next file goes in LOADED_STEP_FILES
FileAddress load_step_next;

// queue the file on the first call and wait for the queue to drain
static __forceinline void load_step_file(int place, int file)
{
    if (load_step_state == LOAD_STEP_START) {
        load_queue_file(file, load_step_next, load_step_buffer_end);
        load_step_state = LOAD_STEP_WAITING;
    } else if (load_step_state == LOAD_STEP_WAITING &&
               !load_queue_busy_inline()) {
        FileAddress start;
        FileAddress end;
        int size = file_range(file, &start, &end);
        loaded_files[place].loaded = true;
        loaded_files[place].data = (void *)start;
        loaded_files[place].size = size;
        loaded_files[place].end = end;
        load_step_next = end;
        load_step_state = LOAD_STEP_DONE;
    }
}

// the buffers' sizes, in bytes
#define LOADED_STEP_FILES_SIZE 0x7d000
#define LOADED_MODEL_BUFFER_SIZE 0x151800
#define LOADED_IMAGE_BANK_FILES_SIZE 0x19c800
#define LOADED_COMMON_MOTIONS_SIZE 0xaf000
#define LOADED_PLAYER_FILES_SIZE 0x2f8000
#define LOADED_SLOT_ITEM_SPAN_0_SIZE 0x226000
#define LOADED_SLOT_ITEM_SPAN_1_SIZE 0xaf000
#define LOADED_SLOT_ITEM_SPAN_2_SIZE 0x145000
#define LOADED_SLOT_ITEM_SHARED_SPAN_SIZE 0x19000
#define LOADED_BELOW_HEAP_SIZE 0x19000

void loaded_files_lay_out(void)
{
    char *memory = (char *)system_state.blocks[0].address;

    for (int i = 0; i < LOADED_FILES; i++) {
        loaded_files[i].loaded = false;
        loaded_files[i].data = 0;
        loaded_files[i].end = 0;
        loaded_files[i].size = 0;
    }
    loaded_files[LOADED_BOTTOM].data = memory;
    loaded_files[LOADED_STEP_FILES].data = memory;
    memory += LOADED_STEP_FILES_SIZE;
    loaded_files[LOADED_MODEL_BUFFER].data = memory;
    memory += LOADED_MODEL_BUFFER_SIZE;
    loaded_files[LOADED_IMAGE_BANK_FILES].data = memory;
    memory += LOADED_IMAGE_BANK_FILES_SIZE;
    loaded_files[LOADED_COMMON_MOTIONS].data = memory;
    memory += LOADED_COMMON_MOTIONS_SIZE;
    loaded_files[LOADED_PLAY_FILES].data = memory;
    loaded_files[LOADED_MAP_FILES].data = memory;
    memory += LOADED_MAP_FILE_SIZE;
    loaded_files[LOADED_MAP_FILES + 1].data = memory;
    memory += LOADED_MAP_FILE_SIZE;
    loaded_files[LOADED_MAP_FILES + 2].data = memory;
    loaded_files[LOADED_SCENE_FILES].data = memory;
    loaded_files[LOADED_SCENE_FILES + 1].data = memory; // unread
    memory += LOADED_SCENE_FILES_SIZE;
    loaded_files[LOADED_PLAYER_FILES].data = memory;
    memory += LOADED_PLAYER_FILES_SIZE;
    loaded_files[LOADED_PLAYER_FILES + 1].data = memory;
    loaded_files[LOADED_SLOT_ITEM_FILES].data = memory;
    memory += LOADED_SLOT_ITEM_SPAN_0_SIZE;
    loaded_files[LOADED_SLOT_ITEM_FILES + 1].data = memory;
    memory += LOADED_SLOT_ITEM_SPAN_1_SIZE;
    loaded_files[LOADED_SLOT_ITEM_FILES + 2].data = memory;
    memory += LOADED_SLOT_ITEM_SPAN_2_SIZE;
    loaded_files[LOADED_SLOT_ITEM_FILES + 3].data = memory;
    memory += LOADED_SLOT_ITEM_SHARED_SPAN_SIZE;
    loaded_files[LOADED_BELOW_HEAP].data = memory;
    memory += LOADED_BELOW_HEAP_SIZE;
    loaded_files[LOADED_HEAP_LOW].data = memory;
    memory += LOADED_HEAP_SIZE;
    // no split yet: every upper buffer is empty
    loaded_files[LOADED_HEAP_HIGH].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS + 1].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS + 2].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS + 3].data = memory;
    loaded_files[LOADED_TOP].data = memory;
}

void play_files_release(void)
{
    FileAddress low = (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
    FileAddress high = file_heap_high();

    file_blocks_set_kept_in_range(low, high, 0);
    load_queue_unload_range(low, high);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
}

#define UPPER_BUFFERS_GAP 0x1000 // bytes between heap and upper buffers

void loaded_files_split_heap(unsigned short mode)
{
    char *memory = (char *)file_heap_low();
    int first_size;
    int second_size;

    play_files_release();
    switch (mode) {
    case HEAP_SPLIT_KEEP:
        return;
    case HEAP_SPLIT_LARGE:
        first_size = 0xfa000;
        second_size = 0x600000;
        break;
    case HEAP_SPLIT_SMALL:
        first_size = 0;
        second_size = 0x7d000;
        break;
    }
    memory += LOADED_HEAP_SIZE - UPPER_BUFFERS_GAP - second_size - first_size;
    loaded_files[LOADED_HEAP_HIGH].data = memory;
    memory += UPPER_BUFFERS_GAP;
    loaded_files[LOADED_UPPER_BUFFERS].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS + 1].data = memory;
    memory += first_size;
    loaded_files[LOADED_UPPER_BUFFERS + 2].data = memory;
    loaded_files[LOADED_UPPER_BUFFERS + 3].data = memory + second_size;
}

void load_steps_run(const char *online_directory)
{
    load_step_state = LOAD_STEP_START;
    load_step_current = 0;
    do {
        task_leave(1);
    } while (!load_step_run(online_directory));
    texts_load();
    font_map_load();
}

bool load_step_run(const char *online_directory)
{
    bool done = false;

    load_steps[load_step_current](online_directory);
    if (load_step_state >= LOAD_STEP_DONE) {
        load_step_current++;
        load_step_state = LOAD_STEP_START;
        if (load_step_current >= LOAD_STEPS) {
            // @bug mismatched-call: these files are not packs. pack_relocate
            // treats their third word as Pack.relocated and skips only nonzero
            // values
            pack_relocate((Pack *)loaded_files[LOADED_SOUND_TABLE].data);
            pack_relocate((Pack *)loaded_files[LOADED_ITEM_TABLE].data);
            pack_relocate((Pack *)loaded_files[LOADED_ITEM_CATEGORIES].data);
            unsigned int *lists =
                (unsigned int *)loaded_files[LOADED_INSTALL_LISTS].data;
            if (lists) {
#ifdef NGB_ARM64
                // only an online directory's load fills these lists, and their
                // addresses would need more than a word each
                fprintf(stderr, "task %d install lists cannot be relocated\n",
                        task_current);
                abort();
#else
                pointer_tree_relocate(lists, (unsigned int)lists, 2);
#endif
            }
            done = true;
        }
    }
    return done;
}

// empty LOADED_STEP_FILES and LOADED_MODEL_BUFFER, which the later steps
// fill, and release LOADED_MODEL
void load_step_release(const char *online_directory)
{
    if (load_step_state == LOAD_STEP_START) {
        FileAddress low = (FileAddress)loaded_files[LOADED_STEP_FILES].data;
        FileAddress high =
            (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data;
        load_step_next = low;
        load_step_buffer_end = high;
        file_blocks_set_kept_in_range(low, high, 0);
        load_queue_unload_range(low, high);
        load_step_state = LOAD_STEP_WAITING;
    } else if (load_step_state == LOAD_STEP_WAITING &&
               !load_queue_busy_inline()) {
        if (loaded_files[LOADED_MODEL].data) {
            model_release((Model *)loaded_files[LOADED_MODEL].data);
            loaded_files[LOADED_MODEL].loaded = false;
            loaded_files[LOADED_MODEL].data = 0;
            loaded_files[LOADED_MODEL].size = 0;
            loaded_files[LOADED_MODEL].end = 0;
        }
        load_step_state = LOAD_STEP_DONE;
    }
}

// keep a pending read out of the native pointer table. preserve the
// original direct expression for the Xbox whole-program optimizer
#ifdef NGB_ARM64
#define DIRECTORY_INPUT ngb::directory_buffer()
#else
#define DIRECTORY_INPUT loaded_directory->directory
#endif

// disc directories load in one call. an online directory can take several
void load_step_directory(const char *online_directory)
{
    if (load_step_state == LOAD_STEP_START) {
        if (!online_directory) {
            loaded_directory->relocated = 0;
            unsigned long size =
                file_read_named(DIRECTORY_NAME_TEXT, DIRECTORY_INPUT);
            directory_relocate(size);
            load_step_state = LOAD_STEP_DONE;
        } else {
            loaded_directory->relocated = 0;
            archive_file_request(online_directory, DIRECTORY_INPUT,
                                 ONLINE_ARCHIVE_PARTITION, 0);
            load_step_state = LOAD_STEP_WAITING;
        }
    } else if (load_step_state == LOAD_STEP_WAITING) {
        if (!archive_file_busy(archive_read_current)) {
            unsigned long size = archive_file_size(online_directory,
                                                   ONLINE_ARCHIVE_PARTITION, 0);
            directory_relocate(size);
            load_step_state = LOAD_STEP_DONE;
        }
    }
}

void load_step_common_bank(const char *online_directory)
{
    // @hack redundant: both branches of the online_directory test are identical
    if (!online_directory) {
        sound_stop_all();
        read_queue_add(common_bank, COMMON_BANK_FILE);
        load_step_state = LOAD_STEP_DONE;
    } else {
        sound_stop_all();
        read_queue_add(common_bank, COMMON_BANK_FILE);
        load_step_state = LOAD_STEP_DONE;
    }
}

void load_step_data_file(const char *online_directory)
{
    load_step_file(LOADED_DATA_FILE,
                   load_step_files[difficulty_for_loads()]
                                  [LOADED_DATA_FILE - LOADED_DATA_FILE]);
}

void load_step_sound_table(const char *online_directory)
{
    load_step_file(LOADED_SOUND_TABLE,
                   load_step_files[difficulty_for_loads()]
                                  [LOADED_SOUND_TABLE - LOADED_DATA_FILE]);
}

void load_step_item_table(const char *online_directory)
{
    load_step_file(LOADED_ITEM_TABLE,
                   load_step_files[difficulty_for_loads()]
                                  [LOADED_ITEM_TABLE - LOADED_DATA_FILE]);
}

void load_step_item_categories(const char *online_directory)
{
    load_step_file(LOADED_ITEM_CATEGORIES,
                   load_step_files[difficulty_for_loads()]
                                  [LOADED_ITEM_CATEGORIES - LOADED_DATA_FILE]);
}

#define INSTALL_LISTS_FILE 0xab1

void load_step_install_lists(const char *online_directory)
{
    if (!online_directory) {
        // @hack spelling: end and size come before data in these assignments.
        // they can follow data
        loaded_files[LOADED_INSTALL_LISTS].loaded = false;
        loaded_files[LOADED_INSTALL_LISTS].end = 0;
        loaded_files[LOADED_INSTALL_LISTS].size = 0;
        loaded_files[LOADED_INSTALL_LISTS].data = 0;
        load_step_state = LOAD_STEP_DONE;
        return;
    }
    if (load_step_state == LOAD_STEP_START) {
        load_queue_file(INSTALL_LISTS_FILE, load_step_next,
                        load_step_buffer_end);
        load_step_state = LOAD_STEP_WAITING;
    } else if (load_step_state == LOAD_STEP_WAITING && !load_queue_busy()) {
        FileAddress start;
        FileAddress end;
        int size = file_range(INSTALL_LISTS_FILE, &start, &end);
        loaded_files[LOADED_INSTALL_LISTS].loaded = true;
        loaded_files[LOADED_INSTALL_LISTS].data = (void *)start;
        loaded_files[LOADED_INSTALL_LISTS].size = size;
        loaded_files[LOADED_INSTALL_LISTS].end = end;
        load_step_next = end;
        load_step_state = LOAD_STEP_DONE;
    }
}

#define STEP_MODEL_FILE 0
#define INSTALL_MODEL_FILE 0xb28

void load_step_model(const char *online_directory)
{
    int file = STEP_MODEL_FILE;

    if (online_directory) {
        file = INSTALL_MODEL_FILE;
    }
    if (load_step_state == LOAD_STEP_START) {
        load_queue_file(
            file, (FileAddress)loaded_files[LOADED_MODEL_BUFFER].data,
            (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data);
        load_step_state = LOAD_STEP_WAITING;
    } else if (load_step_state == LOAD_STEP_WAITING &&
               !load_queue_busy_inline()) {
        FileAddress start;
        FileAddress end;
        int size = file_range(file, &start, &end);
        loaded_files[LOADED_MODEL_FILE].loaded = true;
        loaded_files[LOADED_MODEL_FILE].data = (void *)start;
        loaded_files[LOADED_MODEL_FILE].size = size;
        loaded_files[LOADED_MODEL_FILE].end = end;
        loaded_files[LOADED_MODEL].loaded = true;
        loaded_files[LOADED_MODEL].data = model_acquire((ModelFile *)start, 1);
        loaded_files[LOADED_MODEL].size = 0;
        loaded_files[LOADED_MODEL].end = 0;
        load_step_state = LOAD_STEP_DONE;
    }
}

#define SHARED_FILES_ALIGN 0x1000

void image_bank_files_load(void)
{
    FileAddress start;
    FileAddress end;

    load_queue_file(IMAGE_BANK_0_FILE,
                    (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    int size = file_range_inline(IMAGE_BANK_0_FILE, &start, &end);
    loaded_files[LOADED_IMAGE_BANK_0].loaded = true;
    loaded_files[LOADED_IMAGE_BANK_0].data = (void *)start;
    loaded_files[LOADED_IMAGE_BANK_0].size = size;
    loaded_files[LOADED_IMAGE_BANK_0].end = end;
    image_bank_load_index(0,
                          (XPR_HEADER *)loaded_files[LOADED_IMAGE_BANK_0].data);
    image_banks[0].in_use = 1;
    FileAddress bank_1_start =
        (FileAddress)loaded_files[LOADED_IMAGE_BANK_0].data + size;
    load_queue_file(IMAGE_BANK_1_FILE, bank_1_start,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    int bank_1_size = file_range_inline(IMAGE_BANK_1_FILE, 0, 0);
    image_bank_load_index(1, (XPR_HEADER *)bank_1_start);
    image_banks[1].in_use = 1;
    loaded_files[LOADED_SHARED_FILES].data =
        (void *)((bank_1_start + bank_1_size + SHARED_FILES_ALIGN - 1) &
                 ~(SHARED_FILES_ALIGN - 1));
}

void common_motions_load(void)
{
    load_queue_file(COMMON_MOTIONS_FILE,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data,
                    (FileAddress)loaded_files[LOADED_PLAY_FILES].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
}
