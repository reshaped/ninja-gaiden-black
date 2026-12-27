// the scene's commands from SCENE_COMMAND_LOAD to SCENE_COMMAND_UNIT_POSE: its
// loads, its camera and its cast

#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/mode.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "character/info.h"
#include "character/move.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "item/info.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/stream.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/info.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "scene/make.h"
#include "scene/scene.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

struct SceneLoadCommand {
    unsigned short code;
    unsigned short mode; // a SceneLoadMode, which says what value is
    unsigned short kind; // a SceneLoadKind, for SCENE_LOAD_MODE_ADD
    unsigned short value;
    unsigned short number; // the row, for SCENE_LOAD_MODE_ADD
    // 0 for the blocks filed under scene_current, and any other for those of no
    // scene (file/block.h). SCENE_LOAD_MODE_STAGE_RELEASE needs 0
    unsigned short sceneless;
};

struct SceneCameraScriptCommand {
    unsigned short code;
    // zero-based index among SCENE_LOAD_CAMERA_PATHS entries, or a
    // CameraScriptExit (camera/script.h) if sets_exit is nonzero
    unsigned short file_or_exit;
    unsigned short label; // where the script starts
    unsigned short sets_exit; // 0 to run a script
};

struct SceneCameraTargetCommand {
    unsigned short code;
    unsigned short kind; // a CameraTargetKind
    float point[3];
    // the target's point, or CAMERA_TARGET_ORBIT's tilt and turn in degrees
    float look_at[3];
    // CAMERA_TARGET_EYE_WIDTH's width, or CAMERA_TARGET_ORBIT's distance
    float width;
    // CAMERA_TARGET_UNIT_SPACE's unit
    unsigned short unit_load_kind; // a SceneLoadKind
    unsigned short unit_kind;
    unsigned short unit_number;
    short unk_26;
    unsigned char cut;
    unsigned char exit_cut;
    unsigned char exit_begin_from;
    char pad_2b;
};

struct SceneCameraPathCommand {
    unsigned short code;
    // 0 for a path of the scene file's block, and any other for one of a
    // SCENE_LOAD_CAMERA_PATHS file
    unsigned short source;
    unsigned char kind; // a CameraTargetKind
    char pad_5;
    // its place among the list's SCENE_LOAD_CAMERA_PATHS entries, from 0
    unsigned char file;
    unsigned char count; // the path's points, for a path of a file alone
    unsigned char path;
    unsigned char loops;
    char pad_a[2];
    // CAMERA_TARGET_PATH_WIDTH's width, for a path of the block alone
    float width;
    unsigned char cut;
    unsigned char exit_cut;
    unsigned char exit_begin_from;
    char pad_13;
};

// a path of a SCENE_BLOCK_CAMERA_PATHS. the block begins with the offset of its
// table of these
struct SceneCameraPath {
    int points; // the offset of its CameraPathPoints from the block's start
    unsigned short count;
    char pad_6[2];
};

// a SCENE_LOAD_CAMERA_PATHS file, once loaded
struct SceneCameraFile {
    CameraScriptProgram *program;
    CameraPathPoint **paths;
};

struct SceneCharacterMakeCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short start_move;
    unsigned char side;
    char pad_9;
    unsigned short with_slot_items; // not 0 to give it scene_slot_items
    float position[3];
    int angle_x;
    int angle_y;
    int angle_z;
};

struct SceneObjectMakeCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short start_move;
    float position[3];
    int angle_x;
    int angle_y;
    int angle_z;
};

struct SceneItemMakeCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short start_move;
    unsigned char side;
    char pad_9[3];
    float position[3];
    int angle_x;
    int angle_y;
    int angle_z;
};

// the layout of the three commands that remove a unit
struct SceneUnitRemoveCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    char pad_6[2];
};

struct SceneCharacterMoveCommand {
    unsigned short code;
    unsigned short from_slot; // 0 to start a motion, not a slot's move
    unsigned short kind;
    unsigned short number;
    unsigned short motion_or_slot;
    char pad_a[2];
};

struct SceneObjectMoveCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short move;
};

struct SceneUnitShownCommand {
    unsigned short code;
    unsigned short shown;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    char pad_a[2];
};

struct SceneUnitPoseCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    float position[3];
    float degrees[3]; // about x, y and z
};

// templates filled by the commands that make a unit, except scene_slot_items,
// which scene_command_slot_items fills

Unit scene_unit;

ObjectInfo scene_object_info;

unsigned short scene_slot_items[CHARACTER_SLOTS];

CharacterInfo scene_character_info;

ItemInfo scene_item_info;

void scene_command_load(SceneLoadCommand **at)
{
    SceneLoadCommand *command = *at;
    switch (command->mode) {
    case SCENE_LOAD_MODE_ADD: {
        unsigned short kind = command->kind;
        unsigned short value =
            unit_kind_remap(scene_kind_family(kind), command->value);
        unsigned char number = (unsigned char)command->number;
        // @hack spelling: scene_list_entry_add is written out, adding its rows
        // and files through load_list_add_stage_row, load_list_add_stage_row_at
        // and load_list_add, though a call to it could replace all this
        switch (kind) {
        case SCENE_LOAD_CHARACTER:
            file_list_add_kind_row(&load_list, UNIT_CHARACTER,
                                   unit_kind_remap(UNIT_CHARACTER, value),
                                   number);
            break;
        case SCENE_LOAD_OBJECT:
            file_list_add_kind_row(&load_list, UNIT_OBJECT,
                                   unit_kind_remap(UNIT_OBJECT, value), number);
            break;
        case SCENE_LOAD_ITEM:
        case SCENE_LOAD_ITEM_KEY:
            file_list_add_kind_row(&load_list, UNIT_ITEM,
                                   unit_kind_remap(UNIT_ITEM, value), number);
            break;
        case SCENE_LOAD_STAGE: {
            int trail = stage_row_trail(value);
            // @hack redundant: ROW_CHOSEN gets its own call to
            // load_list_add_stage_row. load_list_add_stage_row_at with number
            // covers that case too
            if (number == ROW_CHOSEN) {
                load_list_add_stage_row(value, trail);
            } else {
                load_list_add_stage_row_at(value, trail, number);
            }
            break;
        }
        case SCENE_LOAD_SCRIPT:
        case SCENE_LOAD_FILE:
        case SCENE_LOAD_CAMERA_PATHS:
        case SCENE_LOAD_SOUND_BANK:
            load_list_add(value);
            break;
        }
        // @bug memory: nothing tests scene_load_count against SCENE_LOADS. a
        // load past the last is written past scene_loads
        scene_loads[scene_load_count].kind = (unsigned char)command->kind;
        scene_loads[scene_load_count].number = (unsigned char)command->number;
        scene_loads[scene_load_count].value = value;
        scene_load_count++;
        break;
    }
    case SCENE_LOAD_MODE_UNLOAD:
        load_list_fill_from_scene_loads();
        if (command->sceneless == 0) {
            load_queue_unload_list_here(command->value);
        } else {
            load_queue_unload_list(command->value);
        }
        break;
    case SCENE_LOAD_MODE_CLEAR:
        file_list_clear(&load_list);
        scene_load_count = 0;
        for (int i = 0; i < SCENE_LOADS; i++) {
            scene_loads[i].kind = SCENE_LOAD_END;
            scene_loads[i].number = 0;
            scene_loads[i].value = SCENE_LOAD_NO_VALUE;
        }
        break;
    case SCENE_LOAD_MODE_PLACE:
        scene_place_load(command->value);
        break;
    case SCENE_LOAD_MODE_QUEUE_NEAR:
        load_queue_list_near_owner_here(command->value);
        break;
    case SCENE_LOAD_MODE_KEEP:
        load_list_fill_from_scene_loads();
        if (command->sceneless == 0) {
            file_blocks_keep_listed_here(command->value);
        } else {
            file_blocks_keep_listed(command->value);
        }
        break;
    case SCENE_LOAD_MODE_UNKEEP:
        load_list_fill_from_scene_loads();
        if (command->sceneless == 0) {
            file_blocks_unkeep_listed_here(command->value);
        } else {
            file_blocks_unkeep_listed(command->value);
        }
        break;
    case SCENE_LOAD_MODE_PLACEMENTS:
        stage_placements_queue(command->value);
        break;
    case SCENE_LOAD_MODE_STAGE_RELEASE:
        if (command->sceneless == 0) {
            stage_files_release(command->value);
        }
        break;
    }
    *at = command + 1;
}

void scene_command_camera_follow(unsigned short **at)
{
    unsigned short *command = *at;
    camera_rig_request(camera_system.current, 0, CAMERA_MODE_FOLLOW);
    *at = command + 2;
}

void scene_command_camera_script(SceneCameraScriptCommand **at)
{
    SceneCameraScriptCommand *command = *at;
    if (command->sets_exit == 0) {
        unsigned int file;
        bool found = false;
        int n = 0;
        const SceneListEntry *entry = scene_lists[scene_index];
        for (;;) {
            if (entry->kind == SCENE_LOAD_CAMERA_PATHS) {
                if (n == command->file_or_exit) {
                    file = entry->value;
                    found = true;
                    break;
                }
                n++;
            } else if (entry->kind == SCENE_LOAD_END) {
                break;
            }
            entry++;
        }
        if (found) {
            FileAddress start;
            // @hack redundant: nothing reads end, so file_range_kept can take
            // null there
            FileAddress end;
            file_range_kept(file, &start, &end);
            CameraRequest request;
            request.unk_02 = 1;
            request.index = command->label;
            request.flags = CAMERA_REQUEST_LABEL;
#ifdef NGB_ARM64
            request.program = ngb::camera_program((void *)start);
#else
            request.program = ((SceneCameraFile *)start)->program;
#endif
            camera_rig_request(camera_system.current, &request,
                               CAMERA_MODE_SCRIPT);
            // the script is the scene's, not a unit's
            if (camera_rig_is_used(camera_system.current)) {
                camera_system.rigs[camera_system.current].modes.script.unit = 0;
            }
        }
    } else {
        unsigned char exit = (unsigned char)command->file_or_exit;
        if (camera_rig_is_used(camera_system.current) &&
            exit < CAMERA_SCRIPT_EXITS) {
            camera_system.rigs[camera_system.current].modes.script.exit = exit;
        }
    }
    *at = command + 1;
}

void scene_command_camera_target(SceneCameraTargetCommand **at)
{
    SceneCameraTargetCommand *command = *at;
    CameraRequest request;
    request.unit = 0;
    // @bug uninitialized: an unhandled kind leaves target_kind and point
    // unset in the camera request
    switch (command->kind) {
    case CAMERA_TARGET_EYE:
        request.target_kind = CAMERA_TARGET_EYE;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        break;
    case CAMERA_TARGET_EYE_TARGET:
        request.target_kind = CAMERA_TARGET_EYE_TARGET;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        point_set(&request.look_at, command->look_at[0], command->look_at[1],
                  command->look_at[2]);
        break;
    case CAMERA_TARGET_EYE_ORBIT:
        request.target_kind = CAMERA_TARGET_EYE_ORBIT;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        break;
    case CAMERA_TARGET_EYE_WIDTH:
        request.target_kind = CAMERA_TARGET_EYE_WIDTH;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        request.width = command->width;
        break;
    case CAMERA_TARGET_ORBIT:
        request.target_kind = CAMERA_TARGET_ORBIT;
        request.orbit_distance = command->width;
        request.orbit_tilt =
            angle_from_degrees_by_reciprocal(command->look_at[0]);
        request.orbit_turn =
            angle_from_degrees_by_reciprocal(command->look_at[1]);
        break;
    case CAMERA_TARGET_SUBJECT_SPACE:
        request.target_kind = CAMERA_TARGET_SUBJECT_SPACE;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        point_set(&request.look_at, command->look_at[0], command->look_at[1],
                  command->look_at[2]);
        break;
    case CAMERA_TARGET_UNIT_SPACE:
        request.target_kind = CAMERA_TARGET_UNIT_SPACE;
        point_set(&request.point, command->point[0], command->point[1],
                  command->point[2]);
        request.unit =
            scene_unit_find(scene_kind_family(command->unit_load_kind),
                            command->unit_kind, command->unit_number);
        break;
    }
    request.cut = command->cut;
    request.exit_cut = command->exit_cut;
    request.exit_begin_from = command->exit_begin_from;
    if (request.unit < UNITS) {
        camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
        camera_rig_target_slack_reset(camera_system.current);
    }
    *at = command + 1;
}

void scene_command_camera_path(SceneCameraPathCommand **at)
{
    SceneCameraPathCommand *command = *at;
    if (command->source == 0) {
        // @bug memory: a missing camera path block reads the table offset
        // from address 0
        int *block = (int *)scene_block(SCENE_BLOCK_CAMERA_PATHS);
        SceneCameraPath *paths = (SceneCameraPath *)((char *)block + *block);
        unsigned char kind = command->kind;
        CameraRequest request;
        request.path =
            (CameraPathPoint *)((char *)block + paths[command->path].points);
        request.path_count = paths[command->path].count;
        request.path_loops = command->loops;
        request.target_kind = kind;
        request.cut = command->cut;
        request.exit_cut = command->exit_cut;
        request.exit_begin_from = command->exit_begin_from;
        if (kind == CAMERA_TARGET_PATH_WIDTH) {
            request.width = command->width;
        }
        camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    } else {
        unsigned int file;
        bool found = false;
        int n = 0;
        const SceneListEntry *entry = scene_lists[scene_index];
        for (;;) {
            if (entry->kind == SCENE_LOAD_CAMERA_PATHS) {
                if (n == command->file) {
                    file = entry->value;
                    found = true;
                    break;
                }
                n++;
            } else if (entry->kind == SCENE_LOAD_END) {
                break;
            }
            entry++;
        }
        if (found) {
            FileAddress start;
            // @hack redundant: nothing reads end, so file_range_kept can take
            // null there
            FileAddress end;
            file_range_kept(file, &start, &end);
            // @bug uninitialized: CAMERA_TARGET_PATH_WIDTH reads request.width,
            // which still contains stack data
            CameraRequest request;
#ifdef NGB_ARM64
            request.path =
                ngb::camera_path((void *)start, command->path, command->count);
#else
            request.path = ((SceneCameraFile *)start)->paths[command->path];
#endif
            request.target_kind = command->kind;
            request.path_count = command->count;
            request.path_loops = command->loops;
            request.cut = command->cut;
            request.exit_cut = command->exit_cut;
            request.exit_begin_from = command->exit_begin_from;
            camera_rig_request(camera_system.current, &request,
                               CAMERA_MODE_TARGET);
        }
    }
    *at = command + 1;
}

// the load_kind that makes the player the subject again
#define SUBJECT_PLAYER 0xff

void scene_command_camera_subject(SceneUnitValueCommand **at)
{
    SceneUnitValueCommand *command = *at;
    if (command->load_kind != SUBJECT_PLAYER) {
        int index = scene_unit_find(scene_kind_family(command->load_kind),
                                    command->kind, command->number);
        if (index < UNITS) {
            camera_subject_set(&units[index], (unsigned char)command->value);
        }
    } else {
        camera_subject_reset();
    }
    *at = command + 1;
}

void scene_command_hud_shown(unsigned short **at)
{
    unsigned short *command = *at;
    hud_shown = command[1];
    if (hud_shown != 1) {
        corner_icons_reset();
    }
    *at = command + 2;
}

void scene_command_character_make(SceneCharacterMakeCommand **at)
{
    SceneCharacterMakeCommand *command = *at;
    unit_reset(&scene_unit);
    scene_unit.family = UNIT_CHARACTER;
    scene_unit.kind = command->kind;
    scene_unit.number = (unsigned char)command->number;
    scene_unit.start_move = command->start_move;
    matrix_push_base();
    matrix_rotate_y(command->angle_y);
    matrix_rotate_x(command->angle_x);
    matrix_rotate_z(command->angle_z);
    // @hack spelling: the turn is copied to a local before matrix_pop, though
    // matrix_copy_inline could write it straight into the unit's matrix
    __declspec(align(16)) Matrix turn;
    matrix_copy_inline(&turn, &matrix_current);
    matrix_pop(1);
    scene_unit.matrices[0] = turn;
    scene_unit.positions[0].x = command->position[0];
    scene_unit.positions[0].y = command->position[1];
    scene_unit.positions[0].z = command->position[2];
    scene_unit.positions[0].w = 1.0F;
    character_info_reset(&scene_character_info);
    scene_character_info.side = command->side;
    if (command->with_slot_items) {
        scene_character_info.slot_items[0] = scene_slot_items[0];
        scene_character_info.slot_items[1] = scene_slot_items[1];
        scene_character_info.slot_items[2] = scene_slot_items[2];
        scene_character_info.slot_items[3] = scene_slot_items[3];
        scene_character_info.slot_items[4] = scene_slot_items[4];
        scene_character_info.slot_items[5] = scene_slot_items[5];
        scene_character_info.slot_items[6] = scene_slot_items[6];
        scene_character_info.slot_items[7] = scene_slot_items[7];
    }
    unit_create_character_by_keys(&scene_unit, &scene_character_info);
    int index = scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (index < UNITS) {
        unit_move_clear(index, 0);
    }
    scene_made_unit_add(UNIT_CHARACTER, command->kind, command->number);
    *at = command + 1;
}

void scene_command_character_remove(SceneUnitRemoveCommand **at)
{
    SceneUnitRemoveCommand *command = *at;
    unit_remove_character_by_keys(command->kind,
                                  (unsigned char)command->number);
    scene_made_unit_remove(UNIT_CHARACTER, command->kind, command->number);
    *at = command + 1;
}

void scene_command_object_make(SceneObjectMakeCommand **at)
{
    SceneObjectMakeCommand *command = *at;
    unit_reset(&scene_unit);
    scene_unit.family = UNIT_OBJECT;
    scene_unit.kind = command->kind;
    scene_unit.number = (unsigned char)command->number;
    scene_unit.start_move = command->start_move;
    matrix_push_base();
    matrix_rotate_y(command->angle_y);
    matrix_rotate_x(command->angle_x);
    matrix_rotate_z(command->angle_z);
    // @hack spelling: the turn is copied to a local before matrix_pop, though
    // matrix_copy_inline could write it straight into the unit's matrix
    __declspec(align(16)) Matrix turn;
    matrix_copy_inline(&turn, &matrix_current);
    matrix_pop(1);
    scene_unit.matrices[0] = turn;
    scene_unit.positions[0].x = command->position[0];
    scene_unit.positions[0].y = command->position[1];
    scene_unit.positions[0].z = command->position[2];
    scene_unit.positions[0].w = 1.0F;
    scene_object_info.used = 0;
    scene_object_info.info_byte = 0;
    scene_object_info.part_count = 0;
    scene_object_make(&scene_unit, &scene_object_info);
    scene_made_unit_add(UNIT_OBJECT, command->kind, command->number);
    *at = command + 1;
}

void scene_command_object_remove(SceneUnitRemoveCommand **at)
{
    SceneUnitRemoveCommand *command = *at;
    unsigned char index =
        unit_find(UNIT_OBJECT, unit_kind_remap(UNIT_OBJECT, command->kind),
                  (unsigned char)command->number);
    if (index < UNITS) {
        unit_remove_object(index, &units[index]);
    }
    scene_made_unit_remove(UNIT_OBJECT, command->kind, command->number);
    *at = command + 1;
}

void scene_command_item_make(SceneItemMakeCommand **at)
{
    SceneItemMakeCommand *command = *at;
    unsigned short kind = unit_kind_remap(UNIT_ITEM, command->kind);
    unit_reset(&scene_unit);
    scene_unit.family = UNIT_ITEM;
    scene_unit.kind = kind;
    scene_unit.number = (unsigned char)command->number;
    scene_unit.start_move = command->start_move;
    matrix_push_base();
    matrix_rotate_y(command->angle_y);
    matrix_rotate_x(command->angle_x);
    matrix_rotate_z(command->angle_z);
    // @hack spelling: the turn is copied to a local before matrix_pop, though
    // matrix_copy_inline could write it straight into the unit's matrix
    __declspec(align(16)) Matrix turn;
    matrix_copy_inline(&turn, &matrix_current);
    matrix_pop(1);
    scene_unit.matrices[0] = turn;
    scene_unit.positions[0].x = command->position[0];
    scene_unit.positions[0].y = command->position[1];
    scene_unit.positions[0].z = command->position[2];
    scene_unit.positions[0].w = 1.0F;
    item_info_clear(&scene_item_info);
    scene_item_info.side = command->side;
    scene_item_make(&scene_unit, &scene_item_info);
    scene_made_unit_add(UNIT_ITEM, kind, command->number);
    *at = command + 1;
}

void scene_command_item_remove(SceneUnitRemoveCommand **at)
{
    SceneUnitRemoveCommand *command = *at;
    unsigned char index =
        unit_find(UNIT_ITEM, unit_kind_remap(UNIT_ITEM, command->kind),
                  (unsigned char)command->number);
    if (index < UNITS) {
        unit_remove_item(index, &units[index]);
    }
    // @bug logic: scene_command_item_make recorded the kind unit_kind_remap
    // gives, and this looks for the command's own. the entry of an item with a
    // stand-in stays in use
    scene_made_unit_remove(UNIT_ITEM, command->kind, command->number);
    *at = command + 1;
}

void scene_command_stage_add(unsigned short **at)
{
    unsigned short *command = *at;
    unsigned short stage = command[1];
    if (script_stages_add(stage) == SCRIPT_STAGE_ADDED) {
        area_stages_update();
    }
    stage_load_blocking(map_current, stage);
    *at = command + 2;
}

void scene_command_character_move(SceneCharacterMoveCommand **at)
{
    SceneCharacterMoveCommand *command = *at;
    int index = scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (index < UNITS) {
        if (command->from_slot == 0) {
            unit_move_clear(index, 0);
            units[index].motion_request = MOTION_REQUEST_START;
            units[index].motion = command->motion_or_slot;
        } else {
            unit_move_start(index, unit_move_for_slot_inline(
                                       &units[index],
                                       (unsigned char)command->motion_or_slot));
        }
    }
    *at = command + 1;
}

void scene_command_object_move(SceneObjectMoveCommand **at)
{
    SceneObjectMoveCommand *command = *at;
    unit_object_move_set(command->kind, (unsigned char)command->number,
                         command->move);
    *at = command + 1;
}

void scene_command_unit_shown(SceneUnitShownCommand **at)
{
    SceneUnitShownCommand *command = *at;
    unsigned short family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            units[index].shown = (unsigned char)command->shown;
        }
    }
    *at = command + 1;
}

void scene_command_unit_pose(SceneUnitPoseCommand **at)
{
    SceneUnitPoseCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family == UNIT_NO_FAMILY) {
        *at = command + 1;
        return;
    }
    int index = scene_unit_find(family, command->kind, command->number);
    if (index < UNITS) {
        units[index].positions[0].x = command->position[0];
        units[index].positions[0].y = command->position[1];
        units[index].positions[0].z = command->position[2];
        units[index].positions[0].w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees_by_reciprocal(command->degrees[1]));
        matrix_rotate_x(angle_from_degrees_by_reciprocal(command->degrees[0]));
        matrix_rotate_z(angle_from_degrees_by_reciprocal(command->degrees[2]));
        matrix_copy_inline(&units[index].matrices[0], &matrix_current);
        matrix_pop(1);
    }
    *at = command + 1;
}
