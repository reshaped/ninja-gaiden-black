#include "item/aim.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "unit/unit.h"
#include "item/aim/values.inc"

#define RADIUS_SHARE 0.9F

// aim at 90% of the radius toward target. a target exactly at the centre
// produces the world origin
void point_toward(Vector *out, const Vector *target, const Vector *centre,
                  float radius);

// zero disables part aiming. no code writes this flag
int unit_part_aim_enabled = UNIT_PART_AIM_ENABLED_INITIAL;

void matrix_from_angles(Matrix *to, const int *angles)
{
    matrix_push_base();
    matrix_rotate_z(angles[2]);
    matrix_rotate_y(angles[1]);
    matrix_rotate_x(angles[0]);
    matrix_current_get(to);
    matrix_pop(1);
}

void matrix_point_angles(float *angles, float *position, const float *point,
                         const Matrix *matrix)
{
    Vector local;
    Vector forward;
    matrix_push_base();
    floats3_copy(&local.x, point);
    if (local.x == 0.0F && local.y == 0.0F && local.z == 0.0F) {
        point_set(&local, 0.0F, 0.0F, 1.0F);
    }
    point_set(&forward, 0.0F, 0.0F, 1.0F);
    matrix_load_at(matrix, position);
    matrix_invert_rigid();
    matrix_current_transform_point_in_place(&local.x);
    // @hack redundant: forward already has unit length
    vector_normalize(&forward, &forward);
    // @hack redundant: neither w component is read after normalization
    forward.w = 1.0F;
    vector_normalize(&local, &local);
    local.w = 1.0F;
    vector_turn_and_tilt(&forward, &local, &angles[0], &angles[1]);
    matrix_pop(1);
}

int unit_part_aim_point(Vector *point, Unit *unit, int part)
{
    Vector centre;
    if (!unit_part_aim_enabled) {
        return 0;
    }
    PartReach *shape = unit_part_shape(unit, part);
    if (!shape) {
        return -1;
    }
    matrix_push_base();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    switch (shape->kind) {
    case PART_REACH_BOX:
    case PART_REACH_ROUNDED_BOX:
    case PART_REACH_2:
    case PART_REACH_4:
        matrix_pop(1);
        return 0;
    case PART_REACH_CAPSULE: {
        AxisCapsule capsule = *(AxisCapsule *)shape;
        float axis = capsule.axis;
        if (axis < AXIS_X) {
            axis = AXIS_X;
        } else if (axis > AXIS_Z) {
            axis = AXIS_Z;
        }
        Vector low;
        Vector high;
        switch ((int)axis) {
        case AXIS_X:
            low.x = capsule.low;
            low.y = capsule.centre_b;
            low.z = capsule.centre_a;
            high.x = capsule.high;
            high.y = capsule.centre_b;
            high.z = capsule.centre_a;
            break;
        case AXIS_Y:
            low.x = capsule.centre_a;
            low.y = capsule.low;
            low.z = capsule.centre_b;
            high.x = capsule.centre_a;
            high.y = capsule.high;
            high.z = capsule.centre_b;
            break;
        default:
            low.x = capsule.centre_a;
            low.y = capsule.centre_b;
            low.z = capsule.low;
            high.x = capsule.centre_a;
            high.y = capsule.centre_b;
            high.z = capsule.high;
            break;
        }
        matrix_translate_xyz(low.x, low.y, low.z);
        floats3_copy(&centre.x, &matrix_current.m[12]);
        matrix_translate_xyz(high.x, high.y, high.z);
        Vector end;
        floats3_copy(&end.x, &matrix_current.m[12]);
        Vector along;
        vector_subtract(&along, &end, &centre);
        Vector drawn;
        // @bug logic: the translations add, so end lands at low + high.
        // segment_distance then receives a direction as its endpoint.
        // point_toward overwrites the result, making the high end irrelevant
        segment_distance(point, &drawn, &centre, &along);
        point_toward(&drawn, point, &centre, shape->radius);
        vector_copy3(point, &drawn);
        break;
    }
    case PART_REACH_SPHERE: {
        matrix_translate_xyz(shape->x, shape->y, shape->z);
        floats3_copy(&centre.x, &matrix_current.m[12]);
        Vector drawn;
        point_toward(&drawn, point, &centre, shape->radius);
        vector_copy3(point, &drawn);
        break;
    }
    }
    matrix_pop(1);
    return 0;
}

void point_toward(Vector *out, const Vector *target, const Vector *centre,
                  float radius)
{
    vector_subtract(out, target, centre);
    // @bug logic: at the centre, the zero direction becomes a world position
    if (out->x != 0.0F || out->y != 0.0F || out->z != 0.0F) {
        vector_normalize(out, out);
        vector_scale(out, out, radius * RADIUS_SHARE);
        vector_add(out, out, centre);
    }
}

PartReach *unit_part_shape(Unit *unit, int part)
{
    PartReach *shape = 0;
    // @bug memory: a missing model or ModelFileInfo causes a null read
    ModelFileInfo *info = model_file_info(unit->model->file);
    if (info->section_kinds[MODEL_SECTION_SHAPES]) {
        ModelNode *node = unit->part_nodes[part];
        if ((part >= unit->part_count || unit->part_used[part]) && node &&
            node->shown) {
            shape = (PartReach *)model_file_shape(unit->model->file,
                                                  node->mesh_index);
        }
    }
    return shape;
}
