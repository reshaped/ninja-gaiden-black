// stage changes and preloads during scripted scenes

#include "event/template.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "map/file.h"
#include "map/ids.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/switch.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/remove.h"
#include "unit/unit.h"

void scene_units_reset(void)
{
    rooms_update(ROOMS_HOLD_CAMERA_AND_MUSIC);
    for (int i = 0; i < UNITS; i++) {
        unit_trail_cloths_and_effects_reset(i);
    }
    // @hack redundant: a copy into load_list, which is cleared below
    load_list = load_list_kept;
    file_list_clear(&load_list_kept);
    file_list_clear(&load_list);
    map_state = MAP_STATE_STARTED;
}

// @hack type: the return type is unsigned char rather than bool
unsigned char scene_ready(unsigned short scene)
{
    file_list_clear(&load_list);
    load_list_add_scene_files(scene);
    if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 1)) {
        return 0;
    }
    unsigned short map;
    unsigned short stage;
    unsigned char with_characters;
    unsigned char with_objects;
    unsigned char with_items;
    unsigned char unused;
    int reserve;
    scene_place_get(scene, &map, &stage, &with_characters, &with_objects,
                    &with_items, &unused, &reserve);
    // @bug uninitialized: scene_place_get leaves map and the other outputs
    // untouched for an out-of-range scene
    if (map != MAP_NONE) {
        if (!map_row_file_address(map)) {
            return 0;
        }
        if (!scene_stages_resident(scene, map, stage, with_characters,
                                   with_objects, with_items, reserve)) {
            return 0;
        }
    } else {
        stage = units[0].stage;
        file_list_clear(&load_list);
        // @bug logic: items assigned to player slots 0, 1 and 2 are pending
        // again on every call. reloading them keeps the queue busy indefinitely
        load_list_add_scene_units(scene);
        if (!file_list_is_resident(0, 0, &load_list, stage, 1)) {
            return 0;
        }
    }
    return !load_queue_busy();
}

// @hack link: preload_request_set's stores are repeated here instead of calling
// it with STAGE_FILE_RESERVE. this keeps preload_request_set_file_reserve a
// separate function that scene_command_place calls
void preload_request_set_file_reserve(unsigned short scene, unsigned short map,
                                      unsigned short stage,
                                      unsigned char with_characters,
                                      unsigned char with_objects,
                                      unsigned char with_items)
{
    load_list_kept = load_list;
    preload_request_map = map;
    preload_request_stage = stage;
    preload_request_exit = MAP_NONE;
    preload_request_kind = PRELOAD_REQUEST_SCENE;
    preload_request_scene = scene;
    preload_request_family_mask =
        family_mask_from_flags(with_characters, with_objects, with_items);
    preload_request_reserve = STAGE_FILE_RESERVE;
}

void preload_request_set(unsigned short scene, unsigned short map,
                         unsigned short stage, unsigned char with_characters,
                         unsigned char with_objects, unsigned char with_items,
                         int reserve)
{
    load_list_kept = load_list;
    preload_request_map = map;
    preload_request_stage = stage;
    preload_request_exit = MAP_NONE;
    preload_request_kind = PRELOAD_REQUEST_SCENE;
    preload_request_scene = scene;
    preload_request_family_mask =
        family_mask_from_flags(with_characters, with_objects, with_items);
    preload_request_reserve = reserve;
}

bool scene_place_load(unsigned short scene)
{
    file_list_clear(&load_list);
    load_list_add_scene_files(scene);
    if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 1)) {
        FileAddress start = (FileAddress)loaded_files[LOADED_SCENE_FILES].data;
        file_blocks_set_kept_in_range(start, start + LOADED_SCENE_FILES_SIZE,
                                      0);
        load_queue_unload_range(start, start + LOADED_SCENE_FILES_SIZE);
        // @hack redundant: load_list emptied and filled again with the files
        // it holds already
        file_list_clear(&load_list);
        load_list_add_scene_files(scene);
        load_queue_reload_range(
            (FileAddress)loaded_files[LOADED_SCENE_FILES].data,
            (FileAddress)loaded_files[LOADED_SCENE_FILES].data +
                LOADED_SCENE_FILES_SIZE);
    }
    file_list_clear(&load_list);
    load_list_add_scene_units(scene);
    unsigned short map;
    unsigned short stage;
    unsigned char with_characters;
    unsigned char with_objects;
    unsigned char with_items;
    unsigned char unused;
    int reserve;
    scene_place_get(scene, &map, &stage, &with_characters, &with_objects,
                    &with_items, &unused, &reserve);
    // @bug uninitialized: an out-of-range scene leaves the map and stage
    // uninitialized in the preload request
    if (map != MAP_NONE) {
        preload_request_set(scene, map, stage, with_characters, with_objects,
                            with_items, reserve);
        return true;
    }
    stage = units[0].stage;
    // always queue against MAP_YASIKI_00, even for stages on other maps
    load_queue_kept_list(scene, MAP_YASIKI_00, stage);
    return false;
}

void stage_piece_shown_set(unsigned short stage, unsigned char index,
                           unsigned char value)
{
    unsigned char stage_at = stage_find(stage);
    // @hack redundant: the index test, which an unsigned char always passes
    if (stage_at < STAGES && index < STAGE_PIECES &&
        stages[stage_at].pieces[index].used) {
        stages[stage_at].pieces[index].shown = value;
    }
}

void stage_placements_queue(unsigned short stage)
{
    stage_files_queue(
        map_current, stage, stage_reserve(stage),
        map_sections[MAP_SECTION_SPACE], map_sections[MAP_SECTION_PLACEMENTS],
        map_sections[MAP_SECTION_EVENTS], map_sections[MAP_SECTION_FAMILIES]);
}

void stage_placements_queue_masked(unsigned short stage,
                                   unsigned char with_characters,
                                   unsigned char with_objects,
                                   unsigned char with_items)
{
    unsigned char saved = template_family_mask;
    template_family_mask =
        family_mask_from_flags(with_characters, with_objects, with_items);
    // @hack link: this repeats the call inside stage_placements_queue instead
    // of calling it. the copy keeps stage_placements_queue_masked a separate
    // function that scene_command_placements_queue calls
    stage_files_queue(
        map_current, stage, stage_reserve(stage),
        map_sections[MAP_SECTION_SPACE], map_sections[MAP_SECTION_PLACEMENTS],
        map_sections[MAP_SECTION_EVENTS], map_sections[MAP_SECTION_FAMILIES]);
    template_family_mask = saved;
}

bool stage_files_found(unsigned short stage)
{
    bool found = false;
    file_list_clear(&load_list);
    load_list_add_placements(
        map_sections[MAP_SECTION_SPACE], stage, stage_reserve(stage),
        map_sections[MAP_SECTION_PLACEMENTS], map_sections[MAP_SECTION_EVENTS]);
    if (file_list_is_resident(0, 0, &load_list, stage, 0)) {
        found = true;
    }
    return found;
}

void stage_files_release(unsigned short stage)
{
    stage_end_and_move_units(stage);
    file_blocks_unkeep_owner(stage);
    load_queue_unload_owner(stage);
    // @hack redundant: the stage ended again, which the first call cleared
    stage_end_and_move_units(stage);
}

void stage_files_release_listed(unsigned short stage)
{
    stage_files_release(stage);
    if (script_stages_remove(stage)) {
        area_stages_update();
    }
}
