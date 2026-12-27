// the draws of EFFECT_HYOGA and EFFECT_HYOGA_PIECES

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

// the first of four meshes EFFECT_HYOGA_PIECES stands at its unit's parts
#define EFFECT_HYOGA_PIECES_FIRST_PART_MESH 0x11

void effect_hyoga_lower_draw(Effect *effect);
void effect_hyoga_level_3_draw(Effect *effect);
void effect_hyoga_pieces_lower_draw(Effect *effect);
void effect_hyoga_pieces_level_3_draw(Effect *effect);

// @hack spelling: this expands matrix_scale_by and reads z through a reference.
// one call does the same scaling
static inline void matrix_current_scale_columns(const Vector *factor)
{
    float *column = matrix_current.m;
    for (int i = 0; i < 3; i++, column++) {
        column[0] *= factor->x;
        column[4] *= factor->y;
        const float &factor_z = factor->z;
        column[8] *= factor_z;
    }
}

// @hack redundant: nothing reads the 14 ints beside this matrix_scale_by call.
// the call can stand alone
static inline void matrix_scale_by_unread_ints(const Vector *scale)
{
    const float *factor = &scale->x;
    int unread[14] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    matrix_scale_by(factor);
}

static inline float turned_back_by_negative(float x, float other,
                                            float negative, float c)
{
    float scaled = other * c;
    return scaled + x * negative;
}

static inline float rotated_component(float value, float weight, float other,
                                      float other_weight)
{
    float scaled = value * weight;
    return scaled + other * other_weight;
}

// the ring of mesh 0x56 that EFFECT_HYOGA draws at level 3
EffectRing effect_hyoga_ring = {
#include "effect/draw/9e_9f/effect_hyoga_ring.inc"
};

void effect_hyoga_draw(Effect *effect)
{
    if (effect->level == 3) {
        effect_hyoga_level_3_draw(effect);
    } else {
        effect_hyoga_lower_draw(effect);
    }
}

// meshes 3 to 5, 8 and 9 stand along rest_normal. meshes 0 to 2 turn about y to
// face the camera, and 6 and 7 spin about y. orbit.z, the turn from each of
// meshes 0 to 2 to the next, stays 0, so the three stand in one place
void effect_hyoga_lower_draw(Effect *effect)
{
    short meshes[20] = {0,    1,    2,    3,    4,    5,    6,
                        7,    9,    0xa,  0xb,  0xc,  0x11, 0x12,
                        0x13, 0x14, 0x15, 0x16, 0x17, 0x18};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector axis;
    vector_cross(&axis, &axis_y, &effect->hyoga.rest_normal);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    matrix_move(&effect->position.x);
    // @hack spelling: expand matrix_rotate_axis_angle_in_inline with extra
    // parentheses around the cast
    float s, c;
    sin_cos(((float)vector_angle_units(&axis_y, &effect->hyoga.rest_normal)) *
                ANGLE_TO_RADIANS,
            &s, &c);
    matrix_rotate_axis_in(&matrix_current, &axis.x, s, c);
    __declspec(align(16)) Matrix upright;
    matrix_current_get(&upright);
    float wide =
        ((effect->hyoga.facing_scale.x + effect->hyoga.orbit.x) * 0.65F);
    matrix_scale(wide, effect->hyoga.facing_scale.y * 0.75F, wide);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->hyoga.rest_normal, 0.05F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] = matrix.m[14] + axis.z;
    mesh_queue(effect->model, 0, 8, &matrix, effect->hyoga.facing_scale.w,
               DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix turned;
    matrix_base_get(&turned);
    matrix_copy_rotation(turned.m, effect->other->matrices[0].m);
    matrix_rotate_y_radians_in(&turned, effect->hyoga.orbit.y);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->hyoga.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
    }
    matrix_scale_by(&effect->hyoga.facing_scale.x);
    matrix_current_get(&matrix);
    // @bug memory: here and below, the draw reads states through the
    // node untested. model_node_find returns null for a model with no
    // node of the mesh
    mesh_queue(effect->model, model_node_find(effect->model, 0)->states, 0,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&facing);
    matrix_rotate_y_radians_in(&turned, effect->hyoga.orbit.z);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->hyoga.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
    }
    matrix_scale_by(&effect->hyoga.facing_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, model_node_find(effect->model, 1)->states, 1,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&facing);
    matrix_rotate_y_radians_in(&turned, effect->hyoga.orbit.z);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->hyoga.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
    }
    matrix_scale_by(&effect->hyoga.facing_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, model_node_find(effect->model, 2)->states, 2,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&upright);
    matrix_scale_by_unread_ints(&effect->hyoga.upright_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, model_node_find(effect->model, 4)->states, 4,
               &matrix, effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&upright);
    matrix_scale_by_unread_ints(&effect->hyoga.upright_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, model_node_find(effect->model, 5)->states, 5,
               &matrix, effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&upright);
    matrix_scale_by_unread_ints(&effect->hyoga.upright_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, model_node_find(effect->model, 3)->states, 3,
               &matrix, effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&upright);
    matrix_rotate_y_radians(effect->hyoga.ground_turn);
    matrix_scale_by(&effect->hyoga.ground_scale.x);
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->hyoga.rest_normal, 0.1F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] += axis.z;
    mesh_queue(effect->model, model_node_find(effect->model, 9)->states, 9,
               &matrix, effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_rotate_y_radians(effect->hyoga.first_spin);
    matrix_move(&effect->position.x);
    // @hack spelling: access spin_scale through a second pointer, expand
    // matrix_scale_by for mesh 7 and look up each node in a separate block
    Vector *spin_scale = &effect->hyoga.spin_scale;
    matrix_scale_by(&spin_scale->x);
    matrix_current_get(&matrix);
    {
        ModelNode *node = model_node_find(effect->model, 6);
        mesh_queue(effect->model, node->states, 6, &matrix, spin_scale->w,
                   DRAW_GROUP_FRAME);
    }
    matrix_load_base();
    matrix_rotate_y_radians(effect->hyoga.second_spin);
    matrix_move(&effect->position.x);
    float *m = matrix_current.m;
    for (int i = 0; i < 3; i++, m++) {
        m[0] *= spin_scale->x;
        m[4] = (m[4] * spin_scale->y);
        m[8] *= effect->hyoga.spin_scale.z;
    }
    matrix_current_get(&matrix);
    {
        ModelNode *node = model_node_find(effect->model, 7);
        mesh_queue(effect->model, node->states, 7, &matrix, spin_scale->w,
                   DRAW_GROUP_FRAME);
    }
}

// meshes 8, 9 and 0 to 2 stand as effect_hyoga_lower_draw stands them. the
// others are level 3's own, at the effect's point, with a ring of mesh 0x56
// turning about it
void effect_hyoga_level_3_draw(Effect *effect)
{
    // @hack redundant: 16 ints nothing reads
    int unread[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    short meshes[28] = {0,    1,    2,    3,    4,    5,    6,
                        7,    9,    0xa,  0xb,  0xc,  0x11, 0x12,
                        0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
                        0x57, 0x58, 0x1b, 0x1c, 0x1d, 0x59, 0x5a};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector axis;
    vector_cross(&axis, &axis_y, &effect->hyoga.rest_normal);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    matrix_move(&effect->position.x);
    // @hack spelling: matrix_rotate_axis_angle_in_inline written out, as in
    // effect_hyoga_lower_draw
    float s, c;
    sin_cos(((float)vector_angle_units(&axis_y, &effect->hyoga.rest_normal)) *
                ANGLE_TO_RADIANS,
            &s, &c);
    matrix_rotate_axis_in(&matrix_current, &axis.x, s, c);
    __declspec(align(16)) Matrix upright;
    matrix_current_get(&upright);
    float wide =
        ((effect->hyoga.facing_scale.x + effect->hyoga.orbit.x) * 0.65F);
    matrix_scale(wide, effect->hyoga.facing_scale.y * 0.75F, wide);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->hyoga.rest_normal, 0.05F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] += axis.z;
    mesh_queue(effect->model, 0, 8, &matrix, effect->hyoga.facing_scale.w,
               DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix turned;
    matrix_base_get(&turned);
    matrix_copy_rotation(turned.m, effect->other->matrices[0].m);
    matrix_rotate_y_radians_in(&turned, effect->hyoga.orbit.y);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->hyoga.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
        matrix_scale_by_unread_ints(&effect->hyoga.facing_scale);
        matrix_current_get(&matrix);
    }
    // @bug memory: the nodes of meshes 0 to 2, 9, 0x19 and 0x56 are read
    // untested, as in effect_hyoga_lower_draw
    mesh_queue(effect->model, model_node_find(effect->model, 0)->states, 0,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, model_node_find(effect->model, 1)->states, 1,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, model_node_find(effect->model, 2)->states, 2,
               &matrix, effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&upright);
    matrix_rotate_y_radians(effect->hyoga.ground_turn);
    matrix_scale_by_unread_ints(&effect->hyoga.ground_scale);
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->hyoga.rest_normal, 0.1F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] += axis.z;
    mesh_queue(effect->model, model_node_find(effect->model, 9)->states, 9,
               &matrix, effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    // @hack redundant: the level in the low byte already satisfies the variant
    // test
    if (effect->variant >= 3 && effect->age < effect->hyoga_words.burst_age) {
        matrix_load_base();
        matrix_move(&effect->position.x);
        Vector *mesh_scale = &effect->hyoga.rising_scale;
        matrix_scale_by(&mesh_scale->x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, model_node_find(effect->model, 0x19)->states,
                   0x19, &matrix, mesh_scale->w, DRAW_GROUP_FRAME);
    }
    ModelNode *node = model_node_find(effect->model, 0x1b);
    if (node) {
        matrix_load(&facing);
        matrix_scale_by_unread_ints(&effect->hyoga.facing_scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x1b, &matrix,
                   effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x1d);
    if (node) {
        matrix_load(&facing);
        matrix_scale(effect->hyoga.facing_scale.x * 1.45F,
                     effect->hyoga.facing_scale.y * 0.4F,
                     effect->hyoga.facing_scale.z * 1.45F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x1d, &matrix,
                   effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x57);
    if (node) {
        matrix_load(&facing);
        matrix_scale(effect->hyoga.facing_scale.x, 1.4F,
                     effect->hyoga.facing_scale.z);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x57, &matrix,
                   effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x58);
    if (node) {
        matrix_load(&facing);
        matrix_scale(effect->hyoga.facing_scale.x, 1.4F,
                     effect->hyoga.facing_scale.z);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x58, &matrix,
                   effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x59);
    if (node) {
        matrix_load(&upright);
        matrix_scale_by_unread_ints(&effect->hyoga.upright_scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x59, &matrix,
                   effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x5a);
    if (node) {
        matrix_load(&upright);
        matrix_current_scale_columns(&effect->hyoga.upright_scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x5a, &matrix,
                   effect->hyoga.upright_scale.w, DRAW_GROUP_FRAME);
    }
    // each copy of the ring turns about its own y by camera.angle_y. it
    // also turns about its own y with the age, as fast as the ring turns
    // about the point
    //
    // @hack spelling: the ring sits in a block it does not need. its offset is
    // copied into x, y and z and added through a pointer, not straight to the
    // current matrix elements
    {
        matrix_load_base();
        matrix_rotate_y_radians(effect->age *
                                (1.0F / effect_hyoga_ring.period) *
                                HALF_TURN_RADIANS);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect_hyoga_ring.scale, 1.0F, effect_hyoga_ring.scale);
        {
            float x = effect_hyoga_ring.x;
            float y = effect_hyoga_ring.y;
            float z = effect_hyoga_ring.z;
            float *m = matrix_current.m;
            m[12] += x;
            m[13] += y;
            m[14] += z;
        }
        __declspec(align(16)) Matrix ring;
        matrix_current_get(&ring);
        for (int i = 0; i < effect_hyoga_ring.count; i++) {
            matrix_load_base();
            matrix_move(&effect->position.x);
            matrix_rotate_y_radians(i * TURN_RADIANS / effect_hyoga_ring.count +
                                    effect->age *
                                        (1.0F / effect_hyoga_ring.period) *
                                        HALF_TURN_RADIANS);
            matrix_rotate_x_radians(effect_hyoga_ring.tilt *
                                    DEGREES_TO_RADIANS);
            matrix_product(&matrix_current, &ring, &matrix_current);
            matrix_current_get(&matrix);
            node = model_node_find(effect->model, 0x56);
            mesh_queue(effect->model, node->states, 0x56, &matrix,
                       effect->hyoga.facing_scale.w, DRAW_GROUP_FRAME);
        }
    }
}

void effect_hyoga_pieces_draw(Effect *effect)
{
    // @bug logic: the level is read from Effect.level, which
    // EFFECT_HYOGA_PIECES's start leaves 0. the start keeps the level, 1 to 3,
    // in variant, so effect_hyoga_pieces_level_3_draw never runs
    if (effect->level == 3) {
        effect_hyoga_pieces_level_3_draw(effect);
    } else {
        effect_hyoga_pieces_lower_draw(effect);
    }
}

// mesh 0x10 faces the camera at two points along each piece's z axis,
// first_share and second_share of the piece's length out
void effect_hyoga_pieces_lower_draw(Effect *effect)
{
    float lengths[4] = {0.397F, 0.641F, 0.666F, 0.568F};
    short meshes[7] = {0xa, 0xb, 0xc, 0x11, 0x12, 0x13, 0x14};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    int count = float_to_int(effect->hyoga_pieces.placement_count);
    // @hack redundant: pad_4 truncated and never read, here and at level 3
    int unread = float_to_int(effect->hyoga_pieces.pad_4);
    Vector *placement = effect->hyoga_pieces.placements;
    __declspec(align(16)) Matrix matrix;
    for (int i = 0; i < count; i++, placement++) {
        // @hack spelling: matrix_move can replace the copy into x, y and z and
        // the add to the base. the code writes out the z and x turns that
        // matrix_rotate_z_radians and matrix_rotate_x_radians provide.
        // matrix_current_point_ahead can replace the axis_z scaling for each
        // point along z
        //
        // @hack type: the part index and the pick narrow to shorts although
        // ints are enough
        Vector *point =
            &effect->unit->points[(short)float_to_int(placement->y)];
        float x = point->x;
        float y = point->y;
        float z = point->z;
        short pick = (short)float_to_int(placement->x);
        short mesh = pick + EFFECT_HYOGA_PIECES_FIRST_PART_MESH;
        matrix_load_base();
        matrix_current.m[12] += x;
        matrix_current.m[13] += y;
        matrix_current.m[14] += z;
        {
            float s, c;
            sin_cos_single(placement->z, &s, &c);
            float *row = &matrix_current.m[MATRIX_ROW_X];
            float *other = &matrix_current.m[MATRIX_ROW_Y];
            float row_x = row[0];
            float row_y = row[1];
            float row_z = row[2];
            row[0] = (row_x * c) + (other[0] * s);
            row[1] = (row_y * c) + (other[1] * s);
            row[2] = (row_z * c) + (other[2] * s);
            s = -s;
            other[0] = row_x * s + other[0] * c;
            other[1] = row_y * s + other[1] * c;
            other[2] = row_z * s + other[2] * c;
        }
        {
            float s, c;
            sin_cos_single(placement->w, &s, &c);
            float *row = &matrix_current.m[MATRIX_ROW_Y];
            float *other = &matrix_current.m[MATRIX_ROW_Z];
            float row_x = row[0];
            float row_y = row[1];
            float row_z = row[2];
            row[0] = row_x * c + other[0] * s;
            row[1] = row_y * c + other[1] * s;
            row[2] = row_z * c + other[2] * s;
            s = -s;
            float rotated[3];
            rotated[0] = row_x * s + other[0] * c;
            rotated[1] = row_y * s + other[1] * c;
            rotated[2] = row_z * s + other[2] * c;
            other[0] = rotated[0];
            other[1] = rotated[1];
            other[2] = rotated[2];
        }
        float length = lengths[pick] * effect->hyoga_pieces.first_share;
        Vector offset;
        vector_scale(&offset, &axis_z, length);
        Vector point_1;
        matrix_current_transform_point(&point_1.x, &offset.x);
        length = lengths[pick] * effect->hyoga_pieces.second_share;
        vector_scale(&offset, &axis_z, length);
        Vector point_2;
        matrix_current_transform_point(&point_2.x, &offset.x);
        matrix_current_get(&matrix);
        // @bug memory: the node is read untested. for a model with no node of
        // the mesh, model_node_find_inline returns null, and the draw reads
        // states through it
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, mesh)->states, mesh,
                   &matrix, 1.0F, DRAW_GROUP_FRAME);

        // @hack spelling: the first mesh turns by angle_radians and the second
        // mesh's turns are written out, instead of calling
        // matrix_rotate_y(turn) and matrix_rotate_x(tilt). each point is added
        // to the current matrix elements by hand, not by matrix_move
        matrix_load_base();
        matrix_rotate_y_radians(angle_radians(turn));
        matrix_rotate_x_radians(angle_radians(tilt));
        matrix_current.m[12] += point_1.x;
        matrix_current.m[13] += point_1.y;
        matrix_current.m[14] += point_1.z;
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x10, &matrix, effect->fade * 0.6F,
                   DRAW_GROUP_FRAME);

        matrix_load_base();
        {
            float s, c;
            sin_cos_single(angle_radians(turn), &s, &c);
            rows_rotate(&matrix_current.m[MATRIX_ROW_Z],
                        &matrix_current.m[MATRIX_ROW_X], s, c);
        }
        {
            float s, c;
            sin_cos_single(angle_radians(tilt), &s, &c);
            float negative = -s;
            float *row = &matrix_current.m[MATRIX_ROW_Y];
            float *other = &matrix_current.m[MATRIX_ROW_Z];
            float row_x = row[0];
            float row_y = row[1];
            float row_z = row[2];
            row[0] = row_x * c + other[0] * s;
            row[1] = row_y * c + other[1] * s;
            row[2] = row_z * c + other[2] * s;
            other[0] = turned_back_by_negative(row_x, other[0], negative, c);
            other[1] = turned_back_by_negative(row_y, other[1], negative, c);
            other[2] = turned_back_by_negative(row_z, other[2], negative, c);
        }
        matrix_current.m[12] += point_2.x;
        matrix_current.m[13] += point_2.y;
        matrix_current.m[14] += point_2.z;
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x10, &matrix, effect->fade * 0.6F,
                   DRAW_GROUP_FRAME);
    }
}

// draw the lower-level Hyoga meshes and add mesh 0xa at each part transform
void effect_hyoga_pieces_level_3_draw(Effect *effect)
{
    float lengths[4] = {0.397F, 0.641F, 0.666F, 0.568F};
    short meshes[7] = {0xa, 0xb, 0xc, 0x11, 0x12, 0x13, 0x14};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    int count = float_to_int(effect->hyoga_pieces.placement_count);
    int unread = float_to_int(effect->hyoga_pieces.pad_4);
    Vector *placement = effect->hyoga_pieces.placements;
    __declspec(align(16)) Matrix matrix;
    for (int j = 0; j < count; j++, placement++) {
        // @hack spelling: the offset expands matrix_move. rows_rotate applies
        // the z and x rotations. scaling axis_z for each point repeats
        // matrix_current_point_ahead
        short part = float_to_int(placement->y);
        Vector *point = &effect->unit->points[part];
        float x = point->x;
        float y = point->y;
        float z = point->z;
        short pick = float_to_int(placement->x);
        short mesh = pick + EFFECT_HYOGA_PIECES_FIRST_PART_MESH;
        matrix_load_base();
        matrix_current.m[12] += x;
        matrix_current.m[13] += y;
        matrix_current.m[14] += z;
        float s, c;
        sin_cos_single(placement->z, &s, &c);
        rows_rotate(&matrix_current.m[MATRIX_ROW_X],
                    &matrix_current.m[MATRIX_ROW_Y], s, c);
        sin_cos_single(placement->w, &s, &c);
        rows_rotate(&matrix_current.m[MATRIX_ROW_Y],
                    &matrix_current.m[MATRIX_ROW_Z], s, c);
        Vector offset;
        vector_scale(&offset, &axis_z,
                     effect->hyoga_pieces.first_share * lengths[pick]);
        Vector point_1;
        matrix_current_transform_point(&point_1.x, &offset.x);
        vector_scale(&offset, &axis_z,
                     effect->hyoga_pieces.second_share * lengths[pick]);
        Vector point_2;
        matrix_current_transform_point(&point_2.x, &offset.x);
        matrix_current_get(&matrix);
        // @bug memory: the mesh's node is read untested, as in
        // effect_hyoga_pieces_lower_draw
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, mesh)->states, mesh,
                   &matrix, 1.0F, DRAW_GROUP_FRAME);
        matrix_load_base();
        sin_cos_single(angle_radians(turn), &s, &c);
        rows_rotate_compound(&matrix_current.m[MATRIX_ROW_Z],
                             &matrix_current.m[MATRIX_ROW_X], s, c);
        {
            float sine, cosine;
            sin_cos_single(angle_radians(tilt), &sine, &cosine);
            float *row = &matrix_current.m[MATRIX_ROW_Y];
            float *other = &matrix_current.m[MATRIX_ROW_Z];
            float row_x = row[0];
            float row_y = row[1];
            float row_z = row[2];
            row[0] = rotated_component(row_x, cosine, other[0], sine);
            row[1] = rotated_component(row_y, cosine, other[1], sine);
            row[2] = rotated_component(row_z, cosine, other[2], sine);
            float negative = -sine;
            other[0] = rotated_component(other[0], cosine, row_x, negative);
            other[1] = rotated_component(other[1], cosine, row_y, negative);
            other[2] = rotated_component(other[2], cosine, row_z, negative);
        }
        matrix_move(&point_1.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x10, &matrix, effect->fade * 0.6F,
                   DRAW_GROUP_FRAME);
        matrix_load_base();
        sin_cos_single(angle_radians(turn), &s, &c);
        rows_rotate_compound(&matrix_current.m[MATRIX_ROW_Z],
                             &matrix_current.m[MATRIX_ROW_X], s, c);
        {
            float sine, cosine;
            sin_cos_single(angle_radians(tilt), &sine, &cosine);
            float *row = &matrix_current.m[MATRIX_ROW_Y];
            float *other = &matrix_current.m[MATRIX_ROW_Z];
            float row_x = row[0];
            float row_y = row[1];
            float row_z = row[2];
            row[0] = rotated_component(other[0], sine, row_x, cosine);
            row[1] = rotated_component(other[1], sine, row_y, cosine);
            row[2] = rotated_component(other[2], sine, row_z, cosine);
            float negative = -sine;
            other[0] = rotated_component(other[0], cosine, row_x, negative);
            other[1] = rotated_component(other[1], cosine, row_y, negative);
            other[2] = rotated_component(other[2], cosine, row_z, negative);
        }
        matrix_move(&point_2.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x10, &matrix, effect->fade * 0.6F,
                   DRAW_GROUP_FRAME);
    }
    int parts = model_file_info(effect->unit->model->file)->part_count;
    for (int k = 0; k < parts; k++) {
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + k],
                       &matrix_current);
        float s, c;
        angle_sin_cos(ANGLE_QUARTER_TURN, &s, &c);
        rows_rotate(&matrix_current.m[MATRIX_ROW_Y],
                    &matrix_current.m[MATRIX_ROW_Z], s, c);
        matrix_scale(3.0F, 3.0F, 3.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0xa, &matrix, 1.0F, DRAW_GROUP_FRAME);
    }
}
