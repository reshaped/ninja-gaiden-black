#include "camera/view.h"
#include "character/info.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "item/current.h"
#include "item/info.h"
#include "item/rule.h"
#include "item/script/script.h"
#include "item/state.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "sound/play.h"
#include "unit/unit.h"

void item_script_end(void)
{
    item_current_state->script = 0;
    item_current_state->loop_start = 0;
    item_current_state->wait = 0;
}

void direction_between(Vector *to, const Vector *a, const Vector *b)
{
    direction_between_inline(to, a, b);
}

int item_contact_is_target(UnitContacts *contacts, int index, int kind)
{
    int result = 0;
    switch (kind) {
    case ITEM_TARGET_STAGE_POINT:
        if (contacts->points[index].used == 1 &&
            item_may_meet_surface(
                item_current_unit->kind,
                SURFACE_MESH_KIND_OF(contacts->points[index].surface)) &&
            contacts->points[index].other == CONTACT_STAGE) {
            result = 1;
        }
        break;
    case ITEM_TARGET_UNIT_POINT:
        if (contacts->points[index].used == 1 &&
            item_may_meet_surface(
                item_current_unit->kind,
                SURFACE_MESH_KIND_OF(contacts->points[index].surface)) &&
            contacts->points[index].other != CONTACT_STAGE) {
            result = 1;
        }
        break;
    case ITEM_TARGET_CHARACTER:
        if (contacts->pairs[index].used == 1 &&
            units[contacts->pairs[index].other].family == UNIT_CHARACTER &&
            item_current_info->side !=
                character_infos[units[contacts->pairs[index].other].record]
                    .side) {
            result = 1;
        }
        break;
    case ITEM_TARGET_ITEM:
        if (contacts->pairs[index].used == 1 &&
            units[contacts->pairs[index].other].family == UNIT_ITEM &&
            item_current_info->side !=
                item_infos[units[contacts->pairs[index].other].record].side &&
            item_units_may_pair(item_current_index,
                                contacts->pairs[index].other)) {
            result = 1;
        }
        break;
    }
    return result;
}

int item_nearest_offer(Vector *point, float *distance, int *last_key, int index,
                       int key)
{
    if (key != *last_key) {
        *last_key = key;
        *point = units[index].positions[0];
        *distance = vector_distance(point, &item_current_unit->positions[2]);
        return 1;
    }
    Vector offered = units[index].positions[0];
    float offered_distance =
        vector_distance(&offered, &item_current_unit->positions[2]);
    if (*distance > offered_distance) {
        *distance = offered_distance;
        *point = offered;
        return 1;
    }
    return 0;
}

#define AHEAD_DISTANCE 10.0F

void item_unit_ahead(Vector *direction, Vector *point)
{
    Vector ahead;
    matrix_push_base();
    matrix_load_at(&item_current_unit->matrices[0],
                   item_current_unit->position);
    matrix_current_point_ahead(&ahead, AHEAD_DISTANCE);
    // @hack redundant: nothing reads the 1 written to ahead.w, here or below
    ahead.w = 1.0F;
    vector_copy3(point, &ahead);
    direction_between_inline(&ahead, &ahead, &item_current_unit->positions[0]);
    vector_scale(&ahead, &ahead, item_current_state->speed);
    ahead.w = 1.0F;
    vector_copy3(direction, &ahead);
    matrix_pop(1);
}

void item_unit_sound_start(int sound)
{
    sound_start(sound, item_current_index, 0, &item_current_unit->positions[0]);
}

// item position relative to the camera's viewing direction
#define BEFORE_CAMERA_X -0.04F
#define BEFORE_CAMERA_Y -0.1F
#define BEFORE_CAMERA_Z 0.7F

void item_unit_place_before_camera(int index)
{
    Unit *unit = &units[index];
    matrix_push_base();
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    Vector direction;
    vector_subtract(&direction, &camera.target, &camera.position);
    direction.w = 1.0F;
    matrix_current_transform_direction_in_place(&direction.x);
    if (direction.x == 0.0F && direction.y == 0.0F && direction.z == 0.0F) {
        vector_set(&direction, 0.0F, 0.0F, 1.0F, 1.0F);
    }
    vector_normalize(&direction, &direction);
    direction.w = 1.0F;
    float tilt, turn;
    vector_turn_and_tilt(&forward, &direction, &tilt, &turn);
    matrix_translate(&camera.position.x);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_translate_xyz_in(BEFORE_CAMERA_X, BEFORE_CAMERA_Y, BEFORE_CAMERA_Z,
                            &matrix_current);
    floats3_copy(&unit->positions[0].x, &matrix_current.m[12]);
    // @hack redundant: all three rotations are zero
    matrix_rotate_z_radians(0.0F);
    matrix_rotate_y_radians(0.0F);
    matrix_rotate_x_radians(0.0F);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}
