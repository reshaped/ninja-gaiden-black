#include "file/pointer_word.h"
#include "effect/unit.h"
#include "file/block.h"
#include "file/loaded.h"
#include "item/unit.h"
#include "map/room.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "stage/stage.h"
#include "unit/create.h"
#include "unit/unit.h"

// first slot after the player's files
#define PLAYER_FILES_END (LOADED_PLAYER_FILES + 1)

void unit_bind(Unit *unit)
{
    if (unit->stage == STAGE_ID_NONE || unit->room == ROOM_NONE) {
        if (unit->carrier != UNIT_NONE) {
            Unit *carrier = &units[unit->carrier];
            unit->stage = carrier->stage;
            unit->room = carrier->room;
        } else {
            unit_room_find(unit);
        }
    }
    // @hack redundant: both branches copy stage to bound_stage
    if (unit->stage != STAGE_ID_NONE) {
        unit->bound_stage = unit->stage;
    } else {
        unit->bound_stage = STAGE_ID_NONE;
    }
    // first matching range wins
    unit_files_bind_between(unit,
                            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
                            (FileAddress)loaded_files[PLAYER_FILES_END].data);
    if (unit->family == UNIT_ITEM) {
        int index = SHORT_VALUE(int, unit - units);
        // originally owned by the player
        if (index >= 0 && index < UNITS && item_unit_first_owner(index) == 0) {
            unit_files_bind_between(
                unit, (FileAddress)loaded_files[PLAYER_FILES_END].data,
                file_heap_low());
        }
    }
    unit_files_bind_between(unit,
                            (FileAddress)loaded_files[LOADED_BELOW_HEAP].data,
                            file_heap_high());
    unit_files_bind_between(unit, file_heap_low(), file_heap_high());
    if (unit->model) {
        // @hack redundant: setting the mesh count in an else branch would avoid
        // overwriting it for characters
        unit->part_count = model_mesh_count(unit->model);
        if (unit->family == UNIT_CHARACTER) {
            unit->part_count = model_file_info(unit->model->file)->part_count;
            for (int i = 0; i < unit->part_count; i++) {
                unit->part_used[i] = 1;
                unit->part_entries[i] = i;
                unit->part_nodes[i] = model_node_first(unit->model, i);
            }
        }
    }
    unit_kind_effects_start(unit, 1);
}

void unit_heap_file_addresses(Unit *unit, ModelFile **file,
                              ModelFile **model_file,
                              ModelFile **second_model_file,
                              ModelFile **motion_file, SoundBank **sound_bank)
{
    if (unit->stage == STAGE_ID_NONE || unit->room == ROOM_NONE) {
        if (unit->carrier != UNIT_NONE) {
            Unit *carrier = &units[unit->carrier];
            unit->stage = carrier->stage;
            unit->room = carrier->room;
        } else {
            unit_room_find(unit);
        }
    }
    // @hack redundant: both branches copy stage to bound_stage
    if (unit->stage != STAGE_ID_NONE) {
        unit->bound_stage = unit->stage;
    } else {
        unit->bound_stage = STAGE_ID_NONE;
    }
    // each lookup overwrites all five outputs, so only the last survives.
    // without a file table row none of them writes
    unit_file_addresses(unit,
                        (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
                        (FileAddress)loaded_files[PLAYER_FILES_END].data, file,
                        model_file, second_model_file, motion_file, sound_bank);
    if (unit->family == UNIT_ITEM) {
        int index = SHORT_VALUE(int, unit - units);
        // originally owned by the player
        if (index >= 0 && index < UNITS && item_unit_first_owner(index) == 0) {
            unit_file_addresses(
                unit, (FileAddress)loaded_files[PLAYER_FILES_END].data,
                file_heap_low(), file, model_file, second_model_file,
                motion_file, sound_bank);
        }
    }
    unit_file_addresses(unit, (FileAddress)loaded_files[LOADED_BELOW_HEAP].data,
                        file_heap_high(), file, model_file, second_model_file,
                        motion_file, sound_bank);
    unit_file_addresses(unit, file_heap_low(), file_heap_high(), file,
                        model_file, second_model_file, motion_file, sound_bank);
}

void unit_setup_with_children(UnitIndexByte index)
{
    int *children = unit_setup(index.value);
    // @hack redundant: unit_children_make already checks for a null list
    if (children) {
        unit_children_make(index.value, &units[index.value], children);
    }
}
