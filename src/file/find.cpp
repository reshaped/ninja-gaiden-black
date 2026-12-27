#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/data_file.h"
#include "game/world.h"
#include "model/file.h"
#include "model/model.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "unit/unit.h"

// @hack type: pass the owner by address. only files below FILE_ID_LIMIT read
// *owner_address
static __forceinline unsigned char
owner_file_block(const unsigned short *owner_address, unsigned short file,
                 FileAddress low, FileAddress high)
{
    unsigned char i = FILE_BLOCK_NONE;

    if (file < FILE_ID_LIMIT) {
        unsigned short owner = *owner_address;
        if (owner < FILE_KEY_NONE) {
            i = file_block_find(low, high, owner, FILE_KEY_ANY, file, 1);
            if (i == FILE_BLOCK_NONE) {
                i = file_block_find(low, high, FILE_KEY_NONE, FILE_KEY_NONE,
                                    file, 1);
                if (i == FILE_BLOCK_NONE) {
                    i = file_block_find_bound(owner, 1, low, high, FILE_KEY_ANY,
                                              file);
                }
            }
        } else {
            i = file_block_find(low, high, FILE_KEY_ANY, FILE_KEY_ANY, file, 1);
        }
    }
    return i;
}

static __forceinline unsigned char unit_file_block(Unit *unit, FileRow *row,
                                                   unsigned char column,
                                                   FileAddress low,
                                                   FileAddress high)
{
    unsigned short file =
        row_file_resolve(unit->family, unit->kind, row->files[column], column);
    return owner_file_block(&unit->stage, file, low, high);
}

static __forceinline void unit_file_address(void **file, Unit *unit,
                                            FileRow *row, unsigned char column,
                                            FileAddress low, FileAddress high)
{
    if (!file) {
        return;
    }
    // @hack redundant: a store of null that both arms below replace
    *file = 0;
    unsigned char i = unit_file_block(unit, row, column, low, high);
    if (i != FILE_BLOCK_NONE) {
        *file = (void *)file_blocks[i].start;
    } else {
        *file = 0;
    }
}

static __forceinline unsigned char stage_file_block(Stage *stage,
                                                    unsigned short file)
{
    return owner_file_block(&stage->id, file, 0, 0);
}

static __forceinline FileAddress map_row_file_address_fixed(unsigned int row)
{
    int *offsets = file_row_tables();
    DataFile *data = DATA_FILE;
    MapFileRow *rows = (MapFileRow *)((char *)data + offsets[ROW_TABLE_MAPS]);
    unsigned char i = file_block_find(0, 0, FILE_KEY_NONE, FILE_KEY_NONE,
                                      rows[row].files[MAP_ROW_FILE], 0);
    // @hack spelling: i < FILE_BLOCK_NONE appears here and in
    // map_row_file_address_added. both checks can use !=
    if (i < FILE_BLOCK_NONE) {
        return file_blocks[i].start;
    }
    return 0;
}

static __forceinline FileAddress map_row_file_address_added(unsigned short row)
{
    int *offsets = file_row_tables();
    DataFile *data = DATA_FILE;
    MapFileRow *rows =
        (MapFileRow *)((char *)data + offsets[ROW_TABLE_MAPS_ADDED]);
    if (row >= map_rows_added()) {
        return 0;
    }
    unsigned char i = file_block_find(0, 0, FILE_KEY_NONE, FILE_KEY_NONE,
                                      rows[row].files[MAP_ROW_FILE], 0);
    if (i < FILE_BLOCK_NONE) {
        return file_blocks[i].start;
    }
    return 0;
}

static inline unsigned short map_row_file_fixed(unsigned int row,
                                                unsigned char column)
{
    return map_row_table(ROW_TABLE_MAPS)[row].files[column];
}

static inline unsigned short map_row_file_added(unsigned short row,
                                                unsigned char column)
{
    MapFileRow *rows = map_row_table(ROW_TABLE_MAPS_ADDED);
    if (row >= map_rows_added()) {
        return FILE_KEY_NONE;
    }
    return rows[row].files[column];
}

int file_range(unsigned short file, FileAddress *start, FileAddress *end)
{
    return file_range_inline(file, start, end);
}

int file_range_kept(unsigned short file, FileAddress *start, FileAddress *end)
{
    int size = 0;

    if (file == FILE_KEY_NONE) {
        return 0;
    }
    unsigned char i =
        file_block_find(0, 0, FILE_KEY_ANY, FILE_KEY_ANY, file, 1);
    if (start) {
        *start = 0;
    }
    if (end) {
        *end = 0;
    }
    if (i != FILE_BLOCK_NONE) {
        if (start) {
            *start = file_blocks[i].start;
        }
        if (end) {
            *end = file_blocks[i].end;
        }
        size = file_blocks[i].size;
    }
    return size;
}

void unit_files_bind_between(Unit *unit, FileAddress low, FileAddress high)
{
    FileRow *row = kind_row(kind_row_choice(unit->family, unit->kind),
                            unit->family, unit->kind);

    if (!row) {
        return;
    }
    // @hack redundant: each else branch clears a pointer already known to be
    // null
    if (!unit->file) {
        unsigned char i = unit_file_block(unit, row, UNIT_ROW_FILE, low, high);
        if (i != FILE_BLOCK_NONE) {
            unit->file = (ModelFile *)file_blocks[i].start;
        } else {
            unit->file = 0;
        }
    }
    if (!unit->model) {
        unsigned char i = unit_file_block(unit, row, UNIT_ROW_MODEL, low, high);
        if (i != FILE_BLOCK_NONE) {
            ModelFile *file = (ModelFile *)file_blocks[i].start;
            // @hack spelling: each arm calls model_acquire, here and for
            // second_model. a single call can pass kind != MODEL_FILE_NO_NODES
            // as the second argument
            if (model_file_info(file)->kind != MODEL_FILE_NO_NODES) {
                unit->model = model_acquire(file, 1);
            } else {
                unit->model = model_acquire(file, 0);
            }
        } else {
            unit->model = 0;
        }
    }
    if (!unit->second_model) {
        unsigned char i =
            unit_file_block(unit, row, UNIT_ROW_SECOND_MODEL, low, high);
        if (i != FILE_BLOCK_NONE) {
            ModelFile *file = (ModelFile *)file_blocks[i].start;
            if (model_file_info(file)->kind != MODEL_FILE_NO_NODES) {
                unit->second_model = model_acquire(file, 1);
            } else {
                unit->second_model = model_acquire(file, 0);
            }
        } else {
            unit->second_model = 0;
        }
    }
    if (!unit->motion_file) {
        unsigned char i =
            unit_file_block(unit, row, UNIT_ROW_MOTION_FILE, low, high);
        if (i != FILE_BLOCK_NONE) {
            unit->motion_file = (ModelFile *)file_blocks[i].start;
        } else {
            unit->motion_file = 0;
        }
    }
    if (!unit->sound_bank) {
        unsigned char i =
            unit_file_block(unit, row, UNIT_ROW_SOUND_BANK, low, high);
        if (i != FILE_BLOCK_NONE) {
            unit->sound_bank = (SoundBank *)file_blocks[i].start;
        } else {
            unit->sound_bank = 0;
        }
    }
}

void unit_file_addresses(Unit *unit, FileAddress low, FileAddress high,
                         ModelFile **file, ModelFile **model_file,
                         ModelFile **second_model_file, ModelFile **motion_file,
                         SoundBank **sound_bank)
{
    FileRow *row = kind_row(kind_row_choice(unit->family, unit->kind),
                            unit->family, unit->kind);

    if (!row) {
        return;
    }
    unit_file_address((void **)file, unit, row, UNIT_ROW_FILE, low, high);
    unit_file_address((void **)model_file, unit, row, UNIT_ROW_MODEL, low,
                      high);
    unit_file_address((void **)second_model_file, unit, row,
                      UNIT_ROW_SECOND_MODEL, low, high);
    unit_file_address((void **)motion_file, unit, row, UNIT_ROW_MOTION_FILE,
                      low, high);
    unit_file_address((void **)sound_bank, unit, row, UNIT_ROW_SOUND_BANK, low,
                      high);
}

void stage_files_bind(Stage *stage)
{
    FileRow *row = stage_row(stage->id);

    if (!row) {
        return;
    }
    // @hack redundant: each else branch clears a field already known to be null
    if (!stage->pack_address) {
        unsigned char i = stage_file_block(stage, row->files[STAGE_ROW_PACK]);
        if (i != FILE_BLOCK_NONE) {
            stage->pack_address = file_blocks[i].start;
        } else {
            stage->pack_address = 0;
        }
    }
    if (!stage->model) {
        unsigned char i = stage_file_block(stage, row->files[STAGE_ROW_MODEL]);
        if (i != FILE_BLOCK_NONE) {
            stage->model = model_acquire((ModelFile *)file_blocks[i].start, 0);
            stage->collision_address = file_blocks[i].trail;
        } else {
            stage->model = 0;
            stage->collision_address = 0;
        }
    }
    if (!stage->second_model) {
        unsigned char i =
            stage_file_block(stage, row->files[STAGE_ROW_SECOND_MODEL]);
        if (i != FILE_BLOCK_NONE) {
            stage->second_model =
                model_acquire((ModelFile *)file_blocks[i].start, 0);
        } else {
            stage->second_model = 0;
        }
    }
    if (!stage->fourth_file_address) {
        unsigned char i = stage_file_block(stage, row->files[3]);
        if (i != FILE_BLOCK_NONE) {
            stage->fourth_file_address = file_blocks[i].start;
        } else {
            stage->fourth_file_address = 0;
        }
    }
    if (!stage->bank_address) {
        unsigned char i =
            stage_file_block(stage, row->files[STAGE_ROW_SOUND_BANK]);
        if (i != FILE_BLOCK_NONE) {
            stage->bank_address = file_blocks[i].start;
        } else {
            stage->bank_address = 0;
        }
    }
}

FileAddress map_row_file_address(unsigned short map)
{
    unsigned int row = map;

    if (row < MAP_ROWS_FIXED) {
        return map_row_file_address_fixed(row);
    }
    map -= MAP_ROWS_FIXED;
    return map_row_file_address_added(map);
}

void row_choices_clear(void)
{
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices[i].family = UNIT_NO_FAMILY;
        stage_row_choices[i].stage = FILE_KEY_NONE;
    }
}

void row_choices_clear_unpinned(void)
{
    for (int i = 0; i < ROW_CHOICES; i++) {
        if (!kind_row_choices[i].pinned) {
            kind_row_choices[i].family = UNIT_NO_FAMILY;
        }
        if (!stage_row_choices[i].pinned) {
            stage_row_choices[i].stage = FILE_KEY_NONE;
        }
    }
}

FileAddress kind_file_address(unsigned short owner, unsigned char family,
                              unsigned short kind, unsigned char row,
                              unsigned char column)
{
    FileAddress start = 0;
    FileRow *files = kind_row(row, family, kind);

    if (files) {
        unsigned short file =
            row_file_resolve(family, kind, files->files[column], column);
        unsigned char i = owner_file_block(&owner, file, 0, 0);
        if (i != FILE_BLOCK_NONE) {
            start = file_blocks[i].start;
        }
    }
    return start;
}

FileAddress map_file_of_kind_address(unsigned char frame, int kind)
{
    return file_of_kind_address(
        kind, (FileAddress)loaded_files[LOADED_MAP_FILES + frame].data,
        (FileAddress)loaded_files[LOADED_MAP_FILES + frame + 1].data);
}

int file_blocks_unkeep_scene(unsigned short scene)
{
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (block->used && scene == block->scene) {
            block->kept = 0;
        }
    }
    return 1;
}

bool file_heap_has_room(unsigned int size)
{
    bool enough = true;
    int i;

    file_blocks_sort();
    for (i = 0; i < FILE_BLOCKS; i++) {
        if (file_blocks[i].used && file_blocks[i].end > file_heap_low()) {
            break;
        }
    }
    if (i < FILE_BLOCKS) {
        FileAddress first = file_blocks[i].start;
        FileAddress from = file_heap_low();
        if (i > 0 && file_blocks[i - 1].end > from) {
            from = file_blocks[i - 1].end;
        }
        if (first - from < size) {
            int j;
            for (j = FILE_BLOCKS - 1; j >= 0; j--) {
                if (file_blocks[j].used) {
                    break;
                }
            }
            if (j >= 0) {
                FileAddress top = file_heap_high();
                FileAddress bottom = file_heap_low();
                if (file_blocks[j].end > bottom) {
                    bottom = file_blocks[j].end;
                }
                // @bug memory: if every slot is used and j is the last index,
                // file_blocks[j + 1] lies beyond the array
#ifdef NGB_ARM64
                if (j + 1 < FILE_BLOCKS && file_blocks[j + 1].used) {
#else
                if (file_blocks[j + 1].used) {
#endif
                    top = file_blocks[j + 1].start;
                }
                // @bug logic: if block j lies above the heap, top - bottom
                // wraps and the test accepts any size
                if (top - bottom < size) {
                    enough = false;
                }
            }
        }
    }
    if (enough) {
        return true;
    }
    return false;
}

unsigned short map_row_file(unsigned short map, unsigned char column)
{
    unsigned short file;
    unsigned int row = map;

    if (row < MAP_ROWS_FIXED) {
        file = map_row_file_fixed(row, column);
    } else {
        map -= MAP_ROWS_FIXED;
        file = map_row_file_added(map, column);
    }
    if (file >= FILE_ID_LIMIT) {
        return FILE_KEY_NONE;
    }
    return file;
}

bool file_heap_owner_at_edge(unsigned short owner)
{
    // @hack spelling: the second loop sets result and breaks. the first returns
    // directly
    bool result = false;

    file_blocks_sort();
    FileAddress low = file_heap_low();
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (block->used && !block->unrecorded && owner == block->owner) {
            if (block->start > low) {
                break;
            }
            if (block->start == low) {
                return true;
            }
        }
    }
    FileAddress high = file_heap_high();
    for (int i = FILE_BLOCKS - 1; i >= 0; i--) {
        FileBlock *block = &file_blocks[i];
        if (block->used && !block->unrecorded && owner == block->owner) {
            if (block->end > high) {
                break;
            }
            if (block->end == high) {
                result = true;
                break;
            }
        }
    }
    return result;
}

void kept_blocks_record(void)
{
    FileAddress low = file_heap_low();
    FileAddress high = file_heap_high();
    int count = 0;

    file_blocks_sort();
    for (int i = 0; i < KEPT_BLOCKS; i++) {
        saved_game.kept_blocks[i].owner = FILE_KEY_NONE;
        saved_game.kept_blocks[i].file = FILE_KEY_NONE;
    }
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (block->used && block->unrecorded && block->kept &&
            block->start >= low && block->end <= high) {
#ifdef NGB_ARM64
            // kept_files_load reads no entry past these
            if (count == KEPT_BLOCKS) {
                break;
            }
#endif
            // @bug memory: entries above the KEPT_BLOCKS limit overwrite
            // saved_game fields after kept_blocks
            saved_game.kept_blocks[count].owner = block->owner;
            saved_game.kept_blocks[count].file = block->file;
            count++;
        }
    }
}

FileAddress file_heap_reserve(unsigned int size, unsigned short map,
                              unsigned short owner)
{
    unsigned int rounded =
        (size + FILE_BLOCK_ALIGN - 1) & ~(FILE_BLOCK_ALIGN - 1);
    FileAddress start = file_heap_place(1, rounded);

    if (start == FILE_HEAP_NO_ROOM) {
        return 0;
    }
    load_record_begin(map, map, FILE_KEY_NONE, owner, 1);
    load_reset(&load_current);
    load_current.active = 1;
    load_current.kept = 1;
    load_current.map = map;
    load_current.owner = owner;
    load_current.bound_map = map;
    load_current.start = start;
    load_current.size = rounded;
    load_current.end = start + rounded;
    if (file_block_add(&load_current)) {
        load_record_finish(map, map, FILE_KEY_NONE, owner, 1);
    }
    load_reset(&load_current);
    return start;
}
