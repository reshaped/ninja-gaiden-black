#include <string.h>
#include "ai/group.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "character/info.h"
#include "character/look.h"
#include "character/move.h"
#include "contact/settle.h"
#include "effect/unit.h"
#include "event/template.h"
#include "game/difficulty.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/carried.h"
#include "item/hand.h"
#include "item/info.h"
#include "item/placement.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/file.h"
#include "map/room.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/material_fade.h"
#include "model/model.h"
#include "object/info.h"
#include "object/object.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "sound/play.h"
#include "stage/stage.h"
#include "unit/create.h"
#include "unit/place.h"
#include "unit/remove.h"
#include "unit/unit.h"

#define COLORING_FADE_FRAMES 10

// health multiplier for the current difficulty, default 1
static inline float difficulty_health_scale(void)
{
    float scale = 1.0F;
    int i = 0;
    unsigned char key = difficulty_scales[i].difficulty;
    float value = difficulty_scales[i].health_scale;
    while (key < DIFFICULTIES) {
        if (key == saved_game.difficulty) {
            scale = value;
            break;
        }
        i++;
        key = difficulty_scales[i].difficulty;
        value = difficulty_scales[i].health_scale;
    }
    return scale;
}

// null counts as the player
static inline bool character_info_is_player(CharacterInfo *info)
{
    return !info || info - character_infos == 0;
}

void unit_create_character(unsigned char index, Unit *from,
                           CharacterInfo *from_info)
{
    Unit *unit = &units[index];
    unit_reset(unit);
    unit->family = from->family;
    unit->kind = from->kind;
    unit->number = from->number;
    unit->tag = from->tag;
    unit->record = from->record;
    CharacterInfo *info = &character_infos[from->record];
    character_info_reset(info);
    unit->stage = from->stage;
    unit->room = from->room;
    info->in_use = 1;
    info->side = from_info->side;
    info->decision_byte = from_info->decision_byte;
    info->request_script_allowed = from_info->request_script_allowed;
    unit_bind(unit);
    // @hack spelling: expand unit_setup_with_children here
    int *children = unit_setup(index);
    if (children) {
        unit_children_make(index, unit, children);
    }
    part_looks_reset(from->record);
    unsigned short move = from->start_move;
    if (move != MOVE_NONE && (move & UNIT_START_SLOT)) {
        from->start_move = unit_move_for_slot_inline(unit, move);
    }
    unit_restart_at(index, from->start_move, from->position,
                    &from->matrices[0]);
    if (unit->stage == STAGE_ID_NONE || unit->room == ROOM_NONE) {
        unit_room_find(unit);
    }
    if (from_info->group != GROUP_NO_ID) {
        unit_companions_join(from_info->group, index);
        info->group = from_info->group;
    }
    int i;
    for (i = 0; i < CHARACTER_SLOTS; i++) {
        if (from_info->slot_items[i] != ITEM_NONE) {
            info->slot_items[i] = from_info->slot_items[i];
            // @hack spelling: subtract character_infos instead of testing
            // unit->record
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
            }
            unit_character_item_apply(index, i, info->slot_items[i]);
        }
    }
    i = 0;
    do {
        unsigned short health_max = template_info.health_max[i];
        if (health_max != HEALTH_UNUSED) {
            unsigned short health = template_info.health[i];
            if (health != HEALTH_UNUSED) {
                if (info->health_max[i] > health_max) {
                    info->health_max[i] = health_max;
                }
                if (info->health[i] > health) {
                    info->health[i] = health;
                }
            }
        }
        i++;
    } while (i < HEALTH_WORDS);
    info->health_max_total = 0;
    info->health_total = 0;
    i = 0;
    do {
        if (info->health_max[i] != HEALTH_UNUSED) {
            info->health_max_total += info->health_max[i];
            // @bug logic: adding health_max instead of health overstates the
            // total for an injured character until the next gain or loss
            info->health_total += info->health_max[i];
        }
        i++;
    } while (i < HEALTH_WORDS);
    if (template_info.points_max > 0 && template_info.points > 0) {
        info->points_max = template_info.points_max;
        info->points = template_info.points;
    }
    if (info->side == SIDE_FOE) {
        float scale = difficulty_health_scale();
        info->health_max_total =
            (unsigned short)FLOAT_WORD((info->health_max_total * scale));
        info->health_total =
            (unsigned short)FLOAT_WORD((info->health_total * scale));
        for (i = 0; i < HEALTH_WORDS; i++) {
            if (info->health[i] != HEALTH_UNUSED) {
                info->health[i] =
                    (unsigned short)FLOAT_WORD((info->health[i] * scale));
            }
            if (info->health_max[i] != HEALTH_UNUSED) {
                info->health_max[i] =
                    (unsigned short)FLOAT_WORD((info->health_max[i] * scale));
            }
        }
    }
    short coloring = from->coloring;
    if (coloring != unit->coloring && unit->model) {
        unit->coloring = coloring;
        material_fades_start(unit->model, coloring, MATERIAL_FADE_LINEAR, 0);
    }
    unit->shown = from->shown;
    unit->sounds_and_effects_off = from->sounds_and_effects_off;
    unit_trail_cloths_and_effects_reset(index);
    if (index == 0) {
        color_list_read(map_sections[MAP_SECTION_COLOURS], unit->stage);
    }
    unit->fresh = 1;
    // @hack spelling: test the player twice instead of grouping all six flags
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
}

void unit_character_items_equip(unsigned char index)
{
    Unit *unit = &units[index];
    if (unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return;
    }
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        if (info->slot_items[i] != ITEM_NONE) {
            character_item_equip(i, index, info->slot_items[i]);
        }
    }
}

unsigned char unit_create_object(Unit *from, ObjectInfo *info)
{
    ObjectPlacement placement;
    object_placement_reset(&placement);
    placement.kind = from->kind;
    placement.number = from->number;
    if (from->start_move != MOVE_NONE) {
        placement.move = from->start_move;
    }
    vector_copy(&placement.position, &from->positions[0]);
    matrix_copy_inline(&placement.matrix, &from->matrices[0]);
    placement.info_byte = info->info_byte;
    placement.stage = from->stage;
    placement.room = from->room;
    int index = object_make(&placement);
    if (index < UNITS) {
        Unit *unit = &units[index];
        unit->fresh = 1;
        unit->tag = from->tag;
        short coloring = from->coloring;
        if (coloring != unit->coloring && unit->model) {
            unit->coloring = coloring;
            material_fades_start(unit->model, coloring, MATERIAL_FADE_LINEAR,
                                 0);
        }
        if (unit->stage == STAGE_ID_NONE || unit->room == ROOM_NONE) {
            unit_room_find(unit);
        }
        unit->shown = from->shown;
        unit->sounds_and_effects_off = from->sounds_and_effects_off;
        unit_trail_cloths_and_effects_reset(index);
    }
    return index;
}

unsigned char unit_create_item(Unit *from, ItemInfo *info)
{
    ItemPlacement placement;
    item_placement_reset(&placement);
    vector_copy(&placement.position, &from->positions[0]);
    matrix_copy_inline(&placement.matrix, &from->matrices[0]);
    placement.item = from->kind;
    placement.unit = from->number;
    if (from->start_move != MOVE_NONE) {
        placement.move = from->start_move;
    }
    placement.side = info->side;
    placement.info_byte = info->info_byte;
    placement.stage = from->stage;
    placement.room = from->room;
    int index = item_placement_bring(&placement);
    if (index < UNITS) {
        Unit *unit = &units[index];
        unit->fresh = 1;
        unit->tag = from->tag;
        short coloring = from->coloring;
        if (coloring != unit->coloring && unit->model) {
            unit->coloring = coloring;
            material_fades_start(unit->model, coloring, MATERIAL_FADE_LINEAR,
                                 0);
        }
        if (unit->stage == STAGE_ID_NONE || unit->room == ROOM_NONE) {
            unit_room_find(unit);
        }
        unit->shown = from->shown;
        unit->sounds_and_effects_off = from->sounds_and_effects_off;
        unit_trail_cloths_and_effects_reset(index);
    }
    return index;
}

void unit_remove_character(unsigned char index, Unit *unit)
{
    int current = camera_system.current;
    if (camera_rig_is_used(current) &&
        camera_system.rigs[current].mode == CAMERA_MODE_SCRIPT &&
        &units[index] == camera_system.rigs[current].modes.script.unit) {
        camera_rig_resume(current);
    }
    channels_stop_unit(index);
    unit_trail_cloths_and_effects_reset(index);
    character_hand_reset(unit);
    unit_ties_release(unit);
    unit_carried_remove(index);
    unit->family = UNIT_NO_FAMILY;
    character_infos[unit->record].in_use = 0;
    if (unit->model) {
        model_release(unit->model);
        unit->model = 0;
    }
    if (unit->second_model) {
        model_release(unit->second_model);
        unit->second_model = 0;
    }
}

void unit_remove_object(unsigned char index, Unit *unit)
{
    channels_stop_unit(index);
    unit_trail_cloths_and_effects_reset(index);
    unit_carried_remove(index);
    object_release(unit);
}

void unit_remove_item(unsigned char index, Unit *unit)
{
    channels_stop_unit(index);
    unit_trail_cloths_and_effects_reset(index);
    unit_carried_remove(index);
    item_unit_finish(unit);
}

void unit_remove(unsigned char index, Unit *unit)
{
    switch (unit->family) {
    case UNIT_CHARACTER:
        unit_remove_character(index, unit);
        break;
    case UNIT_OBJECT:
        unit_remove_object(index, unit);
        break;
    case UNIT_ITEM:
        unit_remove_item(index, unit);
        break;
    }
}

char unit_update_character(Unit *unit, Unit *from, CharacterInfo *info)
{
    int index = unit - units;
    CharacterInfo *own = &character_infos[unit->record];
    char changed = 0;
    unsigned short move = from->start_move;
    if (move != MOVE_NONE && (move & UNIT_START_SLOT)) {
        from->start_move = unit_move_for_slot_inline(from, move);
    }
    if (index != 0) {
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (own->slot_items[i] != info->slot_items[i]) {
                character_item_clear(unit, i);
                changed = 1;
            }
        }
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            unsigned short item = info->slot_items[i];
            if (own->slot_items[i] != item && item != ITEM_NONE) {
                character_item_set(unit, i, item);
                // @hack spelling: read the slot again instead of using item
                character_slot_equip(unit, i, info->slot_items[i]);
                changed = 1;
            }
        }
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            info->slot_items[i] = own->slot_items[i];
            info->slot_numbers[i] = own->slot_numbers[i];
        }
    } else {
        player_items_pending_state = PENDING_ITEMS_DONE;
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            unsigned short kept = own->slot_items[i];
            player_items_pending[i] = ITEM_NONE;
            unsigned short item = info->slot_items[i];
            if (kept != item) {
                player_items_pending[i] = item;
                player_items_pending_state = PENDING_ITEMS_WAITING;
                info->slot_items[i] = kept;
                changed = 1;
            }
        }
    }
    if (memcmp(&unit->positions[0], &from->positions[0], sizeof(Vector))) {
        changed = 1;
    } else if (memcmp(&unit->matrices[0], &from->matrices[0], sizeof(Matrix)) ||
               from->start_move != MOVE_NONE || unit->shown != from->shown) {
        changed = 1;
    }
    short coloring = from->coloring;
    if (coloring != unit->coloring && unit->model &&
        !material_fade_frames_left(from->model)) {
        material_fades_start(from->model, coloring, MATERIAL_FADE_LINEAR,
                             COLORING_FADE_FRAMES);
    }
    if (index == 0 && from->stage != unit->stage) {
        color_list_read(map_sections[MAP_SECTION_COLOURS], from->stage);
    }
    // @hack redundant: compare both records before copying them
    if (memcmp(unit, from, sizeof(Unit))) {
        memcpy(unit, from, sizeof(Unit));
    }
    if (memcmp(own, info, sizeof(CharacterInfo))) {
        memcpy(own, info, sizeof(CharacterInfo));
    }
    if (changed && index >= 0 && index < UNITS) {
        unit_trail_cloths_and_effects_reset(index);
    }
    // @hack spelling: repeat the player test for each flag instead of checking
    // the original record once
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    }
    if (character_info_is_player(own)) {
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    }
    return changed;
}

bool unit_update_object(Unit *from, ObjectInfo *info)
{
    bool restarted = false;
    if (from->start_move != MOVE_NONE) {
        ObjectPlacement placement;
        object_placement_reset(&placement);
        placement.kind = from->kind;
        placement.number = from->number;
        placement.move = from->start_move;
        vector_copy(&placement.position, &from->positions[0]);
        matrix_copy_inline(&placement.matrix, &from->matrices[0]);
        placement.info_byte = info->info_byte;
        int index = object_move_restart(&placement);
        if (index >= 0 && index < UNITS) {
            Unit *unit = &units[index];
            short coloring = from->coloring;
            if (unit->coloring != coloring && from->model &&
                !material_fade_frames_left(from->model)) {
                unit->coloring = coloring;
                material_fades_start(unit->model, coloring,
                                     MATERIAL_FADE_LINEAR,
                                     COLORING_FADE_FRAMES);
            }
            unit->shown = from->shown;
            unit->sounds_and_effects_off = from->sounds_and_effects_off;
            // @hack spelling: expand unit_trail_cloths_and_effects_reset here
            unsigned char index_byte = index;
            mark_trail_clear(index_byte);
            units_cloths_reset(index_byte);
            unit_kind_effects_restart(index_byte);
            restarted = true;
        }
    }
    return restarted;
}

bool unit_update_item(Unit *from, ItemInfo *info)
{
    bool brought = false;
    if (from->start_move != MOVE_NONE) {
        ItemPlacement placement;
        item_placement_reset(&placement);
        vector_copy(&placement.position, &from->positions[0]);
        matrix_copy_inline(&placement.matrix, &from->matrices[0]);
        placement.item = from->kind;
        placement.unit = from->number;
        // @hack redundant: the outer test already excludes MOVE_NONE
        if (from->start_move != MOVE_NONE) {
            placement.move = from->start_move;
        }
        placement.side = info->side;
        placement.info_byte = info->info_byte;
        int index = item_placement_bring(&placement);
        // @hack redundant: index comes from an unsigned byte
        if (index >= 0 && index < UNITS) {
            Unit *unit = &units[index];
            short coloring = from->coloring;
            if (unit->coloring != coloring && from->model &&
                !material_fade_frames_left(from->model)) {
                unit->coloring = coloring;
                material_fades_start(unit->model, coloring,
                                     MATERIAL_FADE_LINEAR,
                                     COLORING_FADE_FRAMES);
            }
            unit->shown = from->shown;
            unit->sounds_and_effects_off = from->sounds_and_effects_off;
            // @hack spelling: expand unit_trail_cloths_and_effects_reset here
            unsigned char index_byte = index;
            mark_trail_clear(index_byte);
            units_cloths_reset(index_byte);
            unit_kind_effects_restart(index_byte);
            brought = true;
        }
    }
    return brought;
}
