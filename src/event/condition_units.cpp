// the unit tests of an event's conditions

#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "ai/group.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "contact/contact.h"
#include "contact/mark.h"
#include "event/conditions.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

struct MapFile *map_file;

char player_control;

bool units_filter_family_kind(unsigned char *selected, unsigned char family,
                              unsigned short kind)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (family == units[i].family && kind == units[i].kind) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_family(unsigned char *selected, unsigned char family)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (family == units[i].family) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_number(unsigned char *selected, unsigned char number)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (number == UNIT_FREE_NUMBER_FIRST) {
                if (units[i].number >= UNIT_FREE_NUMBER_FIRST) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (number == units[i].number) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_tag_at_least(unsigned char *selected, unsigned char tag)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (tag <= units[i].tag) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_side(unsigned char side, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                if (side == character_infos[units[i].record].side) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (units[i].family == UNIT_ITEM) {
                if (side == item_infos[units[i].record].side) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_count_test(const unsigned char *selected, int count,
                      unsigned char at_most)
{
    int selected_count = 0;
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i] == 1) {
            selected_count++;
        }
    }
    if (!at_most) {
        if (selected_count >= count) {
            result = true;
        }
    } else if (selected_count <= count) {
        result = true;
    }
    return result;
}

bool units_filter_move(unsigned char equal, unsigned short which,
                       unsigned short value, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (selected[i]) {
            selected[i] = 0;
            switch (which) {
            case MOVE_TEST_CLASS_CHANGED:
                if (unit->move_class_before_last == unit->move_class) {
                    break;
                }
                // fall through
            case MOVE_TEST_CLASS:
                if (equal == (value == unit->move_class)) {
                    result = true;
                    selected[i] = 1;
                }
                break;
            case MOVE_TEST_SUBCLASS_CHANGED:
                if (unit->move_subclass_before_last == unit->move_subclass) {
                    break;
                }
                // fall through
            case MOVE_TEST_SUBCLASS:
                if (equal == (value == unit->move_subclass)) {
                    result = true;
                    selected[i] = 1;
                }
                break;
            case MOVE_TEST_MOVE_CHANGED:
                if (unit->move_before_last == unit->move) {
                    break;
                }
                // fall through
            case MOVE_TEST_MOVE: {
                unsigned short move = value;
                if (unit->family == UNIT_CHARACTER) {
                    move = unit_move_for_slot(unit, value);
                }
                if (equal == (move == unit->move)) {
                    result = true;
                    selected[i] = 1;
                }
                break;
            }
            }
        }
    }
    return result;
}

bool units_filter_in_hold(unsigned char hold, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER && hold == unit_in_hold(i)) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_group(unsigned short group, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned short own_group =
                    character_infos[units[i].record].group;
                if (own_group != GROUP_NO_ID && group == own_group) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_filter_spent(unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (unit_is_spent(i)) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_defeat_uncounted(unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                // the UNITS check alone is too loose for character_infos.
                // unit_place_find allocates records below CHARACTERS
                if (record < UNITS) {
                    CharacterInfo *info = &character_infos[record];
                    if (info->in_use && info->defeat_uncounted == 1) {
                        result = true;
                        selected[i] = 1;
                    }
                }
            }
        }
    }
    return result;
}

bool units_filter_health(bool at_most, unsigned char *selected,
                         unsigned short health)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                if (!at_most) {
                    if (character_infos[record].health_total >= health) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (character_infos[record].health_total <= health) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_filter_health_word(unsigned char *selected, unsigned char at_most,
                              unsigned short health, unsigned char word)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                if (!at_most) {
                    if (character_infos[record].health[word] >= health) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (character_infos[record].health[word] <= health) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_filter_health_percent(unsigned char *selected, bool at_most,
                                 float percent)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                float health_percent =
                    (float)character_infos[record].health_total /
                    character_infos[record].health_max_total * 100.0F;
                if (!at_most) {
                    if (health_percent >= percent) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (health_percent <= percent) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_filter_health_word_percent(unsigned char *selected, bool at_most,
                                      unsigned char word, float percent)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                float health_percent =
                    (float)character_infos[record].health[word] /
                    character_infos[record].health_max[word] * 100.0F;
                if (!at_most) {
                    if (health_percent >= percent) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (health_percent <= percent) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_filter_near_point(bool at_most, float x, float y, float z,
                             float range_squared, unsigned char *selected)
{
    bool result = false;
    Vector point;
    vector_set_xyz(&point, x, y, z);
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (at_most && selected[0] && ngb::flash_step) {
        ngb::flash_step->near_point(point, range_squared);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            Unit *unit = &units[i];
            if (ryu_skips_area_triggers(unit)) {
                continue;
            }
            Vector position;
            matrix_push(&map_frames[map_frame_current].from_world);
            matrix_transform_point(&matrix_current, &position.x,
                                   unit->position);
            matrix_pop(1);
            float distance_squared =
                vector_distance_squared_inline(&point, &position);
            if (at_most) {
                if (distance_squared <= range_squared) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (distance_squared >= range_squared) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_in_box(bool inside, float x, float y, float z, float size_x,
                         float size_y, float size_z, float angle_x,
                         float angle_y, float angle_z, unsigned char *selected)
{
    bool result = false;
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (inside && selected[0] && ngb::flash_step) {
        const float box[] = {x,      y,       z,       size_x, size_y,
                             size_z, angle_x, angle_y, angle_z};
        ngb::flash_step->in_box(box);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            Unit *unit = &units[i];
            if (ryu_skips_area_triggers(unit)) {
                continue;
            }
            const float *from = unit->position;
            Vector point;
            matrix_push(&map_frames[map_frame_current].from_world);
            matrix_transform_point(&matrix_current, &point.x, from);
            matrix_pop(1);
            point_set(&point, point.x - x, point.y - y, point.z - z);
            bool within = box_holds(&point, size_x, size_y, size_z, angle_x,
                                    angle_y, angle_z);
            if (inside == within) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_near_listed_point(bool at_most, int offset, int index,
                                    unsigned char *selected)
{
    bool result = false;
    const float *record =
        (const float *)(map_file_base() + index * CONDITION_RECORD_SIZE +
                        offset);
    Vector point;
    vector_set_xyz(&point, record[0], record[1], record[2]);
    float range_squared = record[3] * record[3];
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (at_most && selected[0] && ngb::flash_step) {
        ngb::flash_step->near_point(point, range_squared);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            Vector position;
            matrix_push(&map_frames[map_frame_current].from_world);
            matrix_transform_point(&matrix_current, &position.x,
                                   units[i].position);
            matrix_pop(1);
            float distance_squared =
                vector_distance_squared_inline(&point, &position);
            if (at_most) {
                if (distance_squared <= range_squared) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (distance_squared >= range_squared) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_near_unit(bool at_most, unsigned char family,
                            unsigned short kind, unsigned char number,
                            float range_squared, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            for (int j = 0; j < UNITS; j++) {
                if (j == i || family != units[j].family ||
                    kind != units[j].kind) {
                    continue;
                }
                if (number != CONDITION_ANY_NUMBER &&
                    number != units[j].number) {
                    continue;
                }
                float distance_squared = vector_distance_squared_inline(
                    &units[j].positions[0], &units[i].positions[0]);
                if (at_most) {
                    if (distance_squared <= range_squared) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (distance_squared >= range_squared) {
                    result = true;
                    selected[i] = 1;
                }
                if (selected[i]) {
                    break;
                }
            }
        }
    }
    return result;
}

bool units_filter_in_unit_box(bool inside, unsigned char family,
                              unsigned short kind, unsigned char number,
                              float x, float y, float z, float size_x,
                              float size_y, float size_z, float angle_x,
                              float angle_y, float angle_z,
                              unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (ryu_skips_area_triggers(&units[i])) {
                continue;
            }
            for (int j = 0; j < UNITS; j++) {
                Unit *other = &units[j];
                if (j == i || family != other->family || kind != other->kind) {
                    continue;
                }
                if (number != CONDITION_ANY_NUMBER && number != other->number) {
                    continue;
                }
                const float *from = units[i].position;
                Vector point;
                matrix_push_base();
                const float *other_position = other->position;
                matrix_translate_xyz_paired(
                    other_position[0], other_position[1], other_position[2]);
                matrix_multiply(&other->matrices[0]);
                matrix_invert_rigid();
                matrix_transform_point(&matrix_current, &point.x, from);
                matrix_pop(1);
                point.x -= x;
                point.y -= y;
                point.z -= z;
                point.w = 1.0F;
                bool within = box_holds(&point, size_x, size_y, size_z, angle_x,
                                        angle_y, angle_z);
                if (inside == within) {
                    result = true;
                    selected[i] = 1;
                }
                if (selected[i]) {
                    break;
                }
            }
        }
    }
    return result;
}

bool units_filter_facing(bool at_most, int x, int y, int z, int limit,
                         unsigned char *selected)
{
    bool result = false;
    Vector direction;
    Vector forward;
    map_direction_get(&direction, x, y, z);
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            point_set(&forward, 0.0F, 0.0F, 1.0F);
            matrix_push(&units[i].matrices[0]);
            matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
            matrix_pop(1);
            int angle = vector_angle_units(&direction, &forward);
            if (at_most) {
                if (angle <= limit) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (angle >= limit) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_facing_listed(bool at_most, int offset, int index,
                                unsigned char *selected)
{
    bool result = false;
    const int *field =
        (const int *)(map_file_base() + index * CONDITION_RECORD_SIZE + offset);
    int x = *field++;
    int y = *field++;
    int z = *field++;
    int limit = *field;
    Vector direction;
    Vector forward;
    map_direction_get(&direction, x, y, z);
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            point_set(&forward, 0.0F, 0.0F, 1.0F);
            matrix_push(&units[i].matrices[0]);
            matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
            matrix_pop(1);
            int angle = vector_angle_units(&direction, &forward);
            if (at_most) {
                if (angle <= limit) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (angle >= limit) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_facing_unit(bool at_most, unsigned char family,
                              unsigned short kind, unsigned char number,
                              int limit, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (!selected[i]) {
            continue;
        }
        selected[i] = 0;
        for (int j = 0; j < UNITS; j++) {
            if (j == i || family != units[j].family || kind != units[j].kind) {
                continue;
            }
            if (number != CONDITION_ANY_NUMBER && number != units[j].number) {
                continue;
            }
            Vector toward;
            point_set(&toward, units[j].position[0] - units[i].position[0],
                      units[j].position[1] - units[i].position[1],
                      units[j].position[2] - units[i].position[2]);
            if (0.0F == toward.x && 0.0F == toward.y && 0.0F == toward.z) {
                result = true;
                selected[i] = 1;
                break;
            }
            vector_normalize(&toward, &toward);
            Vector forward;
            point_set(&forward, 0.0F, 0.0F, 1.0F);
            matrix_push(&units[i].matrices[0]);
            matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
            matrix_pop(1);
            int angle = vector_angle_units(&toward, &forward);
            if (at_most) {
                if (angle <= limit) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (angle >= limit) {
                result = true;
                selected[i] = 1;
            }
            if (selected[i]) {
                break;
            }
        }
    }
    return result;
}

bool units_filter_facing_point(unsigned char *selected, bool at_most, float x,
                               float y, float z, int limit)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            Vector point;
            point_set(&point, x, y, z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_transform_point(&matrix_current, &point.x, &point.x);
            matrix_pop(1);
            Vector toward;
            point_set(&toward, point.x - units[i].position[0],
                      point.y - units[i].position[1],
                      point.z - units[i].position[2]);
            if (0.0F == toward.x && 0.0F == toward.y && 0.0F == toward.z) {
                result = true;
                selected[i] = 1;
                continue;
            }
            vector_normalize(&toward, &toward);
            Vector forward;
            point_set(&forward, 0.0F, 0.0F, 1.0F);
            matrix_push(&units[i].matrices[0]);
            matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
            matrix_pop(1);
            int angle = vector_angle_units(&toward, &forward);
            if (at_most) {
                if (angle <= limit) {
                    result = true;
                    selected[i] = 1;
                }
            } else if (angle >= limit) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_volume(unsigned char *selected, unsigned char volume)
{
    bool result = false;
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (selected[0] && ngb::flash_step) {
        ngb::flash_step->in_volume(volume);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (volume == units[i].volume) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_room(unsigned char *selected, unsigned char room)
{
    bool result = false;
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (selected[0] && ngb::flash_step) {
        ngb::flash_step->in_room(room);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (room == units[i].room) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_hit_by_segment(float from_x, float from_y, float from_z,
                                 float to_x, float to_y, float to_z,
                                 float radius, unsigned char *selected)
{
    bool result = false;
#ifdef NGB_ARM64
    // the port's flash step crosses no place that an event watches
    if (selected[0] && ngb::flash_step) {
        const float line[] = {from_x, from_y, from_z, to_x, to_y, to_z, radius};
        ngb::flash_step->on_line(line);
    }
#endif
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            Vector from;
            point_set(&from, from_x, from_y, from_z);
            Vector to;
            point_set(&to, to_x, to_y, to_z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_transform_point(&matrix_current, &from.x, &from.x);
            matrix_transform_point(&matrix_current, &to.x, &to.x);
            matrix_pop(1);
            if (unit_marks_hit_by_segment(i, &units[i], CONTACT_LIST_PUSH,
                                          &from, &to, radius)) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_item_held(bool held, unsigned short item,
                            unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER &&
                character_infos[units[i].record].side == SIDE_PLAYER) {
                if (held) {
                    if (inventory_count(item) > 0) {
                        result = true;
                        selected[i] = 1;
                    }
                } else if (inventory_count(item) == 0) {
                    result = true;
                    selected[i] = 1;
                }
            }
        }
    }
    return result;
}

bool units_item_count_test(bool at_most, unsigned short item,
                           unsigned char count, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER &&
                character_infos[units[i].record].side == SIDE_PLAYER) {
                int stock = inventory_count(item);
                // @bug logic: a passing unit stays deselected. later tests in
                // the same group see no units, and neither do actions after the
                // last group
                if (!at_most) {
                    if (stock >= count) {
                        result = true;
                    }
                } else if (stock <= count) {
                    result = true;
                }
            }
        }
    }
    return result;
}

bool units_item_full_test(bool full, unsigned short item,
                          unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER &&
                character_infos[units[i].record].side == SIDE_PLAYER) {
                int stock = inventory_count(item);
                int limit = item_count_limit(item);
                // @bug logic: a unit that passes isn't flagged again, as in
                // units_item_count_test
                if (limit < ITEM_COUNT_UNLIMITED) {
                    if (full) {
                        if (stock >= limit) {
                            result = true;
                        }
                    } else if (stock < limit) {
                        result = true;
                    }
                } else {
                    result = !full;
                }
            }
        }
    }
    return result;
}

bool units_filter_paired(bool paired, unsigned char family, unsigned short kind,
                         unsigned char number, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            int found = 0;
            Unit *unit = &units[i];
            for (int j = 0; j < CONTACT_PAIRS; j++) {
                if (unit->contacts[0].pairs[j].used) {
                    Unit *other = &units[unit->contacts[0].pairs[j].other];
                    if (family == other->family && kind == other->kind &&
                        (number == CONDITION_ANY_NUMBER ||
                         other->number == number)) {
                        found = 1;
                    }
                }
            }
            if (paired == found) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_open_pressed(unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER &&
                unit_open_pressed(&units[i])) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}

bool units_filter_action_open(unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (!selected[i]) {
            continue;
        }
        selected[i] = 0;
        if (units[i].family != UNIT_CHARACTER) {
            continue;
        }
        int open = unit_action_open(&units[i]);
        open &= unit_enabled_at(i);
        if (!open) {
            continue;
        }
        if (i == 0) {
            if (!player_control) {
                open = 0;
            }
            for (int j = 0; j < UNITS; j++) {
                unsigned char family = units[j].family;
                if (family == UNIT_NO_FAMILY) {
                    continue;
                }
                if (family == UNIT_ITEM && item_unit_first_owner(j) == 0) {
                    unsigned short kind = units[j].kind;
                    // @hack redundant: the item_count check in item_for already
                    // rejects ITEM_NONE
                    Item *item = 0;
                    if (kind < ITEM_NONE) {
                        item = item_for(kind);
                    }
                    if (item && ITEM_CATEGORY_BLOCKS_PAUSE(item->category)) {
                        open = 0;
                    } else if (kind == ITEM_FU_SYURI &&
                               item_unavailable(ITEM_FU_SYURI) == 1) {
                        open = 0;
                    }
                }
                if (!open) {
                    break;
                }
            }
        }
        if (open) {
            result = true;
            selected[i] = 1;
        }
    }
    return result;
}

bool units_filter_mark_within(unsigned char within, unsigned char *selected)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            if (units[i].family == UNIT_CHARACTER &&
                within ==
                    unit_others_mark_within(&units[i], OTHERS_MARK_RADIUS)) {
                result = true;
                selected[i] = 1;
            }
        }
    }
    return result;
}
