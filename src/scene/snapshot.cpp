
#include <string.h>
#include "camera/request.h"
#include "camera/rig.h"
#include "character/info.h"
#include "contact/task.h"
#include "event/event.h"
#include "event/template.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/play.h"
#include "game/world.h"
#include "item/info.h"
#include "item/unit.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/load.h"
#include "map/map.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/info.h"
#include "save/player_state.h"
#include "save/watched_totals.h"
#include "scene/make.h"
#include "scene/scene.h"
#include "scene/snapshot.h"
#include "stage/collision.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/create.h"
#include "unit/remove.h"
#include "unit/unit.h"

// restoring a unit frees its snapshot and the corresponding info slot

struct UnitSnapshot {
    Matrix matrix; // matrices[0]
    Vector position; // positions[0]
    unsigned short kind;
    unsigned short coloring;
    unsigned short move;
    unsigned short start_move;
    unsigned short stage;
    unsigned char family; // UNIT_NO_FAMILY where no unit is kept
    unsigned char number;
    unsigned char tag;
    unsigned char shown;
    unsigned char sounds_and_effects_off;
    unsigned char carrier;
    unsigned char room;
    unsigned char record;
    char pad_62[0xe];
};

struct CharacterInfoSnapshot {
    unsigned short group;
    unsigned short slot_items[CHARACTER_SLOTS];
    unsigned char in_use;
    unsigned char side;
    unsigned char decision_byte;
    unsigned char slot_numbers[CHARACTER_SLOTS];
    char pad_1d;
};

struct ItemInfoSnapshot {
    unsigned char in_use;
    unsigned char side;
    unsigned char info_byte;
};

struct ObjectInfoSnapshot {
    unsigned char used;
    unsigned char info_byte;
};

void snapshot_slot_items_drop(void);
void snapshot_children_drop(void);
void unit_to_snapshot(UnitSnapshot *kept, const Unit *unit);
void character_info_to_snapshot(CharacterInfoSnapshot *kept,
                                const CharacterInfo *info);
bool data_child_is_listed(unsigned char child_family, unsigned short child_kind,
                          unsigned char family, unsigned short kind);

unsigned short snapshot_script_stages[AREA_STAGES];

// the stages' ids, STAGE_ID_NONE for one not in use
unsigned short snapshot_stages[STAGES];

unsigned short snapshot_map; // map_current

EventSnapshot snapshot_events[EVENTS];

unsigned char snapshot_mark_box_list;

ObjectInfoSnapshot snapshot_object_infos[OBJECTS];

ItemInfoSnapshot snapshot_item_infos[ITEM_RECORDS];

UnitSnapshot snapshot_units[UNITS];

CharacterInfoSnapshot snapshot_character_infos[CHARACTERS];

MapFrame snapshot_map_frame; // the current one

void play_snapshot_save(void)
{
    item_units_finish_all(ITEM_FINISH_UNKEPT_AND_EQUIP);
    for (int i = 0; i < UNITS; i++) {
        snapshot_units[i].family = UNIT_NO_FAMILY;
        if (units[i].family != UNIT_NO_FAMILY) {
            unit_to_snapshot(&snapshot_units[i], &units[i]);
        }
    }
    for (int i = 0; i < CHARACTERS; i++) {
        snapshot_character_infos[i].in_use = 0;
        if (character_infos[i].in_use) {
            character_info_to_snapshot(&snapshot_character_infos[i],
                                       &character_infos[i]);
        }
    }
    for (int i = 0; i < ITEM_RECORDS; i++) {
        snapshot_item_infos[i].in_use = 0;
        if (item_infos[i].in_use) {
            snapshot_item_infos[i].in_use = item_infos[i].in_use;
            snapshot_item_infos[i].side = item_infos[i].side;
            snapshot_item_infos[i].info_byte = item_infos[i].info_byte;
        }
    }
    for (int i = 0; i < OBJECTS; i++) {
        snapshot_object_infos[i].used = 0;
        if (object_infos[i].used) {
            snapshot_object_infos[i].used = object_infos[i].used;
            snapshot_object_infos[i].info_byte = object_infos[i].info_byte;
        }
    }
    snapshot_slot_items_drop();
    snapshot_children_drop();
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            snapshot_stages[i] = stages[i].id;
        } else {
            snapshot_stages[i] = STAGE_ID_NONE;
        }
    }
    row_choices_save();
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices[i].family = UNIT_NO_FAMILY;
        stage_row_choices[i].stage = FILE_KEY_NONE;
    }
    // @hack spelling: the copy starts with state and runs_done. it can follow
    // the field order in EventSnapshot
    for (int i = 0; i < EVENTS; i++) {
        snapshot_events[i].state = events[i].state;
        snapshot_events[i].runs_done = events[i].runs_done;
        snapshot_events[i].action_steps = events[i].action_steps;
        snapshot_events[i].spent_steps = events[i].spent_steps;
        snapshot_events[i].held_steps = events[i].held_steps;
    }
    snapshot_map = map_current;
    snapshot_map_frame = map_frames[map_frame_current];
    snapshot_mark_box_list = mark_box_list;
    memcpy(snapshot_script_stages, script_stages,
           sizeof snapshot_script_stages);
}

// unit_create_character_by_keys equips slot items when rebuilding the carrier
void snapshot_slot_items_drop(void)
{
    for (int i = 0; i < UNITS; i++) {
        UnitSnapshot *kept = &snapshot_units[i];
        if (kept->family == UNIT_ITEM && kept->carrier != UNIT_NONE) {
            UnitSnapshot *carrier = &snapshot_units[kept->carrier];
            if (carrier->family == UNIT_CHARACTER) {
                CharacterInfoSnapshot *info =
                    &snapshot_character_infos[carrier->record];
                if (info->in_use) {
                    for (int j = 0; j < CHARACTER_SLOTS; j++) {
                        if (kept->kind == info->slot_items[j] &&
                            kept->number == info->slot_numbers[j]) {
                            kept->family = UNIT_NO_FAMILY;
                        }
                    }
                }
            }
        }
    }
}

// unit_children_make rebuilds listed children along with the carrier
void snapshot_children_drop(void)
{
    for (int i = 0; i < UNITS; i++) {
        UnitSnapshot *kept = &snapshot_units[i];
        if (kept->family != UNIT_NO_FAMILY && kept->carrier != UNIT_NONE) {
            UnitSnapshot *carrier = &snapshot_units[kept->carrier];
            if (carrier->family != UNIT_NO_FAMILY &&
                data_child_is_listed(kept->family, kept->kind, carrier->family,
                                     carrier->kind)) {
                kept->family = UNIT_NO_FAMILY;
            }
        }
    }
}

void unit_from_snapshot(Unit *unit, const UnitSnapshot *kept)
{
    unit->matrices[0] = kept->matrix;
    unit->positions[0] = kept->position;
    unit->kind = kept->kind;
    unit->coloring = kept->coloring;
    unit->move = kept->move;
    unit->start_move = kept->start_move;
    unit->stage = kept->stage;
    unit->family = kept->family;
    unit->number = kept->number;
    unit->tag = kept->tag;
    unit->shown = kept->shown;
    unit->sounds_and_effects_off = kept->sounds_and_effects_off;
    unit->carrier = kept->carrier;
    unit->room = kept->room;
    unit->record = kept->record;
}

void unit_to_snapshot(UnitSnapshot *kept, const Unit *unit)
{
    kept->matrix = unit->matrices[0];
    kept->position = unit->positions[0];
    kept->kind = unit->kind;
    kept->coloring = unit->coloring;
    kept->move = unit->move;
    kept->start_move = unit->start_move;
    kept->stage = unit->stage;
    kept->family = unit->family;
    kept->number = unit->number;
    kept->tag = unit->tag;
    kept->shown = unit->shown;
    kept->sounds_and_effects_off = unit->sounds_and_effects_off;
    kept->carrier = unit->carrier;
    kept->room = unit->room;
    kept->record = unit->record;
}

void character_info_from_snapshot(CharacterInfo *info,
                                  const CharacterInfoSnapshot *kept)
{
    info->group = kept->group;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        info->slot_items[i] = kept->slot_items[i];
        info->slot_numbers[i] = kept->slot_numbers[i];
    }
    info->in_use = kept->in_use;
    info->side = kept->side;
    info->decision_byte = kept->decision_byte;
}

void character_info_to_snapshot(CharacterInfoSnapshot *kept,
                                const CharacterInfo *info)
{
    kept->group = info->group;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        kept->slot_items[i] = info->slot_items[i];
        kept->slot_numbers[i] = info->slot_numbers[i];
    }
    kept->in_use = info->in_use;
    kept->side = info->side;
    kept->decision_byte = info->decision_byte;
}

bool data_child_is_listed(unsigned char child_family, unsigned short child_kind,
                          unsigned char family, unsigned short kind)
{
    bool listed = false;
    const int *child = data_children_find(family, kind);
    if (child) {
        // @hack spelling: each entry steps child one word past its family and
        // then CHILD_WORDS - 1, though child[0], child[1] and one child +=
        // CHILD_WORDS read it the same
        unsigned char entry_family = (unsigned char)*child++;
        unsigned short entry_kind = (unsigned short)*child;
        child += CHILD_WORDS - 1;
        while (entry_family != UNIT_NO_FAMILY) {
            if (entry_family == child_family && entry_kind == child_kind) {
                listed = true;
                break;
            }
            entry_family = (unsigned char)*child++;
            entry_kind = (unsigned short)*child;
            child += CHILD_WORDS - 1;
        }
    }
    return listed;
}

void play_snapshot_restore(void)
{
    if (scene_current == SCENE_YASIKI_AYANE) {
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
    }
    units_remove_all();
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices[i].family = UNIT_NO_FAMILY;
        stage_row_choices[i].stage = FILE_KEY_NONE;
    }
    row_choices_restore();
    unsigned short map = snapshot_map;
    map_current = map;
    watched_changed[WATCHED_MAP] = 1;
    int other = map_frame_current ^ 1;
    if (map_frame_maps[other] == map) {
        map_frame_current = other;
    } else if (map_frame_maps[map_frame_current] != map) {
        // @bug logic: other_map_load targets the inactive frame. switching
        // first loads the map into the old frame, leaving map_file and the
        // sections below pointed at a different map
        map_frame_current = other;
        other_map_load(map);
    }
    map_frames[map_frame_current] = snapshot_map_frame;
    map_frame_clear(map_frame_current ^ 1);
    map_file =
        (MapFile *)loaded_files[LOADED_MAP_FILES + map_frame_current].data;
    for (int i = 0; i < STAGES; i++) {
        stage_unload(&stages[i]);
    }
    map_space_reset();
    contact_clear();
    if (camera_rig_mode != CAMERA_MODE_FOLLOW) {
        camera_rig_request(camera_system.current, 0, CAMERA_MODE_FOLLOW);
    }
    map_file_sections_resolve(map_sections, map_file);
    room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
    events_load(map_sections[MAP_SECTION_EVENTS]);
    volumes_load(map_sections[MAP_SECTION_VOLUMES]);
    stream_areas_load(map_sections[MAP_SECTION_SPACE]);
    placements_group_data_load();
    for (int i = 0; i < STAGES; i++) {
        unsigned short stage = snapshot_stages[i];
        if (stage != STAGE_ID_NONE) {
            file_blocks_keep_owner(stage);
            stage_build(map_current, stage, map_sections[MAP_SECTION_SPACE]);
            stage_rooms_take(stage, map_sections[MAP_SECTION_ROOMS]);
            stage_collision_rebuild(stage);
            stage_pieces_hide(stage);
        }
    }
    for (int i = 0; i < UNITS; i++) {
        UnitSnapshot *kept = &snapshot_units[i];
        if (kept->family == UNIT_NO_FAMILY) {
            continue;
        }
        unit_reset(&template_unit);
        unit_from_snapshot(&template_unit, kept);
        template_unit.start_move = template_unit.move;
        switch (template_unit.family) {
        case UNIT_ITEM: {
            ItemInfoSnapshot *kept_info =
                &snapshot_item_infos[template_unit.record];
            if (!kept_info->in_use) {
                continue;
            }
            // @hack spelling: keep these stores out of ItemInfo field order
            template_item_info.in_use = kept_info->in_use;
            template_item_info.side = kept_info->side;
            template_item_info.damage = 0;
            template_item_info.damage_scale = 1.0F;
            template_item_info.part_count = 0;
            template_item_info.info_byte = kept_info->info_byte;
            scene_item_make(&template_unit, &template_item_info);
            kept_info->in_use = 0;
            break;
        }
        case UNIT_OBJECT: {
            ObjectInfoSnapshot *kept_info =
                &snapshot_object_infos[template_unit.record];
            if (!kept_info->used) {
                continue;
            }
            // @hack spelling: part_count precedes info_byte here. the stores
            // can follow ObjectInfo field order
            template_object_info.used = kept_info->used;
            template_object_info.part_count = 0;
            template_object_info.info_byte = kept_info->info_byte;
            scene_object_make(&template_unit, &template_object_info);
            kept_info->used = 0;
            break;
        }
        case UNIT_CHARACTER: {
            CharacterInfoSnapshot *kept_info =
                &snapshot_character_infos[template_unit.record];
            if (!kept_info->in_use) {
                continue;
            }
            character_info_reset(&template_info);
            character_info_from_snapshot(&template_info, kept_info);
            // the character starts in the move of its slot 0
            template_unit.start_move = UNIT_START_SLOT;
            unit_create_character_by_keys(&template_unit, &template_info);
            kept_info->in_use = 0;
            break;
        }
        default:
            continue;
        }
        kept->family = UNIT_NO_FAMILY;
    }
    player_state_restore(false);
    // @hack spelling: the restore writes state and runs_done before the other
    // fields. the assignments can follow EventSnapshot order
    for (int i = 0; i < EVENTS; i++) {
        events[i].state = snapshot_events[i].state;
        events[i].runs_done = snapshot_events[i].runs_done;
        events[i].action_steps = snapshot_events[i].action_steps;
        events[i].spent_steps = snapshot_events[i].spent_steps;
        events[i].held_steps = snapshot_events[i].held_steps;
    }
    mark_box_list = snapshot_mark_box_list;
    memcpy(script_stages, snapshot_script_stages, sizeof script_stages);
    area_stages_update();
    if (scene_current == SCENE_TLNA_06_SHADE ||
        scene_current == SCENE_TLNB_FLAKES ||
        scene_current == SCENE_MAKAI_22_SPRAYS) {
        play_looks_reset(true);
    } else {
        play_looks_reset(false);
    }
    map_state = MAP_STATE_STARTED;
    switch (scene_current) {
    case SCENE_TOMB_KASEK:
    case SCENE_SUIRO_YOKU:
    case PLAYER_SET_0_SCENE:
    case SCENE_TLNB_05_TAIKE:
    case SCENE_BOFF_BURST:
        rooms_update(ROOMS_HOLD_CAMERA_AND_MUSIC);
        break;
    default:
        rooms_update(ROOMS_UPDATE_CAMERA_AND_MUSIC);
        break;
    }
    active_rooms_collect();
}
