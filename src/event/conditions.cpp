// walks a group of event conditions, reading the operands and running the
// test for each

#include <string.h>
#include <winbase.h>
#include "ai/group.h"
#include "camera/rig.h"
#include "event/conditions.h"
#include "event/event.h"
#include "file/block.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/score.h"
#include "game/world.h"
#include "map/link.h"
#include "map/map.h"
#include "map/request.h"
#include "map/room.h"
#include "map/stream.h"
#include "math/random.h"
#include "save/saved_game.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// compare the console's time of day with a time
bool local_time_test(bool at_most, unsigned char hour, unsigned char minute,
                     unsigned char second);

unsigned char map_preload_step;

unsigned char preload_request_kind;

int play_steps;

Event events[EVENTS];

// invert the state comparison in CONDITION_EVENT_STATE
#define STATE_NOT_BIT 0x80

// @hack type: some flag operands are read as *(bool *)at++. for a byte of 0 or
// 1, (unsigned char)*at++ != 0 gives the same value
bool event_conditions_run(unsigned char held, Event *event, unsigned int *words,
                          unsigned int **next)
{
    bool result = true;
    memset(event->selected, 1, sizeof event->selected);
    while (*words != EVENT_AND && *words != EVENT_OR &&
           *words != EVENT_ACTIONS) {
        unsigned int *at = words;
        switch (*at++) {
        case CONDITION_EVENT_STATE: {
            unsigned short index = (unsigned short)*at++;
            unsigned char state = (unsigned char)*at++;
            bool found = false;
            if (index < EVENTS) {
                if (state & STATE_NOT_BIT) {
                    if ((state & ~STATE_NOT_BIT) != events[index].state) {
                        found = true;
                    }
                } else if (state == events[index].state) {
                    found = true;
                }
            }
            result = found;
            break;
        }
        case CONDITION_EVENT_FLAG: {
            unsigned char index = (unsigned char)*at++;
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            // @bug memory: event_flags holds 255 flags, so an index of 0xff
            // reads saved_game.level_states[0]
            if (value == saved_game.event_flags[index]) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_PLAY_SECONDS: {
            unsigned char at_most = (unsigned char)*at++;
            int seconds = *at++;
            bool found = false;
            if (!at_most) {
                if (play_steps >= seconds * SECOND_STEPS) {
                    found = true;
                }
            } else if (play_steps <= seconds * SECOND_STEPS) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_EVENT_SPENT_SECONDS: {
            unsigned char at_most = (unsigned char)*at++;
            unsigned short index = (unsigned short)*at++;
            unsigned int seconds = *at++;
            bool found = false;
            if (index < EVENTS &&
                events[index].spent_steps != EVENT_STEPS_NONE) {
                if (!at_most) {
                    if (events[index].spent_steps >= seconds * SECOND_STEPS) {
                        found = true;
                    }
                } else if (events[index].spent_steps <=
                           seconds * SECOND_STEPS) {
                    found = true;
                }
            }
            result = found;
            break;
        }
        case CONDITION_LOCAL_TIME: {
            bool at_most = *(bool *)at++;
            unsigned char hour = (unsigned char)*at++;
            unsigned char minute = (unsigned char)*at++;
            unsigned char second = (unsigned char)*at++;
            result = local_time_test(at_most, hour, minute, second);
            break;
        }
        case CONDITION_HELD_STEPS: {
            unsigned char at_most = (unsigned char)*at++;
            unsigned int steps = *at++;
            bool found = false;
            if (held) {
                event->held_steps++;
            } else {
                event->held_steps = 0;
            }
            if (!at_most) {
                if (event->held_steps >= steps) {
                    found = true;
                }
            } else if (event->held_steps <= steps) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_UNITS_FAMILY_KIND: {
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            result = units_filter_family_kind(event->selected, family, kind);
            break;
        }
        case CONDITION_UNITS_FAMILY: {
            unsigned char family = (unsigned char)*at++;
            result = units_filter_family(event->selected, family);
            break;
        }
        case CONDITION_UNITS_NUMBER: {
            unsigned char number = (unsigned char)*at++;
            result = units_filter_number(event->selected, number);
            break;
        }
        case CONDITION_UNITS_TAG_AT_LEAST: {
            unsigned char tag = (unsigned char)*at++;
            result = units_filter_tag_at_least(event->selected, tag);
            break;
        }
        case CONDITION_UNITS_SIDE: {
            unsigned char side = (unsigned char)*at++;
            result = units_filter_side(side, event->selected);
            break;
        }
        case CONDITION_UNITS_COUNT: {
            unsigned char at_most = (unsigned char)*at++;
            int count = *at++;
            result = units_count_test(event->selected, count, at_most);
            break;
        }
        case CONDITION_UNITS_MOVE: {
            unsigned char equal = (unsigned char)*at++;
            // @hack type: which is unsigned short, though unsigned char is
            // wide enough
            unsigned short which = (unsigned char)*at++;
            unsigned short value = (unsigned short)*at++;
            result = units_filter_move(equal, which, value, event->selected);
            break;
        }
        case CONDITION_UNITS_IN_HOLD: {
            unsigned char hold = (unsigned char)*at++;
            result = units_filter_in_hold(hold, event->selected);
            break;
        }
        case CONDITION_UNITS_GROUP: {
            unsigned short group = (unsigned short)*at++;
            result = units_filter_group(group, event->selected);
            break;
        }
        case CONDITION_UNITS_SPENT:
            result = units_filter_spent(event->selected);
            break;
        case CONDITION_UNITS_DEFEAT_UNCOUNTED:
            result = units_filter_defeat_uncounted(event->selected);
            break;
        case CONDITION_UNITS_HEALTH: {
            bool at_most = *(bool *)at++;
            unsigned short health = (unsigned short)*at++;
            result = units_filter_health(at_most, event->selected, health);
            break;
        }
        case CONDITION_UNITS_HEALTH_WORD: {
            unsigned char at_most = (unsigned char)*at++;
            unsigned char word = (unsigned char)*at++;
            unsigned short health = (unsigned short)*at++;
            result = units_filter_health_word(event->selected, at_most, health,
                                              word);
            break;
        }
        case CONDITION_UNITS_HEALTH_PERCENT: {
            bool at_most = *(bool *)at++;
            float percent = *(float *)at++;
            result =
                units_filter_health_percent(event->selected, at_most, percent);
            break;
        }
        case CONDITION_UNITS_HEALTH_WORD_PERCENT: {
            bool at_most = *(bool *)at++;
            unsigned char word = (unsigned char)*at++;
            float percent = *(float *)at++;
            result = units_filter_health_word_percent(event->selected, at_most,
                                                      word, percent);
            break;
        }
        case CONDITION_UNITS_NEAR_POINT: {
            bool at_most = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float range_squared = *(float *)at++;
            result = units_filter_near_point(at_most, x, y, z, range_squared,
                                             event->selected);
            break;
        }
        case CONDITION_UNITS_IN_BOX: {
            bool inside = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            result =
                units_filter_in_box(inside, x, y, z, size_x, size_y, size_z,
                                    angle_x, angle_y, angle_z, event->selected);
            break;
        }
        case CONDITION_UNITS_NEAR_LISTED_POINT: {
            bool at_most = *(bool *)at++;
            int offset = *at++;
            int index = *at++;
            result = units_filter_near_listed_point(at_most, offset, index,
                                                    event->selected);
            break;
        }
        case CONDITION_UNITS_NEAR_UNIT: {
            bool at_most = *(bool *)at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            float range_squared = *(float *)at++;
            result = units_filter_near_unit(at_most, family, kind, number,
                                            range_squared, event->selected);
            break;
        }
        case CONDITION_UNITS_IN_UNIT_BOX: {
            bool inside = *(bool *)at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            result = units_filter_in_unit_box(
                inside, family, kind, number, x, y, z, size_x, size_y, size_z,
                angle_x, angle_y, angle_z, event->selected);
            break;
        }
        case CONDITION_UNITS_FACING: {
            bool at_most = *(bool *)at++;
            int x = *at++;
            int y = *at++;
            int z = *at++;
            int limit = *at++;
            result =
                units_filter_facing(at_most, x, y, z, limit, event->selected);
            break;
        }
        case CONDITION_UNITS_FACING_LISTED: {
            bool at_most = *(bool *)at++;
            int offset = *at++;
            int index = *at++;
            result = units_filter_facing_listed(at_most, offset, index,
                                                event->selected);
            break;
        }
        case CONDITION_UNITS_FACING_UNIT: {
            bool at_most = *(bool *)at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            int limit = *at++;
            result = units_filter_facing_unit(at_most, family, kind, number,
                                              limit, event->selected);
            break;
        }
        case CONDITION_UNITS_FACING_POINT: {
            bool at_most = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            int limit = *at++;
            result = units_filter_facing_point(event->selected, at_most, x, y,
                                               z, limit);
            break;
        }
        case CONDITION_UNITS_VOLUME: {
            unsigned char volume = (unsigned char)*at++;
            result = units_filter_volume(event->selected, volume);
            break;
        }
        case CONDITION_UNITS_ROOM: {
            unsigned char room = (unsigned char)*at++;
            result = units_filter_room(event->selected, room);
            break;
        }
        case CONDITION_UNITS_HIT_BY_SEGMENT: {
            float from_x = *(float *)at++;
            float from_y = *(float *)at++;
            float from_z = *(float *)at++;
            float to_x = *(float *)at++;
            float to_y = *(float *)at++;
            float to_z = *(float *)at++;
            float radius = *(float *)at++;
            result =
                units_filter_hit_by_segment(from_x, from_y, from_z, to_x, to_y,
                                            to_z, radius, event->selected);
            break;
        }
        case CONDITION_UNITS_ITEM_HELD: {
            bool item_held = *(bool *)at++;
            unsigned short item = (unsigned short)*at++;
            item = unit_kind_remap(UNIT_ITEM, item);
            result = units_filter_item_held(item_held, item, event->selected);
            break;
        }
        case CONDITION_UNITS_ITEM_COUNT: {
            bool at_most = *(bool *)at++;
            unsigned short item = (unsigned short)*at++;
            unsigned char count = (unsigned char)*at++;
            item = unit_kind_remap(UNIT_ITEM, item);
            result =
                units_item_count_test(at_most, item, count, event->selected);
            break;
        }
        case CONDITION_UNITS_ITEM_FULL: {
            bool full = *(bool *)at++;
            unsigned short item = (unsigned short)*at++;
            item = unit_kind_remap(UNIT_ITEM, item);
            result = units_item_full_test(full, item, event->selected);
            break;
        }
        case CONDITION_UNITS_PAIRED: {
            bool paired = *(bool *)at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            result = units_filter_paired(paired, family, kind, number,
                                         event->selected);
            break;
        }
        // @hack spelling: the cases from here to
        // CONDITION_PLAYER_STICK_TOWARD_POINT come before
        // CONDITION_PLAYER_BOX_ITEM. the switch can follow the order
        // of the codes
        case CONDITION_UNITS_OPEN_PRESSED:
            result = units_filter_open_pressed(event->selected);
            break;
        case CONDITION_UNITS_ACTION_OPEN:
            result = units_filter_action_open(event->selected);
            break;
        case CONDITION_UNITS_MARK_WITHIN: {
            unsigned char within = (unsigned char)*at++;
            result = units_filter_mark_within(within, event->selected);
            break;
        }
        case CONDITION_PLAYER_STICK: {
            bool at_most = *(bool *)at++;
            int x = *at++;
            int y = *at++;
            int z = *at++;
            int limit = *at++;
            result = player_stick_test(at_most, x, y, z, limit);
            break;
        }
        case CONDITION_PLAYER_STICK_LISTED: {
            bool at_most = *(bool *)at++;
            int offset = *at++;
            int index = *at++;
            result = player_stick_listed_test(at_most, offset, index);
            break;
        }
        case CONDITION_PLAYER_STICK_TOWARD_UNIT: {
            bool at_most = *(bool *)at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            int limit = *at++;
            result = player_stick_toward_unit_test(at_most, family, kind,
                                                   number, limit);
            break;
        }
        case CONDITION_PLAYER_STICK_TOWARD_POINT: {
            bool at_most = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            int limit = *at++;
            result = player_stick_toward_point_test(at_most, x, y, z, limit);
            break;
        }
        case CONDITION_PLAYER_BOX_ITEM: {
            unsigned short item = (unsigned short)*at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            result = player_box_item_spend(item, x, y, z, size_x, size_y,
                                           size_z, angle_x, angle_y, angle_z);
            break;
        }
        case CONDITION_PLAYER_BOX_FACING_ITEM: {
            unsigned short item = (unsigned short)*at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            int turn_x = *at++;
            int turn_y = *at++;
            int turn_z = *at++;
            int limit = *at++;
            result = player_box_facing_item_spend(
                item, x, y, z, size_x, size_y, size_z, angle_x, angle_y,
                angle_z, turn_x, turn_y, turn_z, limit);
            break;
        }
        case CONDITION_PLAYER_UNIT_BOX_FACING_ITEM: {
            unsigned short item = (unsigned short)*at++;
            unsigned char family = (unsigned char)*at++;
            unsigned short kind = (unsigned short)*at++;
            unsigned char number = (unsigned char)*at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            int turn_x = *at++;
            int turn_y = *at++;
            int turn_z = *at++;
            int limit = *at++;
            item = unit_kind_remap(UNIT_ITEM, item);
            result = player_unit_box_facing_item_spend(
                item, family, kind, number, x, y, z, size_x, size_y, size_z,
                angle_x, angle_y, angle_z, turn_x, turn_y, turn_z, limit);
            break;
        }
        case CONDITION_UNITS_SLOT_ITEM: {
            unsigned char slot = (unsigned char)*at++;
            unsigned short item = (unsigned short)*at++;
            item = unit_kind_remap(UNIT_ITEM, item);
            result = units_filter_slot_item(event->selected, slot, item);
            break;
        }
        case CONDITION_TEXT_BOXES_IDLE: {
            unsigned char idle = (unsigned char)*at++;
            result = text_boxes_idle_test(idle);
            break;
        }
        case CONDITION_CAMERA_MODE_FOLLOW: {
            bool follow = *(bool *)at++;
            bool found = false;
            bool mode_follow = camera_rig_mode == CAMERA_MODE_FOLLOW;
            if (follow == mode_follow) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_CAMERA_SPHERE: {
            bool inside = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float range_squared = *(float *)at++;
            result = camera_sphere_test(inside, x, y, z, range_squared);
            break;
        }
        case CONDITION_CAMERA_BOX: {
            bool inside = *(bool *)at++;
            float x = *(float *)at++;
            float y = *(float *)at++;
            float z = *(float *)at++;
            float size_x = *(float *)at++;
            float size_y = *(float *)at++;
            float size_z = *(float *)at++;
            float angle_x = *(float *)at++;
            float angle_y = *(float *)at++;
            float angle_z = *(float *)at++;
            result = camera_box_test(inside, x, y, z, size_x, size_y, size_z,
                                     angle_x, angle_y, angle_z);
            break;
        }
        case CONDITION_ROOM_READY: {
            bool ready = *(bool *)at++;
            unsigned char room = (unsigned char)*at++;
            bool found = false;
            if (ready == room_is_ready(room)) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_LOAD_QUEUE_BUSY: {
            bool busy = *(bool *)at++;
            result = load_queue_busy_test(busy);
            break;
        }
        case CONDITION_STAGE_FILES_LOADING: {
            unsigned char loading = (unsigned char)*at++;
            unsigned short stage = (unsigned short)*at++;
            result = stage_files_loading_test(loading, stage);
            break;
        }
        case CONDITION_STAGE_LOADED: {
            unsigned char loaded = (unsigned char)*at++;
            unsigned short stage = (unsigned short)*at++;
            result = stage_loaded_test(loaded, stage);
            break;
        }
        case CONDITION_SCENE_LOADING: {
            bool loading = *(bool *)at++;
            // @hack type: store the byte operand in an unsigned short
            unsigned short scene = (unsigned char)*at++;
            bool found = false;
            if (loading != scene_ready(scene)) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_PRELOAD_BUSY: {
            bool busy = *(bool *)at++;
            bool found = false;
            // @hack spelling: set preloading to true, then clear it under this
            // test instead of assigning preloading = !(the test)
            bool preloading = true;
            if (map_preload_step == MAP_PRELOAD_STEP_TAKE &&
                preload_request_kind == PRELOAD_REQUEST_NONE) {
                preloading = false;
            }
            if (busy == preloading) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_FILE_HEAP_OWNER_AT_EDGE: {
            bool at_edge = *(bool *)at++;
            unsigned short owner = (unsigned short)*at++;
            bool found = false;
            if (at_edge == file_heap_owner_at_edge(owner)) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_CHAPTER: {
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            if (chapter >= CHAPTERS || value >= CHAPTERS) {
                result = found;
                break;
            }
            if (value == chapter) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_CHAPTER_AT_LEAST: {
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            if (chapter >= CHAPTERS || value >= CHAPTERS) {
                result = found;
                break;
            }
            if (value <= chapter) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_CHAPTER_AT_MOST: {
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            if (chapter >= CHAPTERS || value >= CHAPTERS) {
                result = found;
                break;
            }
            if (value >= chapter) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_LEVEL_STATE: {
            unsigned short level = (unsigned short)*at++;
            unsigned char equal = (unsigned char)*at++;
            unsigned char state = (unsigned char)*at++;
            bool found = false;
            if (level >= LEVEL_NONE) {
                result = found;
                break;
            }
            if (equal == 1) {
                if (state == saved_game.level_states[level]) {
                    found = true;
                }
            } else if (equal == 0) {
                if (state != saved_game.level_states[level]) {
                    found = true;
                }
            }
            result = found;
            break;
        }
        case CONDITION_LEVEL_COUNT: {
            unsigned short level = (unsigned short)*at++;
            unsigned char at_most = (unsigned char)*at++;
            unsigned char count = (unsigned char)*at++;
            bool found = false;
            // @bug memory: the range check falls through. level >= LEVEL_NONE
            // still reads past saved_game.level_counts
            //
            // @hack redundant: found already holds false at the range check
            if (level >= LEVEL_NONE) {
                found = false;
            }
            if (!at_most) {
                if (count <= saved_game.level_counts[level]) {
                    found = true;
                }
            } else if (count >= saved_game.level_counts[level]) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_PUZZLE_NOT_RUNNING: {
            int puzzle = *at++;
            bool found = false;
            if (puzzle_results[puzzle] != PUZZLE_RUNNING) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_PUZZLE_SOLVED: {
            int puzzle = *at++;
            bool found = false;
            if (puzzle_results[puzzle] == PUZZLE_SOLVED) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_MAP_MARK: {
            unsigned char equal = (unsigned char)*at++;
            unsigned short row = (unsigned short)*at++;
            unsigned char column = (unsigned char)*at++;
            unsigned char value = (unsigned char)*at++;
            result = map_mark_test(equal, row, column, value);
            break;
        }
        case CONDITION_SHOP_CHANGED: {
            unsigned char changed = (unsigned char)*at++;
            bool found = false;
            if (changed == saved_game.shop_changed) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_COUNT_GROUP: {
            unsigned short group = (unsigned short)*at++;
            event->count_group = group;
            result = true;
            break;
        }
        case CONDITION_COUNT_GROUP_MEMBERS: {
            unsigned char at_most = (unsigned char)*at++;
            int count = *at++;
            bool found = false;
            if (event->count_group != GROUP_NO_ID) {
                int members = group_member_count(event->count_group);
                if (!at_most) {
                    if (members >= count) {
                        found = true;
                    }
                } else if (members <= count) {
                    found = true;
                }
            }
            result = found;
            break;
        }
        case CONDITION_PLAYER_PAD_BUTTON: {
            unsigned char pad = (unsigned char)*at++;
            unsigned char button = (unsigned char)*at++;
            unsigned char test = (unsigned char)*at++;
            result = player_pad_button_test(pad, button, test);
            break;
        }
        case CONDITION_STORY_CHAPTER: {
            unsigned char at_most = (unsigned char)*at++;
            unsigned int value = *at++;
            bool found = false;
            if (!at_most) {
                if (saved_game.story_chapter >= value) {
                    found = true;
                }
            } else if (saved_game.story_chapter <= value) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_DIFFICULTY: {
            unsigned char at_most = (unsigned char)*at++;
            unsigned char difficulty = (unsigned char)*at++;
            bool found = false;
            if (!at_most) {
                if (saved_game.difficulty >= difficulty) {
                    found = true;
                }
            } else if (saved_game.difficulty <= difficulty) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_SCENE_SKIPPED: {
            unsigned char skipped = (unsigned char)*at++;
            bool found = false;
            if (skipped == scene_skipped) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_MOVIE_14_PLAYED: {
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            if (value == movie_14_played) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_PLAY_RETRIED: {
            unsigned char value = (unsigned char)*at++;
            bool found = false;
            if (value == play_retried) {
                found = true;
            }
            result = found;
            break;
        }
        case CONDITION_CHANCE: {
            float chance = *(float *)at++;
            bool found = false;
            if (chance >= random_fraction()) {
                found = true;
            }
            result = found;
            break;
        }
        default:
            // the same word is read again, without end
            at--;
            break;
        }
        words = at;
    }
    *next = words;
    return result;
}

bool local_time_test(bool at_most, unsigned char hour, unsigned char minute,
                     unsigned char second)
{
    bool result = false;
    SYSTEMTIME now;
    GetLocalTime(&now);
    unsigned int when = (hour * 60 + minute) * 60 + second;
    // @hack type: cast now.wHour, now.wMinute and now.wSecond to unsigned char
    // instead of using them directly
    unsigned int now_seconds =
        ((unsigned char)now.wHour * 60 + (unsigned char)now.wMinute) * 60 +
        (unsigned char)now.wSecond;
    if (!at_most) {
        if (now_seconds >= when) {
            result = true;
        }
    } else if (now_seconds <= when) {
        result = true;
    }
    return result;
}
