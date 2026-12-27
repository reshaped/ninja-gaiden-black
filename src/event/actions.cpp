
#include <string.h>
#include "file/pointer_word.h"
#include "ai/group.h"
#include "camera/rig.h"
#include "camera/water.h"
#include "character/info.h"
#include "character/vitals.h"
#include "event/action_camera.h"
#include "event/action_codes.h"
#include "event/actions.h"
#include "event/event.h"
#include "event/template.h"
#include "file/block.h"
#include "file/load.h"
#include "file/rows.h"
#include "game/boot.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/drop.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/left.h"
#include "lighting/fog.h"
#include "lighting/light_fade.h"
#include "lighting/lighting.h"
#include "map/camera_area.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/load.h"
#include "map/map.h"
#include "map/music.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/request.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/vector.h"
#include "menu/map_view.h"
#include "object/info.h"
#include "render/graphics.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/tint.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/message_window.h"
#include "ui/text_box.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

// compare action_steps to time. unless fixed, each completed run shifts the
// deadline by scale. a negative deadline wraps to an unsigned step count
bool action_mode_set(Event *event, unsigned char fixed, unsigned char *mode,
                     int scale, int time, int state);
// hold actions visit unit indices in reverse order. count includes the
// current run. each run copies its held unit and info into the template

// hold the units selected by the event conditions
bool action_hold_selected(unsigned char mode, unsigned char *list, char *count,
                          Event *event, Unit **held, unsigned char *held_index);
// copy the selected unit into a free slot. character copies start at full
// health
bool action_hold_copy_of_last(unsigned char mode, char *count, Event *event,
                              unsigned char *list, Unit **held,
                              unsigned char *held_index);
// hold this unit by key or reserve a free slot for it. without a matching or
// free unit, retry next step
bool action_hold_by_keys(unsigned char family, unsigned char mode,
                         unsigned short kind, unsigned char number,
                         unsigned char *list, Unit **held,
                         unsigned char *held_index, char *count);
// select active units by family and kind, by family alone or by tag
bool action_hold_by_family_kind(unsigned char mode, unsigned char family,
                                unsigned short kind, unsigned char *list,
                                char *count, Unit **held,
                                unsigned char *held_index);
bool action_hold_by_family(unsigned char mode, unsigned char family,
                           unsigned char *list, char *count, Unit **held,
                           unsigned char *held_index);
bool action_hold_by_tag(unsigned char mode, unsigned char tag,
                        unsigned char *list, char *count, Unit **held,
                        unsigned char *held_index);

// @hack link: __forceinline expands unit_info_in_use in all three callers
__forceinline bool unit_info_in_use(Unit *unit)
{
    bool used = false;
    switch (unit->family) {
    case UNIT_CHARACTER:
        if (character_infos[unit->record].in_use) {
            used = true;
        }
        break;
    case UNIT_OBJECT:
        if (object_infos[unit->record].used) {
            used = true;
        }
        break;
    case UNIT_ITEM:
        if (item_infos[unit->record].in_use) {
            used = true;
        }
        break;
    }
    return used;
}

// @hack link: __forceinline expands last_listed_hold in all four callers
__forceinline void last_listed_hold(unsigned char *list, char *count,
                                    Unit **held, unsigned char *held_index)
{
    *held_index = 0;
    *held = 0;
    if (*count > 0) {
        char last = *count - 1;
        unsigned char index = list[last];
        unsigned char record = units[index].record;
        Unit *unit = &units[index];
        unsigned char family = units[index].family;
        template_unit = *unit;
        if (family == UNIT_CHARACTER) {
            template_info = character_infos[record];
        } else if (family == UNIT_OBJECT) {
            template_object_info = object_infos[record];
        } else if (family == UNIT_ITEM) {
            template_item_info = item_infos[record];
        }
        *held_index = index;
        *held = unit;
    }
}

// @hack link: __forceinline expands selected_units_list in both callers
__forceinline void selected_units_list(Event *event, unsigned char *list,
                                       char *count)
{
    if (*count <= 0) {
        for (int i = 0; i < EVENT_UNITS; i++) {
            if (event->selected[i] == 1 && *count < UNITS) {
                list[*count] = i;
                (*count)++;
            }
        }
    }
}

static inline const char *event_text(int offset)
{
    return (const char *)map_file_base() + offset;
}

static bool action_template_start_move_set(unsigned char mode,
                                           unsigned short move)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family != UNIT_NO_FAMILY) {
        if (template_unit.family == UNIT_CHARACTER) {
            move |= UNIT_START_SLOT;
        }
        template_unit.start_move = move;
    }
    return true;
}

Unit template_unit;

CharacterInfo template_info;

unsigned char music_area;

unsigned char music_region;

unsigned char reach_override[ROOMS];

Volume volumes[VOLUMES];

int event_text_font = FONT_OTHER_SMALL;

unsigned char data_ids_sum_on;

ItemInfo template_item_info;

unsigned char puzzle_request;

ObjectInfo template_object_info;

int map_request_value;

unsigned char map_request;

unsigned char stream_tests_on;

unsigned char play_request;

unsigned char player_files_pending;

unsigned char camera_areas_paused;

unsigned char mark_box_list;

// EVENT_ACTION_MAP_CLEARED ignores any other value
#define REQUEST_MAP_CLEAR 1
// any other value lowers menus_out, but not below 0
#define MENU_HOLD_ADD 1

#define FADE_TINT_BLACK 0
#define FADE_TINT_WHITE 1
#define FADE_ALPHA_FULL 0xff
#define OVERLAY_FADE_DECREMENT 4 // alpha per step
#define NOTED_MOVIE 14 // sets movie_14_played

// run inline actions on their due step and every retry until the group finishes
#define WHEN_DUE(statement)                                                    \
    {                                                                          \
        bool ok;                                                               \
        if (mode == ACTION_DONE) {                                             \
            ok = true;                                                         \
        } else if (mode == ACTION_WAIT) {                                      \
            ok = false;                                                        \
        } else {                                                               \
            statement;                                                         \
            ok = true;                                                         \
        }                                                                      \
        done &= ok;                                                            \
    }

// @hack type: hanging, forget and EVENT_ACTION_HELD_STATE_ENABLED_SET's value
// are read through bool *. for a byte of 0 or 1, (unsigned char)*words++ != 0
// gives the same value
bool event_actions_run(Event *event, int event_index, unsigned int *state,
                       unsigned int **next)
{
    unsigned char list[UNITS];
    // these values persist across units in the same action group
    unsigned char held_index = 0;
    Unit *held = 0;
    unsigned char mode = ACTION_WAIT;
    unsigned char create = 0;
    unsigned char remove = 0;
    unsigned char taken_always = 0;

    bool done;
    unsigned int *words;
    row_choices_clear_unpinned();
    event_text_font =
        language == LANGUAGE_JAPANESE ? FONT_FULL_WIDTH : FONT_OTHER_SMALL;
    char count = 0;
    while (true) {
        words = state + 1;
        template_empty();
        done = true;
        while (*words != EVENT_ACTIONS && *words != EVENT_END) {
            switch (*words++) {
            case EVENT_ACTION_TIME: {
                unsigned int time = *words++;
                done &= action_mode_set(event, 1, &mode, 0, time, *state);
                break;
            }
            case EVENT_ACTION_TIME_BY_RUNS: {
                unsigned char fixed = (unsigned char)*words++;
                int scale = *words++;
                int time = *words++;
                done &=
                    action_mode_set(event, fixed, &mode, scale, time, *state);
                break;
            }
            case EVENT_ACTION_HOLD_SELECTED: {
                done &= action_hold_selected(mode, list, &count, event, &held,
                                             &held_index);
                break;
            }
            case EVENT_ACTION_HOLD_COPY_OF_LAST: {
                done &= action_hold_copy_of_last(mode, &count, event, list,
                                                 &held, &held_index);
                break;
            }
            case EVENT_ACTION_HOLD_BY_KEYS: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                done &= action_hold_by_keys(family, mode, kind, number, list,
                                            &held, &held_index, &count);
                break;
            }
            case EVENT_ACTION_HOLD_BY_FAMILY_KIND: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                done &= action_hold_by_family_kind(mode, family, kind, list,
                                                   &count, &held, &held_index);
                break;
            }
            case EVENT_ACTION_HOLD_BY_FAMILY: {
                unsigned char family = (unsigned char)*words++;
                done &= action_hold_by_family(mode, family, list, &count, &held,
                                              &held_index);
                break;
            }
            case EVENT_ACTION_HOLD_BY_TAG: {
                unsigned char tag = (unsigned char)*words++;
                done &= action_hold_by_tag(mode, tag, list, &count, &held,
                                           &held_index);
                break;
            }
            case EVENT_ACTION_KEEP_IF_MOVE: {
                // @hack type: unsigned short here, though unsigned char is
                // wide enough
                unsigned short which = (unsigned char)*words++;
                unsigned short value = (unsigned char)*words++;
                done &=
                    action_keep_if_move(mode, &held, which, value, &held_index);
                break;
            }
            case EVENT_ACTION_KEEP_IF_SIDE: {
                unsigned char side = (unsigned char)*words++;
                done &= action_keep_if_side(side, mode, &held, &held_index);
                break;
            }
            case EVENT_ACTION_KEEP_IF_HANGING: {
                bool hanging = *(bool *)words++;
                done &=
                    action_keep_if_hanging(mode, &held, hanging, &held_index);
                break;
            }
            case EVENT_ACTION_KEEP_IF_HANGING_FROM: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                done &= action_keep_if_hanging_from(mode, &held, family, kind,
                                                    number, &held_index);
                break;
            }
            case EVENT_ACTION_TEMPLATE_TAG_SET: {
                unsigned char tag = (unsigned char)*words++;
                WHEN_DUE({
                    if (template_unit.family != UNIT_NO_FAMILY) {
                        template_unit.tag = tag;
                    }
                });
                break;
            }
            case EVENT_ACTION_TEMPLATE_COLORING_SET: {
                unsigned short value = (unsigned short)*words++;
                WHEN_DUE({
                    if (template_unit.family != UNIT_NO_FAMILY) {
                        template_unit.coloring = value;
                    }
                });
                break;
            }
            case EVENT_ACTION_TEMPLATE_SIDE_SET: {
                unsigned char side = (unsigned char)*words++;
                done &= action_template_side_set(mode, side);
                break;
            }
            case EVENT_ACTION_TEMPLATE_PLACE_AT: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                done &= action_template_place_at(mode, x, y, z);
                break;
            }
            case EVENT_ACTION_TEMPLATE_PLACE_AT_LISTED: {
                int offset = *words++;
                int index = *words++;
                done &= action_template_place_at_listed(mode, offset, index);
                break;
            }
            case EVENT_ACTION_TEMPLATE_PLACE_BY_UNIT: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                done &= action_template_place_by_unit(family, mode, kind,
                                                      number, x, y, z);
                break;
            }
            case EVENT_ACTION_TEMPLATE_PLACE_ON_UNIT: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                done &= action_template_place_on_unit(mode, family, kind,
                                                      number, x, y, z);
                break;
            }
            case EVENT_ACTION_POINTS_FREE_ALL: {
                int *points = WORD_AS_POINTER(int *, *words++);
                int point_count = *words++;
                done &= action_points_free_all(mode, points, point_count);
                break;
            }
            case EVENT_ACTION_TEMPLATE_PLACE_PICK: {
                unsigned char how = (unsigned char)*words++;
                int *points = WORD_AS_POINTER(int *, *words++);
                int point_count = *words++;
                done &=
                    action_template_place_pick(how, points, point_count, mode);
                break;
            }
            case EVENT_ACTION_POSES_FREE_ALL: {
                int *poses = WORD_AS_POINTER(int *, *words++);
                int pose_count = *words++;
                done &= action_poses_free_all(mode, poses, pose_count);
                break;
            }
            case EVENT_ACTION_TEMPLATE_POSE_PICK: {
                unsigned char how = (unsigned char)*words++;
                int *poses = WORD_AS_POINTER(int *, *words++);
                int pose_count = *words++;
                done &= action_template_pose_pick(mode, how, poses, pose_count);
                break;
            }
            case EVENT_ACTION_TEMPLATE_TURN: {
                int x = *words++;
                int y = *words++;
                int z = *words++;
                done &= action_template_turn(mode, x, y, z);
                break;
            }
            case EVENT_ACTION_TEMPLATE_TURN_LISTED: {
                int offset = *words++;
                int index = *words++;
                done &= action_template_turn_listed(mode, offset, index);
                break;
            }
            case EVENT_ACTION_TEMPLATE_FACE_UNIT: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                done &= action_template_face_unit(family, mode, kind, number);
                break;
            }
            case EVENT_ACTION_TEMPLATE_TURN_BY_UNIT: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                int x = *words++;
                int y = *words++;
                int z = *words++;
                done &= action_template_turn_by_unit(mode, family, kind, number,
                                                     x, y, z);
                break;
            }
            case EVENT_ACTION_TEMPLATE_FACE_POINT: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                done &= action_template_face_point(mode, x, y, z);
                break;
            }
            case EVENT_ACTION_TEMPLATE_START_MOVE_SET: {
                unsigned short move = (unsigned short)*words++;
                done &= action_template_start_move_set(mode, move);
                break;
            }
            case EVENT_ACTION_TEMPLATE_INFO_BYTE_SET: {
                unsigned char value = (unsigned char)*words++;
                done &= action_template_info_byte_set(mode, value);
                break;
            }
            case EVENT_ACTION_LEFT_ITEM_KEEP: {
                unsigned short item = (unsigned short)*words++;
                WHEN_DUE({
                    if (template_unit.family != UNIT_NO_FAMILY) {
                        left_item_keep(&template_unit, item);
                    }
                });
                break;
            }
            case EVENT_ACTION_TEMPLATE_SLOT_ITEM_SET: {
                unsigned char slot = (unsigned char)*words++;
                unsigned short item = (unsigned short)*words++;
                item = unit_kind_remap(UNIT_ITEM, item);
                done &= action_template_slot_item_set(slot, mode, item);
                break;
            }
            case EVENT_ACTION_TEMPLATE_INFO_DECISION_BYTE_SET: {
                unsigned char value = (unsigned char)*words++;
                // @hack redundant: ok = false in the ACTION_WAIT branch
                // repeats the initial value. else if (mode != ACTION_WAIT)
                // removes that branch
                bool ok = false;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    unsigned char family = template_unit.family;
                    if (family == UNIT_NO_FAMILY) {
                        ok = true;
                    } else if (family == UNIT_CHARACTER) {
                        template_info.decision_byte = value;
                        ok = true;
                    }
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_HELD_STATE_ENABLED_SET: {
                bool value = *(bool *)words++;
                done &= action_held_state_enabled_set(mode, held, value);
                break;
            }
            case EVENT_ACTION_TEMPLATE_GROUP_SET: {
                unsigned short group = (unsigned short)*words++;
                done &= action_template_group_set(mode, group);
                break;
            }
            case EVENT_ACTION_TEMPLATE_GROUP_CLEAR: {
                // @hack redundant: the ACTION_WAIT arm assigns false to ok,
                // which starts false. an else if (mode != ACTION_WAIT) test
                // drops the arm
                bool ok = false;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    unsigned char family = template_unit.family;
                    if (family == UNIT_NO_FAMILY) {
                        ok = true;
                    } else if (family == UNIT_CHARACTER) {
                        template_info.group = GROUP_NO_ID;
                        ok = true;
                    }
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_TEMPLATE_HEALTH_TAKE: {
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_health_take(mode, amount, 0);
                break;
            }
            case EVENT_ACTION_TEMPLATE_HEALTH_WORD_TAKE: {
                unsigned char word = (unsigned char)*words++;
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_health_word_take(mode, word, amount, 0);
                break;
            }
            case EVENT_ACTION_TEMPLATE_HEALTH_TAKE_ALWAYS: {
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_health_take(mode, amount, 1);
                taken_always = 1;
                break;
            }
            case EVENT_ACTION_TEMPLATE_HEALTH_WORD_TAKE_ALWAYS: {
                unsigned char word = (unsigned char)*words++;
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_health_word_take(mode, word, amount, 1);
                taken_always = 1;
                break;
            }
            case EVENT_ACTION_TEMPLATE_HEALTH_ADD: {
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_health_add(mode, held, amount);
                break;
            }
            case EVENT_ACTION_TEMPLATE_POINTS_ADD: {
                unsigned short amount = (unsigned short)*words++;
                done &= action_template_points_add(mode, held, amount);
                break;
            }
            case EVENT_ACTION_TEMPLATE_INVULNERABLE_STEPS_RAISE: {
                unsigned int steps = *words++;
                done &= action_template_invulnerable_steps_raise(mode, steps);
                break;
            }
            case EVENT_ACTION_KIND_ROW_CHOICE_SET: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char choice = (unsigned char)*words++;
                done &= action_kind_row_choice_set(family, kind, choice, mode);
                break;
            }
            case EVENT_ACTION_INVENTORY_ADD: {
                unsigned short item = (unsigned short)*words++;
                signed char amount = (signed char)*words++;
                WHEN_DUE(
                    inventory_add(unit_kind_remap(UNIT_ITEM, item), amount));
                break;
            }
            case EVENT_ACTION_TEMPLATE_SHOWN_SET: {
                unsigned char shown = (unsigned char)*words++;
                WHEN_DUE({
                    if (template_unit.family != UNIT_NO_FAMILY) {
                        template_unit.shown = shown;
                        template_unit.sounds_and_effects_off = shown ^ 1;
                    }
                });
                break;
            }
            case EVENT_ACTION_SAVED_UNIT_NOT_PLACED_SET: {
                bool forget = *(bool *)words++;
                done &= action_saved_unit_not_placed_set(mode, forget);
                break;
            }
            case EVENT_ACTION_SAVED_UNIT_MOVE_SET: {
                bool forget = *(bool *)words++;
                unsigned short move = (unsigned short)*words++;
                done &= action_saved_unit_move_set(mode, forget, move);
                break;
            }
            case EVENT_ACTION_SAVED_UNIT_PLACE_SET: {
                bool forget = *(bool *)words++;
                unsigned short move = (unsigned short)*words++;
                done &= action_saved_unit_place_set(mode, forget, move);
                break;
            }
            case EVENT_ACTION_TEMPLATE_CREATE: {
                WHEN_DUE(create = 1);
                break;
            }
            case EVENT_ACTION_HELD_REMOVE: {
                WHEN_DUE(remove = 1);
                break;
            }
            case EVENT_ACTION_TEMPLATE_ROOM_SET: {
                unsigned char room = (unsigned char)*words++;
                done &= action_template_room_set(mode, room);
                break;
            }
            case EVENT_ACTION_UNIT_ITEMS_EQUIP: {
                done &= action_unit_items_equip(mode, held_index);
                break;
            }
            case EVENT_ACTION_HELD_HANG: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                unsigned char part = (unsigned char)*words++;
                bool ok;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    ok = unit_hang_in_place(family, kind, number, part,
                                            held_index) < UNITS;
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_FOE_UNITS_REMOVE: {
                done &= action_foe_units_remove(mode);
                break;
            }
            case EVENT_ACTION_CHARGE_CLEAR: {
                WHEN_DUE({
                    saved_game.charge = 0;
                    saved_game.charge_steps = 0;
                });
                break;
            }
            case EVENT_ACTION_PLAYER_HEALTH_MAX_RAISE: {
                unsigned short amount = (unsigned short)*words++;
                WHEN_DUE(player_health_max_raise(amount));
                break;
            }
            case EVENT_ACTION_PLAYER_POINTS_MAX_RAISE: {
                unsigned short amount = (unsigned short)*words++;
                done &= action_player_points_max_raise(mode, amount);
                break;
            }
            case EVENT_ACTION_HELD_DROP: {
                done &= action_held_drop(mode, held);
                break;
            }
            case EVENT_ACTION_DROPS_AT: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned short money = (unsigned short)*words++;
                unsigned short health = (unsigned short)*words++;
                unsigned short points = (unsigned short)*words++;
                done &= action_drops_at(x, y, z, money, mode, health, points);
                break;
            }
            case EVENT_ACTION_PLAYER_DROPS_AT: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                float health_scale = *(float *)words++;
                float points_scale = *(float *)words++;
                done &= action_player_drops_at(mode, x, y, z, health_scale,
                                               points_scale);
                break;
            }
            case EVENT_ACTION_HELD_DROPS: {
                unsigned short money = (unsigned short)*words++;
                unsigned short health = (unsigned short)*words++;
                unsigned short points = (unsigned short)*words++;
                done &= action_held_drops(mode, money, health, points, held);
                break;
            }
            case EVENT_ACTION_HELD_DROPS_SCALED: {
                float health_scale = *(float *)words++;
                float points_scale = *(float *)words++;
                done &= action_held_drops_scaled(mode, health_scale,
                                                 points_scale, held);
                break;
            }
            case EVENT_ACTION_DROPS_HOME: {
                WHEN_DUE(drops_home());
                break;
            }
            case EVENT_ACTION_PLAYER_PICKUPS_GIVE: {
                unsigned short money = (unsigned short)*words++;
                unsigned short health = (unsigned short)*words++;
                unsigned short points = (unsigned short)*words++;
                WHEN_DUE({
                    player_pickup_add(money, DROP_MONEY);
                    player_pickup_add(health, DROP_HEALTH);
                    player_pickup_add(points, DROP_POINTS);
                });
                break;
            }
            case EVENT_ACTION_PLAYER_PICKUPS_ADD: {
                float health_scale = *(float *)words++;
                float points_scale = *(float *)words++;
                done &=
                    action_player_pickups_add(mode, health_scale, points_scale);
                break;
            }
            case EVENT_ACTION_HELD_REWARDS_GIVE: {
                done &= action_held_rewards_give(mode, held);
                break;
            }
            case EVENT_ACTION_DROPS_CLEAR: {
                WHEN_DUE(drops_clear());
                break;
            }
            case EVENT_ACTION_LEVEL_START_REQUEST_LEVEL_NONE: {
                int pairs = *words++;
                int length = *words++;
                int offset = *words++;
                int operand = *words++;
                done &= action_level_start_request(mode, LEVEL_NONE, pairs,
                                                   length, offset, operand);
                break;
            }
            case EVENT_ACTION_LEVEL_START_REQUEST: {
                unsigned short level = (unsigned short)*words++;
                int pairs = *words++;
                int length = *words++;
                int offset = *words++;
                int operand = *words++;
                done &= action_level_start_request(mode, level, pairs, length,
                                                   offset, operand);
                break;
            }
            case EVENT_ACTION_LEVEL_END_REQUEST: {
                WHEN_DUE({
                    if (level_request != LEVEL_REQUEST_END_COUNTED &&
                        saved_game.level_state <= LEVEL_STATE_RUNNING) {
                        level_request = LEVEL_REQUEST_END;
                    }
                });
                break;
            }
            case EVENT_ACTION_LEVEL_COUNT_RAISE: {
                WHEN_DUE(level_count_raise());
                break;
            }
            case EVENT_ACTION_OBJECT_MOVE_TO: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                int steps = *words++;
                done &= action_object_move_to(mode, held_index, x, y, z, steps);
                break;
            }
            case EVENT_ACTION_ITEM_SEND_TOWARD: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned int steps = *words++;
                done &=
                    action_item_send_toward(mode, held_index, x, y, z, steps);
                break;
            }
            case EVENT_ACTION_PLAYER_POSE_KEEP: {
                done &= action_player_pose_keep(mode);
                break;
            }
            case EVENT_ACTION_PLAYER_POSE_RESTORE: {
                done &= action_player_pose_restore(mode);
                break;
            }
            case EVENT_ACTION_PLACEMENT_WORDS_REPLACE: {
                int from = *words++;
                int to = *words++;
                done &= action_placement_words_replace(mode, from, to);
                break;
            }
            case EVENT_ACTION_STAGE_PIECES_KIND_SET: {
                unsigned short stage = (unsigned short)*words++;
                unsigned char mesh = (unsigned char)*words++;
                int kind = *words++;
                int offset = *words++;
                done &= action_stage_pieces_kind_set(stage, mode, mesh, kind,
                                                     offset);
                break;
            }
            case EVENT_ACTION_STAGE_PIECE_SHOWN_SET: {
                unsigned short stage = (unsigned short)*words++;
                unsigned char index = (unsigned char)*words++;
                unsigned char shown = (unsigned char)*words++;
                done &= action_stage_piece_shown_set(mode, stage, index, shown);
                break;
            }
            case EVENT_ACTION_STAGE_SIGNAL_RAISE: {
                unsigned short id = (unsigned short)*words++;
                unsigned short key = (unsigned short)*words++;
                WHEN_DUE(stage_signal_raise(id, key));
                break;
            }
            case EVENT_ACTION_STAGE_SIGNAL_CLEAR: {
                unsigned short id = (unsigned short)*words++;
                unsigned short key = (unsigned short)*words++;
                WHEN_DUE(stage_signal_clear(id, key));
                break;
            }
            case EVENT_ACTION_LIGHTING_MOVE_START: {
                unsigned char number = (unsigned char)*words++;
                int steps = *words++;
                WHEN_DUE(lighting_move_start(number, steps));
                break;
            }
            case EVENT_ACTION_LIGHT_FADES_START: {
                unsigned char group = (unsigned char)*words++;
                unsigned char other = (unsigned char)*words++;
                int steps = *words++;
                const int *path = (const int *)words;
                while (*words++ != LIGHT_PATH_END)
                    ;
                WHEN_DUE(light_fades_start(group, path, other, steps));
                break;
            }
            case EVENT_ACTION_FOG_CHANGE_ASK: {
                int number = *words++;
                int steps = *words++;
                WHEN_DUE(fog_change_ask(number, steps));
                break;
            }
            case EVENT_ACTION_SCREEN_SHADE_START: {
                int preset = *words++;
                unsigned int steps = *words++;
                done &= action_screen_shade_start(mode, preset, steps);
                break;
            }
            case EVENT_ACTION_DIRECTION_SET: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char kind = (unsigned char)*words++;
                int value = *words++;
                done &= action_direction_set(mode, x, y, z, kind, value);
                break;
            }
            case EVENT_ACTION_SHADOW_DIRECTION_AIM: {
                int angle_x = *words++;
                int angle_y = *words++;
                unsigned int steps = *words++;
                done &=
                    action_shadow_direction_aim(mode, angle_x, angle_y, steps);
                break;
            }
            case EVENT_ACTION_SHADOW_FADE: {
                int away = *words++;
                int gone = *words++;
                int back = *words++;
                done &= action_shadow_fade(mode, away, gone, back);
                break;
            }
            case EVENT_ACTION_SHADOW_FADE_END: {
                WHEN_DUE({
                    shadow_fade_on = 0;
                    shadow_fade_level = 0.0F;
                });
                break;
            }
            case EVENT_ACTION_CAMERA_WATER_LIGHTING_SET: {
                int steps = *words++;
                int above = *words++;
                int under = *words++;
                WHEN_DUE(camera_water_lighting_set(steps, above, under));
                break;
            }
            case EVENT_ACTION_CAMERA_WATER_FOGS_SET: {
                int length = *words++;
                int above_0 = *words++;
                int above_1 = *words++;
                int above_2 = *words++;
                int under_0 = *words++;
                int under_1 = *words++;
                int under_2 = *words++;
                WHEN_DUE(camera_water_fogs_set(length, above_0, above_1,
                                               above_2, under_0, under_1,
                                               under_2));
                break;
            }
            case EVENT_ACTION_LINE_DRAW: {
                float from_x = *(float *)words++;
                float from_y = *(float *)words++;
                float from_z = *(float *)words++;
                float to_x = *(float *)words++;
                float to_y = *(float *)words++;
                float to_z = *(float *)words++;
                int red = *words++;
                int green = *words++;
                int blue = *words++;
                int alpha = *words++;
                done &= action_line_draw(from_x, from_y, from_z, to_x, to_y,
                                         to_z, red, green, blue, alpha, mode);
                break;
            }
            case EVENT_ACTION_SCREEN_DISSOLVE_START: {
                int steps = *words++;
                WHEN_DUE(screen_dissolve_start(steps, 0.0F));
                break;
            }
            case EVENT_ACTION_SCREEN_OVERLAY_CENTRED: {
                int frames = *words++;
                float zoom = *(float *)words++;
                done &= action_screen_overlay_centred(mode, frames, zoom);
                break;
            }
            case EVENT_ACTION_SCREEN_OVERLAY_AT: {
                int frames = *words++;
                float zoom = *(float *)words++;
                int x = *words++;
                int y = *words++;
                done &= action_screen_overlay_at(mode, frames, zoom, x, y);
                break;
            }
            case EVENT_ACTION_SCREEN_OVERLAY_SHIFTED: {
                int frames = *words++;
                int unused = *words++;
                float radians = *(float *)words++;
                float distance = *(float *)words++;
                done &= action_screen_overlay_shifted(mode, frames, unused,
                                                      radians, distance);
                break;
            }
            case EVENT_ACTION_SCREEN_OVERLAY_FADE_OUT: {
                WHEN_DUE({
                    screen_overlay.phase = SCREEN_OVERLAY_FADING;
                    screen_overlay.hold = 0;
                    screen_overlay.decrement = OVERLAY_FADE_DECREMENT;
                });
                break;
            }
            case EVENT_ACTION_SCREEN_OVERLAY_RESET: {
                WHEN_DUE(screen_overlay_reset());
                break;
            }
            case EVENT_ACTION_FADE_FROM_BLACK: {
                int steps = *words++;
                int eased = *words++;
                WHEN_DUE({
                    screen_tint_start(FADE_TINT_BLACK, SCREEN_TINT_BLACK, steps,
                                      FADE_ALPHA_FULL, 0, eased);
                    screen_tint_fade_to(FADE_TINT_BLACK, steps, 0);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                });
                break;
            }
            case EVENT_ACTION_FADE_TO_BLACK: {
                int steps = *words++;
                int eased = *words++;
                WHEN_DUE({
                    screen_tint_start(FADE_TINT_BLACK, SCREEN_TINT_BLACK,
                                      SCREEN_TINT_HELD, 0, 0, eased);
                    screen_tint_fade_to(FADE_TINT_BLACK, steps,
                                        FADE_ALPHA_FULL);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                });
                break;
            }
            case EVENT_ACTION_FADE_FROM_WHITE: {
                int steps = *words++;
                int eased = *words++;
                WHEN_DUE({
                    screen_tint_start(FADE_TINT_WHITE, SCREEN_TINT_WHITE, steps,
                                      FADE_ALPHA_FULL, 0, eased);
                    screen_tint_fade_to(FADE_TINT_WHITE, steps, 0);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                });
                break;
            }
            case EVENT_ACTION_FADE_TO_WHITE: {
                int steps = *words++;
                int eased = *words++;
                WHEN_DUE({
                    screen_tint_start(FADE_TINT_WHITE, SCREEN_TINT_WHITE,
                                      SCREEN_TINT_HELD, 0, 0, eased);
                    screen_tint_fade_to(FADE_TINT_WHITE, steps,
                                        FADE_ALPHA_FULL);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                });
                break;
            }
            case EVENT_ACTION_SCREEN_TINTS_STOP: {
                WHEN_DUE({
                    screen_tint_stop(0);
                    screen_tint_stop(1);
                    screen_tint_stop(2);
                });
                break;
            }
            case EVENT_ACTION_SCREEN_SPIN_END: {
                WHEN_DUE(screen_spin_request = SCREEN_SPIN_REQUEST_END);
                break;
            }
            case EVENT_ACTION_SCREEN_SPIN_REQUEST: {
                unsigned char restart = (unsigned char)*words++;
                WHEN_DUE(screen_spin_request =
                             restart ? SCREEN_SPIN_REQUEST_RESTART
                                     : SCREEN_SPIN_REQUEST_END_RUNNING);
                break;
            }
            case EVENT_ACTION_ROOM_LINK: {
                unsigned char add = (unsigned char)*words++;
                unsigned char other = (unsigned char)*words++;
                done &= action_room_link(mode, add, other);
                break;
            }
            case EVENT_ACTION_REACH_OVERRIDE_ROOM: {
                unsigned char add = (unsigned char)*words++;
                unsigned char room = (unsigned char)*words++;
                WHEN_DUE({
                    if (add) {
                        room_reach_override_add(room);
                    } else {
                        room_reach_override_remove(room);
                    }
                });
                break;
            }
            case EVENT_ACTION_REACH_OVERRIDE_CLEAR: {
                WHEN_DUE(
                    memset(reach_override, ROOM_NONE, sizeof reach_override));
                break;
            }
            case EVENT_ACTION_VOLUME_KIND_SET: {
                unsigned char index = (unsigned char)*words++;
                unsigned char kind = (unsigned char)*words++;
                WHEN_DUE({
                    // @bug memory: index >= VOLUMES reads and writes past
                    // volumes
                    Volume *volume = &volumes[index];
                    if (volume->kind != VOLUME_FREE) {
                        volume->kind = kind;
                    }
                });
                break;
            }
            case EVENT_ACTION_STREAM_TESTS_SET: {
                unsigned char on = (unsigned char)*words++;
                WHEN_DUE(stream_tests_on = on);
                break;
            }
            case EVENT_ACTION_LINKED_FILES_LOAD: {
                unsigned short stage = (unsigned short)*words++;
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                done &= action_linked_files_load(stage, mode, family, kind);
                break;
            }
            case EVENT_ACTION_LINKED_FILES_RELEASE: {
                unsigned short stage = (unsigned short)*words++;
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                done &= action_linked_files_release(mode, stage, family, kind);
                break;
            }
            case EVENT_ACTION_OTHER_MAP_LOAD: {
                unsigned short map = (unsigned short)*words++;
                done &= action_other_map_load(mode, map);
                break;
            }
            case EVENT_ACTION_STAGE_FILES_LOAD: {
                unsigned short stage = (unsigned short)*words++;
                done &= action_stage_files_load(mode, stage);
                break;
            }
            case EVENT_ACTION_STAGE_FILES_LOAD_OTHER: {
                unsigned short map = (unsigned short)*words++;
                unsigned short stage = (unsigned short)*words++;
                done &= action_stage_files_load_other(map, stage, mode);
                break;
            }
            case EVENT_ACTION_STAGE_END: {
                unsigned short stage = (unsigned short)*words++;
                WHEN_DUE({
                    file_blocks_unkeep_owner(stage);
                    load_queue_unload_owner(stage);
                    stage_end_and_move_units(stage);
                });
                break;
            }
            case EVENT_ACTION_SCRIPT_STAGES_ADD: {
                unsigned short stage = (unsigned short)*words++;
                bool added = false;
                bool ok;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    if (script_stages_add(stage) != SCRIPT_STAGE_FULL) {
                        added = true;
                    }
                    ok = added;
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_SCRIPT_STAGES_REMOVE: {
                unsigned short stage = (unsigned short)*words++;
                WHEN_DUE(script_stages_remove(stage));
                break;
            }

                // @hack redundant: EVENT_ACTION_CAPTION_OPEN's offset is
                // declared here, with a store of 0 that no path reaches. that
                // case can declare its own int
                int caption_offset;
                caption_offset = 0;

            case EVENT_ACTION_SCRIPT_STAGES_CLEAR: {
                WHEN_DUE(script_stages_clear());
                break;
            }
            case EVENT_ACTION_SCENE_FILES_LOAD: {
                unsigned short scene = (unsigned short)*words++;
                done &= action_scene_files_load(mode, scene);
                break;
            }
            case EVENT_ACTION_SCENE_FILES_RELEASE: {
                unsigned short scene = (unsigned short)*words++;
                WHEN_DUE({
                    file_blocks_unkeep_scene(scene);
                    load_queue_unload_scene(scene);
                });
                break;
            }
            case EVENT_ACTION_MAP_IMAGE_SET: {
                unsigned short image = (unsigned short)*words++;
                WHEN_DUE({
                    if (image < MAP_PICTURES) {
                        large_slot_map_image = image;
                    }
                });
                break;
            }
            case EVENT_ACTION_SCENE_PENDING_SET: {
                unsigned short scene = (unsigned short)*words;
                words += 4;
                WHEN_DUE(scene_pending = scene);
                break;
            }
            case EVENT_ACTION_MOVIE_PLAY: {
                unsigned char movie = (unsigned char)*words++;
                WHEN_DUE({
                    if (movie == NOTED_MOVIE) {
                        movie_14_played = 1;
                    }
                    movie_playing = movie;
                });
                break;
            }
            case EVENT_ACTION_EVENT_STATE_SET: {
                unsigned short index = (unsigned short)*words++;
                unsigned char event_state = (unsigned char)*words++;
                WHEN_DUE({
                    if (index < EVENTS) {
                        events[index].state = event_state;
                    }
                });
                break;
            }
            case EVENT_ACTION_EVENT_RUNS_RESET: {
                unsigned short index = (unsigned short)*words++;
                WHEN_DUE({
                    if (index < EVENTS) {
                        events[index].runs_done = 0;
                    }
                });
                break;
            }
            case EVENT_ACTION_GROUP_SETUP_TAKE: {
                unsigned short group = (unsigned short)*words++;
                unsigned char setup = (unsigned char)*words++;
                WHEN_DUE({
                    if (group != GROUP_NO_ID) {
                        group_setup_take_from_frame(map_frame_current, group,
                                                    setup);
                    }
                });
                break;
            }
            case EVENT_ACTION_GROUP_RELEASE: {
                unsigned short group = (unsigned short)*words++;
                done &= action_group_release(mode, group);
                break;
            }
            case EVENT_ACTION_GROUP_VARIABLE_SET: {
                unsigned short group = (unsigned short)*words++;
                unsigned char value = (unsigned char)*words++;
                done &= action_group_variable_set(mode, group, value);
                break;
            }
            case EVENT_ACTION_GROUP_RESUME: {
                unsigned short id = (unsigned short)*words++;
                WHEN_DUE({
                    if (id != GROUP_NO_ID) {
                        Group *group = group_for_id(id);
                        if (group && group->state == GROUP_STOPPED) {
                            group->state = GROUP_RUNNING;
                        }
                    }
                });
                break;
            }
            case EVENT_ACTION_CAMERA_AREAS_RESUME: {
                WHEN_DUE(camera_areas_paused = 0);
                break;
            }
            case EVENT_ACTION_CAMERA_AREAS_PAUSE: {
                WHEN_DUE(camera_areas_paused = 1);
                break;
            }
            case EVENT_ACTION_CAMERA_FOLLOW: {
                done &= action_camera_follow(mode);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_EYE: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_eye(mode, x, y, z, cut, exit_cut,
                                                 exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_EYE_TARGET: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                float look_x = *(float *)words++;
                float look_y = *(float *)words++;
                float look_z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_eye_target(
                    mode, x, y, z, look_x, look_y, look_z, cut, exit_cut,
                    exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_EYE_ORBIT: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_eye_orbit(
                    mode, x, y, z, cut, exit_cut, exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_EYE_WIDTH: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                float width = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_eye_width(
                    mode, x, y, z, width, cut, exit_cut, exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_ORBIT: {
                int angles[2];
                angles[0] = angle_from_degrees_by_reciprocal(*(float *)words++);
                angles[1] = angle_from_degrees_by_reciprocal(*(float *)words++);
                float distance = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_orbit(mode, angles[0], angles[1],
                                                   distance, cut, exit_cut,
                                                   exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_PATH: {
                int path = *words++;
                unsigned short path_count = (unsigned short)*words++;
                unsigned short loops = (unsigned short)*words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &=
                    action_camera_target_path(mode, path, path_count, loops,
                                              cut, exit_cut, exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_PATH_POINTS: {
                int path = *words++;
                unsigned short path_count = (unsigned short)*words++;
                unsigned short loops = (unsigned short)*words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_path_points(mode, path, path_count,
                                                         loops, cut, exit_cut,
                                                         exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_PATH_WIDTH: {
                int path = *words++;
                unsigned short path_count = (unsigned short)*words++;
                float width = *(float *)words++;
                unsigned short loops = (unsigned short)*words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_path_width(
                    mode, path, path_count, width, loops, cut, exit_cut,
                    exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_SUBJECT_SPACE: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                float look_x = *(float *)words++;
                float look_y = *(float *)words++;
                float look_z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_subject_space(
                    x, y, z, look_x, look_y, look_z, cut, exit_cut,
                    exit_begin_from, mode);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_UNIT_SPACE: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_unit_space(
                    mode, family, kind, number, x, y, z, cut, exit_cut,
                    exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_CROWD: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_crowd(mode, x, y, z, cut, exit_cut,
                                                   exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_TARGET_PATH_CROWD: {
                int path = *words++;
                unsigned short path_count = (unsigned short)*words++;
                float width = *(float *)words++;
                unsigned short loops = (unsigned short)*words++;
                unsigned char cut = (unsigned char)*words++;
                unsigned char exit_cut = (unsigned char)*words++;
                unsigned char exit_begin_from = (unsigned char)*words++;
                done &= action_camera_target_path_crowd(
                    mode, path, path_count, width, loops, cut, exit_cut,
                    exit_begin_from);
                break;
            }
            case EVENT_ACTION_CAMERA_SLACK_SET: {
                float target = *(float *)words++;
                float eye = *(float *)words++;
                done &= action_camera_slack_set(mode, target, eye);
                break;
            }
            case EVENT_ACTION_RYU_REQUEST_SCRIPT_ALLOWED_SET: {
                unsigned char value = (unsigned char)*words++;
                done &= action_ryu_request_script_allowed_set(mode, value);
                break;
            }
            case EVENT_ACTION_TEMPLATE_REQUEST_SCRIPT_ALLOWED_SET: {
                unsigned char value = (unsigned char)*words++;
                // @hack redundant: ok starts false, so the ACTION_WAIT
                // assignment changes nothing. else if (mode != ACTION_WAIT)
                // removes that branch
                bool ok = false;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    unsigned char family = template_unit.family;
                    if (family == UNIT_NO_FAMILY) {
                        ok = true;
                    } else if (family == UNIT_CHARACTER) {
                        template_info.request_script_allowed = value;
                        ok = true;
                    }
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_CAMERA_SUBJECT_SET: {
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                unsigned char unused = (unsigned char)*words++;
                done &= action_camera_subject_set(family, kind, mode, number,
                                                  unused);
                break;
            }
            case EVENT_ACTION_CAMERA_SUBJECT_RESET: {
                done &= action_camera_subject_reset(mode);
                break;
            }
            case EVENT_ACTION_CAMERA_PROGRAM_RUN: {
                int label = *words++;
                done &= action_camera_program_run(mode, label);
                break;
            }
            case EVENT_ACTION_CAMERA_PROGRAM_RUN_EXIT: {
                int label = *words++;
                unsigned char script_exit = (unsigned char)*words++;
                done &=
                    action_camera_program_run_exit(mode, label, script_exit);
                break;
            }
            case EVENT_ACTION_CAMERA_SCRIPT_EXIT_SET: {
                unsigned char script_exit = (unsigned char)*words++;
                done &= action_camera_script_exit_set(mode, script_exit);
                break;
            }
            case EVENT_ACTION_CAMERA_SCRIPT_RUN: {
                int index = *words++;
                done &= action_camera_script_run(index, mode);
                break;
            }
            case EVENT_ACTION_CAMERA_SHAKE: {
                int shake = *words++;
                WHEN_DUE(camera_rig_shake(camera_system.current, shake));
                break;
            }
            case EVENT_ACTION_CAMERA_SHAKE_AT: {
                int shake = *words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                done &= action_camera_shake_at(mode, shake, x, y, z);
                break;
            }
            case EVENT_ACTION_CAMERA_WAVES_SET: {
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                unsigned char placed = (unsigned char)*words++;
                int mask = *words++;
                int period = *words++;
                int steps = *words++;
                float amplitude = *(float *)words++;
                float scale_from = *(float *)words++;
                float scale_to = *(float *)words++;
                float jitter = *(float *)words++;
                done &= action_camera_waves_set(x, y, z, placed, mask, period,
                                                steps, amplitude, scale_from,
                                                scale_to, jitter, mode);
                break;
            }
            case EVENT_ACTION_CAMERA_WAVES_STOP: {
                WHEN_DUE(camera_rig_waves_set(camera_system.current, 0));
                break;
            }
            case EVENT_ACTION_MUSIC_FADE_UP: {
                done &= action_music_fade_up(mode);
                break;
            }
            case EVENT_ACTION_MUSIC_FADE_DOWN: {
                done &= action_music_fade_down(mode);
                break;
            }
            case EVENT_ACTION_MUSIC_AREAS_RESET: {
                WHEN_DUE({
                    music_area = MUSIC_AREA_NONE;
                    music_region = MUSIC_REGION_ASK;
                });
                break;
            }
            case EVENT_ACTION_MUSIC_SET_FADING_IN: {
                int sound = *words++;
                done &= action_music_set_fading_in(mode, sound);
                break;
            }
            case EVENT_ACTION_MUSIC_SET: {
                int sound = *words++;
                done &= action_music_set(sound, mode);
                break;
            }
            case EVENT_ACTION_MUSIC_RELEASE: {
                WHEN_DUE(event_music_release());
                break;
            }
            case EVENT_ACTION_MUSIC_OVERRIDE_START: {
                int music = *words++;
                WHEN_DUE(music_override_start(music));
                break;
            }
            case EVENT_ACTION_MUSIC_OVERRIDE_END: {
                WHEN_DUE(music_override_end());
                break;
            }
            case EVENT_ACTION_MUSIC_FADE_TO: {
                int percent = *words++;
                int frames = *words++;
                done &= action_music_fade_to(mode, percent, frames);
                break;
            }
            case EVENT_ACTION_SOUND_PLAY: {
                int sound = *words++;
                done &= action_sound_play(mode, sound);
                break;
            }
            case EVENT_ACTION_SOUND_PLAY_AT: {
                int sound = *words++;
                const Vector *position = (const Vector *)words;
                words += 4;
                done &= action_sound_play_at(sound, mode, position);
                break;
            }
            case EVENT_ACTION_SOUND_PLAY_ON_UNIT: {
                int sound = *words++;
                unsigned char family = (unsigned char)*words++;
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                done &= action_sound_play_on_unit(sound, family, kind, number,
                                                  mode);
                break;
            }
            case EVENT_ACTION_SOUND_PLAY_FADING_UP: {
                int sound = *words++;
                int frames = *words++;
                done &= action_sound_play_fading_up(mode, sound, frames);
                break;
            }
            case EVENT_ACTION_VOICE_PLAY: {
                int sound = *words++;
                int voice_language = *words++;
                WHEN_DUE({
                    if (voice_language == system_save.voice_language) {
                        sound_start_unplaced(sound);
                    }
                });
                break;
            }
            case EVENT_ACTION_SOUND_FADE_OUT: {
                int sound = *words++;
                done &= action_sound_fade_out(mode, sound);
                break;
            }
            case EVENT_ACTION_SOUND_FADE_DOWN: {
                int sound = *words++;
                int frames = *words++;
                WHEN_DUE(channels_fade(sound, 0, FADE_FROM_CURRENT, frames));
                break;
            }
            case EVENT_ACTION_CHANNELS_STOP: {
                WHEN_DUE(channels_stop(CHANNELS_ALL));
                break;
            }
            case EVENT_ACTION_CHANNELS_PAUSE: {
                WHEN_DUE(channels_pause(CHANNELS_ALL));
                break;
            }
            case EVENT_ACTION_CHANNELS_RESUME: {
                WHEN_DUE(channels_resume(CHANNELS_ALL));
                break;
            }
            case EVENT_ACTION_REVERB_SET: {
                int preset = *words++;
                WHEN_DUE({
                    sound_reverb_set(preset);
                    if (preset != WATER_REVERB_UNDER) {
                        water_reverb_above = preset;
                    }
                });
                break;
            }
            case EVENT_ACTION_CHANNELS_FILTER_SET: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    // @hack redundant: the filter >= 0 test always passes.
                    // without it, the store is just channels_filtered = value
                    int filter = value;
                    if (filter >= 0) {
                        channels_filtered = filter;
                    }
                    channels_filter_set(filter);
                });
                break;
            }
            case EVENT_ACTION_RUMBLE: {
                unsigned short kind = (unsigned short)*words++;
                unsigned char priority = (unsigned char)*words++;
                WHEN_DUE(rumble_request_set(player_pads[0], kind, priority,
                                            RUMBLE_NO_OWNER, 0));
                break;
            }
            case EVENT_ACTION_PLAYER_CONTROL_ON: {
                done &= action_player_control_on(mode);
                break;
            }
            case EVENT_ACTION_PLAYER_PAD_ACTION_ENABLE: {
                int action = *words++;
                done &= action_player_pad_action_enable(mode, action);
                break;
            }
            case EVENT_ACTION_PLAYER_CONTROL_OFF: {
                done &= action_player_control_off(mode);
                break;
            }
            case EVENT_ACTION_PLAYER_PAD_ACTION_DISABLE: {
                int action = *words++;
                done &= action_player_pad_action_disable(mode, action);
                break;
            }
            case EVENT_ACTION_PLAYER_CONTROL_OFF_KEEPING_ITEMS: {
                done &= action_player_control_off_keeping_items(mode);
                break;
            }
            case EVENT_ACTION_TEXT_DRAW: {
                int x = *words++;
                int y = *words++;
                int offset = *words++;
                done &= action_text_draw(mode, event_text(offset), x, y);
                break;
            }
            case EVENT_ACTION_TEXT_DRAW_ANCHORED: {
                int x = *words++;
                int y = *words++;
                unsigned char anchor = (unsigned char)*words++;
                int offset = *words++;
                done &= action_text_draw_anchored(mode, event_text(offset), x,
                                                  y, anchor);
                break;
            }
            case EVENT_ACTION_TEXT_BOX_OPEN: {
                int offset = *words++;
                done &= action_text_box_open(mode, event_text(offset));
                break;
            }
            case EVENT_ACTION_TEXT_BOX_OPEN_NOT_HOLDING: {
                int offset = *words++;
                done &=
                    action_text_box_open_not_holding(mode, event_text(offset));
                break;
            }
            case EVENT_ACTION_TEXT_BOX_REVEAL: {
                int duration = *words++;
                done &= action_text_box_reveal(mode, duration);
                break;
            }
            case EVENT_ACTION_TEXT_BOX_TWEENS_FINISH: {
                WHEN_DUE(text_box_tweens_finish(MAIN_BOX));
                break;
            }
            case EVENT_ACTION_TEXT_BOX_CLOSE: {
                WHEN_DUE({
                    text_box_close(MAIN_BOX);
                    message_strip_close_and_release();
                    message_window_close_and_release();
                });
                break;
            }
            case EVENT_ACTION_CAPTION_OPEN_PLAIN: {
                unsigned short x = (unsigned short)*words++;
                unsigned short y = (unsigned short)*words++;
                int offset = *words++;
                // @hack spelling: the texts' base is read above the test, not
                // through event_text(offset) under it
                const char *texts = (const char *)map_file_base();
                WHEN_DUE({
                    char *text =
                        text_section_copy(CAPTION_TEXT_SLOT, texts + offset);
                    if (text) {
                        caption_open(text, x, y);
                    }
                });
                break;
            }
            case EVENT_ACTION_TEXT_BOX_OPEN_FADED: {
                int offset = *words++;
                done &= action_text_box_open_faded(mode, event_text(offset));
                break;
            }
            case EVENT_ACTION_PLAYER_FILES_REQUEST: {
                unsigned char set = (unsigned char)*words++;
                WHEN_DUE(player_files_pending = set);
                break;
            }
            case EVENT_ACTION_UNIT_BAR_SET_WHOLE: {
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                unsigned char take = (unsigned char)*words++;
                done &=
                    action_unit_bar_set(kind, mode, take, number, UNIT_WHOLE);
                break;
            }
            case EVENT_ACTION_UNIT_BAR_SET: {
                unsigned short kind = (unsigned short)*words++;
                unsigned char number = (unsigned char)*words++;
                unsigned char part = (unsigned char)*words++;
                unsigned char take = (unsigned char)*words++;
                done &= action_unit_bar_set(kind, mode, take, number, part);
                break;
            }
            case EVENT_ACTION_ENTRY_SELECT: {
                unsigned short entry = (unsigned short)*words++;
                WHEN_DUE({
                    if (entry == EVENT_ENTRY_NONE) {
                        event_entry_selected = entry;
                        model_camera_settings_index = 0;
                    } else {
                        event_entry_selected = entry;
                    }
                });
                break;
            }
            case EVENT_ACTION_MODEL_CAMERA_SETTINGS_SELECT: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE(model_camera_settings_index = value);
                break;
            }
            case EVENT_ACTION_HUD_SHOWN_SET: {
                unsigned char shown = (unsigned char)*words++;
                WHEN_DUE({
                    hud_shown = shown;
                    if (hud_shown != 1) {
                        corner_icons_reset();
                    }
                });
                break;
            }
            case EVENT_ACTION_SPRITE_119_DRAW: {
                int x = *words++;
                int y = *words++;
                done &= action_sprite_119_draw(mode, x, y);
                break;
            }
            case EVENT_ACTION_ITEM_ANNOUNCE: {
                unsigned short item = (unsigned short)*words++;
                done &= action_item_announce(mode, item);
                break;
            }
            case EVENT_ACTION_PUZZLE_REQUEST: {
                int puzzle = *words++;
                WHEN_DUE(puzzle_request = puzzle);
                break;
            }
            case EVENT_ACTION_MAP_REQUEST_SHOP: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    map_request = MAP_REQUEST_SHOP;
                    map_request_value = value;
                });
                break;
            }
            case EVENT_ACTION_MAP_REQUEST_TITLE: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    saved_game.card_title = value;
                    map_request = MAP_REQUEST_TITLE;
                });
                break;
            }
            case EVENT_ACTION_SAVE_REQUEST_NO_START_SLOT: {
                unsigned short install_list = (unsigned short)*words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                int angle_x = *words++;
                int angle_y = *words++;
                int angle_z = *words++;
                done &= action_save_request(
                    mode, install_list, PLAYER_START_SLOT_NONE, x, y, z,
                    angle_x, angle_y, angle_z, event_index);
                break;
            }
            case EVENT_ACTION_SAVE_REQUEST: {
                unsigned short install_list = (unsigned short)*words++;
                unsigned short start_slot = (unsigned short)*words++;
                float x = *(float *)words++;
                float y = *(float *)words++;
                float z = *(float *)words++;
                int angle_x = *words++;
                int angle_y = *words++;
                int angle_z = *words++;
                done &=
                    action_save_request(mode, install_list, start_slot, x, y, z,
                                        angle_x, angle_y, angle_z, event_index);
                break;
            }
            case EVENT_ACTION_SKIP_SEVEN_WORDS: {
                // @hack spelling: three arms assign literals to ok. done &=
                // mode != ACTION_WAIT folds them into one expression
                words += 7;
                bool ok;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    ok = true;
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_CHAPTER_SCREEN_SHOW: {
                unsigned char whole = (unsigned char)*words++;
                unsigned char shown = (unsigned char)*words++;
                done &= action_chapter_screen_show(mode, whole, shown);
                break;
            }
            case EVENT_ACTION_RESULTS_SHOW: {
                unsigned char whole = (unsigned char)*words++;
                unsigned char shown = (unsigned char)*words++;
                done &= action_results_show(mode, whole, shown);
                break;
            }
            case EVENT_ACTION_MAP_REQUEST_MAP_ITEM: {
                unsigned short value = (unsigned short)*words++;
                WHEN_DUE({
                    map_request = MAP_REQUEST_MAP_ITEM;
                    map_request_value = value;
                });
                break;
            }
            case EVENT_ACTION_MAP_MARK_SET: {
                unsigned short row = (unsigned short)*words++;
                unsigned char column = (unsigned char)*words++;
                unsigned char mark = (unsigned char)*words++;
                WHEN_DUE({
                    if (row < MAP_MARK_ROWS && column < MAP_MARK_COLUMNS &&
                        mark < MAP_MARK_VALUES) {
                        saved_game.map_marks[row][column] = mark;
                    }
                });
                break;
            }
            case EVENT_ACTION_PROMPT_OPEN: {
                // @hack type: store the integer offset in a const char * before
                // looking up the text
                const char *text = WORD_AS_POINTER(const char *, *words++);
                if (text) {
                    text = event_text(POINTER_AS_WORD(int, text));
                }
                WHEN_DUE({
                    char *copy = text_section_copy(PROMPT_OPEN_SLOT, text);
                    if (copy) {
                        prompt_open(copy);
                    }
                });
                break;
            }
            case EVENT_ACTION_PROMPT_FADE_OUT: {
                WHEN_DUE(prompt_fade_out());
                break;
            }
            case EVENT_ACTION_PROMPT_SHOW: {
                // @hack type: store the integer offset in a const char * before
                // looking up the text
                const char *text = WORD_AS_POINTER(const char *, *words++);
                if (text) {
                    text = event_text(POINTER_AS_WORD(int, text));
                }
                done &= action_prompt_show(mode, text);
                break;
            }
            case EVENT_ACTION_MAP_REQUEST_DESCRIBED_ITEM: {
                unsigned short value = (unsigned short)*words++;
                WHEN_DUE({
                    map_request = MAP_REQUEST_DESCRIBED_ITEM;
                    map_request_value = value;
                });
                break;
            }
            case EVENT_ACTION_LOAD_COVER_REQUEST: {
                unsigned char cover = (unsigned char)*words++;
                // @hack redundant: the ACTION_WAIT branch sets ok to false, its
                // starting value. else if (mode != ACTION_WAIT) removes the
                // need for that branch
                bool ok = false;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    if (load_cover_request == LOAD_COVER_REQUEST_NONE) {
                        load_cover_request = cover ? LOAD_COVER_REQUEST_COVER
                                                   : LOAD_COVER_REQUEST_STOP;
                        ok = true;
                    }
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_MARK_BOX_LIST_SET: {
                unsigned char which = (unsigned char)*words++;
                WHEN_DUE(mark_box_list = which);
                break;
            }
            case EVENT_ACTION_MAP_REQUEST_SAVE: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    map_request = MAP_REQUEST_SAVE;
                    map_request_value = value;
                });
                break;
            }
            case EVENT_ACTION_PLAY_REQUEST: {
                unsigned char request = (unsigned char)*words++;
                WHEN_DUE(play_request = request);
                break;
            }
            case EVENT_ACTION_MAP_CLEARED: {
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    switch (value) {
                    case REQUEST_MAP_CLEAR:
                        play_request = PLAY_REQUEST_CLEARED;
                        break;
                    }
                });
                break;
            }
            case EVENT_ACTION_PAD_BUTTON_WAIT: {
                unsigned char unused = (unsigned char)*words++;
                unsigned char button = (unsigned char)*words++;
                unsigned int steps = *words++;
                done &=
                    action_pad_button_wait(mode, unused, button, steps, event);
                break;
            }
            case EVENT_ACTION_MENUS_OUT_COUNT: {
                unsigned char out = (unsigned char)*words++;
                WHEN_DUE({
                    if (out == MENU_HOLD_ADD) {
                        menus_out++;
                    } else if (menus_out > 0) {
                        menus_out--;
                    }
                });
                break;
            }
            case EVENT_ACTION_DATA_IDS_SUM_SET: {
                unsigned char on = (unsigned char)*words++;
                WHEN_DUE(data_ids_sum_on = on);
                break;
            }
            case EVENT_ACTION_UNITS_ROOMS_ASSIGN: {
                unsigned char player_only = (unsigned char)*words++;
                WHEN_DUE(units_rooms_assign(player_only));
                break;
            }
            case EVENT_ACTION_EVENT_FLAG_SET: {
                unsigned char flag = (unsigned char)*words++;
                unsigned char value = (unsigned char)*words++;
                WHEN_DUE({
                    // @bug memory: flag index 0xff is one past event_flags and
                    // overwrites saved_game.level_states[0]
                    saved_game.event_flags[flag] = value;
                });
                break;
            }
            case EVENT_ACTION_CARD_TITLE_DIM: {
                unsigned char index = (unsigned char)*words++;
                WHEN_DUE({
                    // @bug memory: index >= CARD_TITLES overwrites
                    // event_flags[index - CARD_TITLES]
                    saved_game.card_titles_dim[index] = 1;
                });
                break;
            }
            case EVENT_ACTION_CHAPTER_ADVANCE: {
                done &= action_chapter_advance(mode);
                break;
            }
            case EVENT_ACTION_CHAPTER_CURRENT_SET: {
                unsigned char current = (unsigned char)*words++;
                done &= action_chapter_current_set(mode, current);
                break;
            }
            case EVENT_ACTION_BLOCK_GROUP: {
                words++;
                bool ok;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    ok = false;
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_PRELOAD_REQUEST_FIND: {
                unsigned short key = (unsigned short)*words++;
                WHEN_DUE(preload_request_find(key, true));
                break;
            }
            case EVENT_ACTION_EXIT_LINK_FIND: {
                unsigned short key = (unsigned short)*words++;
                bool followed = false;
                bool ok;
                if (mode == ACTION_DONE) {
                    ok = true;
                } else if (mode == ACTION_WAIT) {
                    ok = false;
                } else {
                    if (exit_link_find(key)) {
                        followed = true;
                    }
                    ok = followed;
                }
                done &= ok;
                break;
            }
            case EVENT_ACTION_CAPTION_OPEN: {
                unsigned short x = (unsigned short)*words++;
                unsigned short y = (unsigned short)*words++;
                caption_offset = *words++;
                done &=
                    action_caption_open(event_text(caption_offset), x, y, mode);
                break;
            }
            case EVENT_ACTION_DROPS_COLLECT_ALL: {
                WHEN_DUE(drops_collect_all());
                break;
            }
            case EVENT_ACTION_ITEM_GIVE: {
                unsigned short item = (unsigned short)*words++;
                char amount = (char)*words++;
                done &= action_item_give(mode, item, amount);
                break;
            }
            default:
                // unknown opcodes stall the interpreter on this word
                words--;
                break;
            }
        }
        template_apply(held, held_index, create, remove, taken_always);
        count--;
        if (count <= 0) {
            break;
        }
    }
    *state = done ? EVENT_GROUP_DONE : EVENT_GROUP_PENDING;
    row_choices_clear_unpinned();
    *next = words;
    return done;
}

bool action_mode_set(Event *event, unsigned char fixed, unsigned char *mode,
                     int scale, int time, int state)
{
    bool result = false;
    unsigned int due = fixed ? time : event->runs_done * scale + time;
    unsigned int steps = event->action_steps;
    if (steps == EVENT_STEPS_NONE) {
        *mode = ACTION_WAIT;
    } else if (due > steps) {
        *mode = ACTION_WAIT;
    } else if (state != EVENT_GROUP_DONE) {
        *mode = due == steps ? ACTION_NOW : ACTION_LATE;
        result = true;
    } else {
        *mode = ACTION_DONE;
        result = true;
    }
    return result;
}

bool action_hold_selected(unsigned char mode, unsigned char *list, char *count,
                          Event *event, Unit **held, unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    selected_units_list(event, list, count);
    last_listed_hold(list, count, held, held_index);
    return true;
}

bool action_hold_copy_of_last(unsigned char mode, char *count, Event *event,
                              unsigned char *list, Unit **held,
                              unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    selected_units_list(event, list, count);
    *held_index = 0;
    *held = 0;
    if (*count > 0) {
        char last = *count - 1;
        unsigned char index = list[last];
        unsigned char record = units[index].record;
        template_unit = units[index];
        if (units[index].family == UNIT_CHARACTER) {
            template_info = character_infos[record];
            for (int i = 0; i < HEALTH_WORDS; i++) {
                template_info.health[i] = template_info.health_max[i];
            }
        } else if (units[index].family == UNIT_OBJECT) {
            template_object_info = object_infos[record];
        } else if (units[index].family == UNIT_ITEM) {
            template_item_info = item_infos[record];
        }
        unsigned char free_index;
        unsigned char free_record;
        bool found =
            unit_place_find(template_unit.family, template_unit.kind,
                            UNIT_NUMBER_FREE, &free_index, &free_record);
        template_unit.number =
            unit_free_number(template_unit.family, template_unit.kind);
        // @bug uninitialized: when unit_place_find fails, free_record is
        // copied without initialization. *held stays null, so template_apply
        // ignores the copy
        template_unit.record = free_record;
        if (found) {
            *held_index = free_index;
            *held = &units[free_index];
        }
    }
    return true;
}

bool action_hold_by_keys(unsigned char family, unsigned char mode,
                         unsigned short kind, unsigned char number,
                         unsigned char *list, Unit **held,
                         unsigned char *held_index, char *count)
{
    bool result = false;
    unsigned char index = 0;
    // @hack redundant: record set to 0. it is read only when unit_place_find
    // has written it
    unsigned char record = 0;
    Unit *unit = 0;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    bool placed = unit_place_find(family, kind, number, &index, &record);
    // @bug logic: this adds a unit every pass. the loop removes one per
    // pass, so an earlier hold that queued a unit prevents termination
    //
    // @bug memory: two of these actions increase *count on every pass
    // until the write overruns list
    list[*count] = index;
    (*count)++;
    if (placed) {
        unit = &units[index];
        // @hack spelling: placed_family refers to a copy made by +unit->family.
        // the test can read unit->family directly
        const unsigned char &placed_family = +unit->family;
        if (placed_family == UNIT_NO_FAMILY) {
            unit_reset(&template_unit);
            template_unit.family = family;
            template_unit.kind = kind;
            unsigned char free_number = number;
            if (free_number == UNIT_NUMBER_FREE) {
                free_number = unit_free_number(family, kind);
            }
            template_unit.number = free_number;
            template_unit.record = record;
            switch (family) {
            case UNIT_ITEM:
                item_info_clear(&template_item_info);
                template_item_info.in_use = 1;
                break;
            case UNIT_OBJECT:
                template_object_info.info_byte = 0;
                template_object_info.part_count = 0;
                template_object_info.used = 1;
                break;
            case UNIT_CHARACTER:
                character_info_reset(&template_info);
                template_info.in_use = 1;
                break;
            }
        } else {
            template_unit = units[index];
            if (family == UNIT_CHARACTER) {
                template_info = character_infos[template_unit.record];
            } else if (family == UNIT_OBJECT) {
                template_object_info = object_infos[template_unit.record];
            } else if (family == UNIT_ITEM) {
                template_item_info = item_infos[template_unit.record];
            }
        }
        result = true;
    }
    *held_index = index;
    *held = unit;
    return result;
}

bool action_hold_by_family_kind(unsigned char mode, unsigned char family,
                                unsigned short kind, unsigned char *list,
                                char *count, Unit **held,
                                unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (*count <= 0) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (family == unit->family && kind == unit->kind &&
                unit_info_in_use(unit) && *count < UNITS) {
                list[*count] = i;
                (*count)++;
            }
        }
    }
    last_listed_hold(list, count, held, held_index);
    return true;
}

bool action_hold_by_family(unsigned char mode, unsigned char family,
                           unsigned char *list, char *count, Unit **held,
                           unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (*count <= 0) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (family == unit->family && unit_info_in_use(unit) &&
                *count < UNITS) {
                list[*count] = i;
                (*count)++;
            }
        }
    }
    last_listed_hold(list, count, held, held_index);
    return true;
}

bool action_hold_by_tag(unsigned char mode, unsigned char tag,
                        unsigned char *list, char *count, Unit **held,
                        unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (*count <= 0) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (tag == unit->tag && unit_info_in_use(unit) && *count < UNITS) {
                list[*count] = i;
                (*count)++;
            }
        }
    }
    last_listed_hold(list, count, held, held_index);
    return true;
}
