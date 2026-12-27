// stick direction and item use inside event boxes

#include "character/query.h"
#include "event/conditions.h"
#include "item/inventory.h"
#include "map/file.h"
#include "map/frame.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

bool player_stick_test(bool at_most, int x, int y, int z, int limit)
{
    bool result = false;
    Vector direction;
    map_direction_get(&direction, x, y, z);
    Vector way;
    if (unit_stick_direction(&way, &units[0])) {
        int angle = vector_angle_units(&direction, &way);
        if (at_most) {
            if (angle <= limit) {
                result = true;
            }
        } else if (angle >= limit) {
            result = true;
        }
    }
    return result;
}

bool player_stick_listed_test(bool at_most, int offset, int index)
{
    const int *field =
        (const int *)(map_file_base() + index * CONDITION_RECORD_SIZE + offset);
    int x = *field++;
    int y = *field++;
    int z = *field++;
    int limit = *field;
    bool result = false;
    Vector direction;
    map_direction_get(&direction, x, y, z);
    Vector way;
    if (unit_stick_direction(&way, &units[0])) {
        int angle = vector_angle_units(&direction, &way);
        if (at_most) {
            if (angle <= limit) {
                result = true;
            }
        } else if (angle >= limit) {
            result = true;
        }
    }
    return result;
}

bool player_stick_toward_unit_test(bool at_most, unsigned char family,
                                   unsigned short kind, unsigned char number,
                                   int limit)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (i == 0 || family != units[i].family || kind != units[i].kind) {
            continue;
        }
        if (number != CONDITION_ANY_NUMBER && number != units[i].number) {
            continue;
        }
        Vector toward;
        point_set(&toward, units[i].position[0] - units[0].position[0],
                  units[i].position[1] - units[0].position[1],
                  units[i].position[2] - units[0].position[2]);
        if (0.0F == toward.x && 0.0F == toward.y && 0.0F == toward.z) {
            return true;
        }
        vector_normalize(&toward, &toward);
        Vector way;
        if (unit_stick_direction(&way, &units[0])) {
            int angle = vector_angle_units(&toward, &way);
            if (at_most) {
                if (angle <= limit) {
                    result = true;
                }
            } else if (angle >= limit) {
                result = true;
            }
        }
    }
    return result;
}

bool player_stick_toward_point_test(bool at_most, float x, float y, float z,
                                    int limit)
{
    bool result = false;
    Vector point;
    point_set(&point, x, y, z);
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_transform_point(&matrix_current, &point.x, &point.x);
    matrix_pop(1);
    Vector toward;
    point_set(&toward, point.x - units[0].position[0],
              point.y - units[0].position[1], point.z - units[0].position[2]);
    if (0.0F == toward.x && 0.0F == toward.y && 0.0F == toward.z) {
        return true;
    }
    vector_normalize(&toward, &toward);
    Vector way;
    if (unit_stick_direction(&way, &units[0])) {
        int angle = vector_angle_units(&toward, &way);
        if (at_most) {
            if (angle <= limit) {
                result = true;
            }
        } else if (angle >= limit) {
            result = true;
        }
    }
    return result;
}

bool player_box_item_spend(unsigned short item, float x, float y, float z,
                           float size_x, float size_y, float size_z,
                           float angle_x, float angle_y, float angle_z)
{
    bool result = false;
    Vector point;
    const float *from = units[0].position;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &point.x, from);
    matrix_pop(1);
    point_set(&point, point.x - x, point.y - y, point.z - z);
    bool within =
        box_holds(&point, size_x, size_y, size_z, angle_x, angle_y, angle_z);
    if (within && item == inventory_pending.item) {
        inventory_spend_pending();
        result = true;
    }
    return result;
}

bool player_box_facing_item_spend(unsigned short item, float x, float y,
                                  float z, float size_x, float size_y,
                                  float size_z, float angle_x, float angle_y,
                                  float angle_z, int turn_x, int turn_y,
                                  int turn_z, int limit)
{
    bool result = false;
    Vector point;
    const float *from = units[0].position;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &point.x, from);
    matrix_pop(1);
    point_set(&point, point.x - x, point.y - y, point.z - z);
    bool within =
        box_holds(&point, size_x, size_y, size_z, angle_x, angle_y, angle_z);
    if (within == true) {
        Vector direction;
        map_direction_get(&direction, turn_x, turn_y, turn_z);
        Vector forward;
        point_set(&forward, 0.0F, 0.0F, 1.0F);
        matrix_push(&units[0].matrices[0]);
        matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
        matrix_pop(1);
        if (vector_angle_units(&direction, &forward) > limit) {
            within = false;
        }
    }
    if (within && item == inventory_pending.item) {
        inventory_spend_pending();
        result = true;
    }
    return result;
}

bool player_unit_box_facing_item_spend(
    unsigned short item, unsigned char family, unsigned short kind,
    unsigned char number, float x, float y, float z, float size_x, float size_y,
    float size_z, float angle_x, float angle_y, float angle_z, int turn_x,
    int turn_y, int turn_z, int limit)
{
    bool result = false;
    int i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family == family && units[i].kind == kind &&
            units[i].number == number) {
            break;
        }
    }
    if (i >= UNITS) {
        return false;
    }
    Vector point;
    const float *from = units[0].position;
    matrix_push_base();
    matrix_translate(units[i].position);
    matrix_multiply(&units[i].matrices[0]);
    matrix_invert_rigid();
    matrix_transform_point(&matrix_current, &point.x, from);
    matrix_pop(1);
    point_set(&point, point.x - x, point.y - y, point.z - z);
    bool within =
        box_holds(&point, size_x, size_y, size_z, angle_x, angle_y, angle_z);
    if (within == true) {
        Vector direction;
        map_direction_get(&direction, turn_x, turn_y, turn_z);
        Vector forward;
        point_set(&forward, 0.0F, 0.0F, 1.0F);
        matrix_push(&units[0].matrices[0]);
        matrix_transform_direction(&matrix_current, &forward.x, &forward.x);
        matrix_pop(1);
        if (vector_angle_units(&direction, &forward) > limit) {
            within = false;
        }
    }
    if (within && item == inventory_pending.item) {
        inventory_spend_pending();
        result = true;
    }
    return result;
}
