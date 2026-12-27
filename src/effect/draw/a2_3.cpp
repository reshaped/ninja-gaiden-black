// the draw of EFFECT_SPARK's variant 3

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/graphics.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

#define MATRIX_CURRENT_MOVE_STEPPED(cursor, position)                          \
    do {                                                                       \
        (cursor) = matrix_current.m;                                           \
        (cursor)[12] += (position).x;                                          \
        const float y = (position).y;                                          \
        (cursor)++;                                                            \
        (cursor)[12] += y;                                                     \
        (cursor)++;                                                            \
        (cursor)[12] += (position).z;                                          \
    } while (0)

// the ring of mesh 0x4c that variant 3 draws
EffectRing effect_spark_ring = {
#include "effect/draw/a2_3/effect_spark_ring.inc"
};

// at level 3 the pieces follow the player. mesh 0x51 tracks the projected
// effect position on screen
void effect_spark_level_3_draw(Effect *effect)
{
    short meshes[7] = {0x4d, 0x4e, 0x1c, 0x1d, 0x1e, 0x4f, 0x50};
    float alpha;
    // @hack redundant: size set to 0, which nothing reads
    float size = 0.0F;
    int j;
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    for (j = 0; j < EFFECT_SPARK_PIECES; j++) {
        // @hack type: narrow each mesh index to short for the node lookup
        ModelNode *node = model_node_find_inline(effect->model, (short)j);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector to;
    int tilt;
    int turn;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector axis;
    vector_cross_inline(&axis, &axis_y, &effect->spark.rest_normal);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    // @hack redundant: a block that never runs takes the address of point_cos.
    // the declaration of point_cos sits here for that block, though it could
    // move to the first assignment below
    float point_cos;
    if (false) {
        float *unread[4] = {0, 0, 0, &point_cos};
    }
    float *cursor;
    matrix_rotate_y(turn);
    MATRIX_CURRENT_MOVE_STEPPED(cursor, effect->position);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    matrix_load_base();
    MATRIX_CURRENT_MOVE_STEPPED(cursor, effect->position);
    float s, c;
    angle_sin_cos(vector_angle_units(&axis_y, &effect->spark.rest_normal), &s,
                  &c);
    matrix_rotate_axis_in(&matrix_current, &axis.x, s, c);
    __declspec(align(16)) Matrix upright;
    matrix_current_get(&upright);
    __declspec(align(16)) Matrix matrix;
    if (effect->spark_words.shown) {
        alpha = effect->vectors[1].z * (random_fraction() * 0.25F + 0.75F);
        size = effect->vectors[1].y;
        matrix_load(&upright);
        matrix_scale(size, size, size);
        matrix_current_get(&matrix);
        vector_scale(&axis, &effect->spark.rest_normal, -0.1F);
        floats3_add(&matrix.m[12], &matrix.m[12], &axis.x);
        mesh_queue(effect->model, 0, 0x19, &matrix, alpha * 0.4F,
                   DRAW_GROUP_FRAME);

        // each copy of the ring turns about its own y by camera.angle_y. it
        // also turns about its own y with the age, as fast as the ring turns
        // about the point
        //
        // @hack spelling: the ring sits in a block it does not need. its offset
        // is added through cursor, not by matrix_move(&effect_spark_ring.x)
        {
            matrix_load_base();
            matrix_rotate_y_radians(effect->age *
                                    (1.0F / effect_spark_ring.period) *
                                    HALF_TURN_RADIANS);
            matrix_rotate_y(camera.angle_y);
            matrix_scale(effect_spark_ring.scale, 1.0F,
                         effect_spark_ring.scale);
            cursor = matrix_current.m;
            cursor[12] += effect_spark_ring.x;
            cursor++;
            cursor[12] += effect_spark_ring.y;
            cursor++;
            cursor[12] += effect_spark_ring.z;
            __declspec(align(16)) Matrix ring;
            matrix_current_get(&ring);
            for (int i = 0; i < effect_spark_ring.count; i++) {
                matrix_load_base();
                MATRIX_CURRENT_MOVE_STEPPED(cursor, effect->position);
                matrix_rotate_y_radians(
                    i * TURN_RADIANS / effect_spark_ring.count +
                    effect->age * (1.0F / effect_spark_ring.period) *
                        HALF_TURN_RADIANS);
                matrix_rotate_x_radians(effect_spark_ring.tilt *
                                        DEGREES_TO_RADIANS);
                matrix_product(&matrix_current, &ring, &matrix_current);
                matrix_current_get(&matrix);
                // @bug memory: here and below, the draw does not test the nodes
                // of meshes 0x4c, 0x51 and the pieces before reading states
                // through them. model_node_find_inline returns null for a model
                // with no node of the mesh
                mesh_queue(effect->model,
                           model_node_find_inline(effect->model, 0x4c)->states,
                           0x4c, &matrix, effect->vectors[2].z,
                           DRAW_GROUP_FRAME);
            }
        }
        size = effect->vectors[4].y;
        float height = effect->vectors[4].w;
        matrix_load(&facing);
        matrix_scale(size, height, size);
        matrix_current_get(&matrix);
        ModelNode *node = model_node_find_inline(effect->model, 0x4d);
        if (node) {
            mesh_queue(effect->model, node->states, 0x4d, &matrix,
                       effect->vectors[1].w, DRAW_GROUP_FRAME);
        }
        node = model_node_find_inline(effect->model, 0x4e);
        if (node) {
            mesh_queue(effect->model, node->states, 0x4e, &matrix,
                       effect->vectors[1].w, DRAW_GROUP_FRAME);
        }

        {
            matrix_push_base();
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.matrices[0]);
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.matrices[3]);
            __declspec(align(16)) Matrix view_projection;
            matrix_current_get(&view_projection);
            matrix_pop(1);
            Vector screen;
            point_transform_inline(&screen.x, &effect->position.x,
                                   &view_projection);
            // @bug logic: no check for zero or negative w. behind the camera, a
            // negative w mirrors mesh 0x51 across the centre of the screen
            float inverse = 1.0F / screen.w;
            vector_scale_all(&screen, &screen, inverse);
            int x = float_to_int(present_parameters.BackBufferWidth *
                                 ((screen.x + 1.0F) * 0.5F));
            int y = float_to_int(present_parameters.BackBufferHeight *
                                 (1.0F - (screen.y + 1.0F) * 0.5F));
            const float &factor = effect->vectors[1].z;
            alpha = random_fraction() * factor;
            matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 1.0F, x, y);
            mesh_queue(effect->model,
                       model_node_find_inline(effect->model, 0x51)->states,
                       0x51, &matrix, alpha * 0.4F, DRAW_GROUP_FRAME);
        }
    }
    // @hack redundant: a block that never runs, which reads five floats of
    // the current matrix
    if (false) {
        float unread[9] = {matrix_current.m[8],
                           matrix_current.m[9],
                           matrix_current.m[10],
                           matrix_current.m[11],
                           matrix_current.m[15],
                           0,
                           0,
                           0,
                           0};
    }
    if (effect->spark_words.ending) {
        return;
    }
    for (j = 0; j < EFFECT_SPARK_PIECES; j++) {
        float yaw =
            (rand() * (1.0F / 32768.0F) - 0.5F) * EFFECT_SPARK_YAW_SPREAD;
        // @hack redundant: offset's x, y and w set here, which nothing reads
        Vector offset;
        offset.x = 0.4F;
        offset.y = 0.1F;
        offset.z = 0.0F;
        offset.w = 0.0F;
        alpha = random_fraction() * 0.5F;
        alpha += 0.5F;
        matrix_load_at(&effect->other->matrices[0], effect->other->position);
        c = cos(yaw);
        s = sin(yaw);
        rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                                  &matrix_current.m[MATRIX_ROW_X], s, c);
        matrix_scale(effect->vectors[8].x,
                     effect->vectors[8].y * (1.2F - random_fraction() * 0.4F),
                     effect->vectors[8].z);
        matrix_current_get(&matrix);
        short mesh = j;
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, mesh)->states, mesh,
                   &matrix, alpha, DRAW_GROUP_FRAME);
        offset.x = random_fraction() * 0.2F + 0.5F;
        offset.y = 0.15F;
        float point_angle = (float)j * EFFECT_SPARK_PIECE_TURN;
        point_cos = cosf(point_angle);
        float point_sin = sinf(point_angle);
        rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                                  &matrix_current.m[MATRIX_ROW_X], point_sin,
                                  point_cos);
        Vector point;
        matrix_transform_point(&matrix_current, &point.x, &offset.x);
        alpha = random_fraction() * 0.7F + 0.3F;
        size = random_fraction() * 0.5F + 1.0F;
        float height = (random_fraction() * 0.5F + 1.0F) * 0.9F;
        matrix_load_base();
        {
            float turn_cos = cosf(ANGLE_RADIANS(turn));
            s = sinf(ANGLE_RADIANS(turn));
            float *r = &matrix_current.m[8];
            float *o = matrix_current.m;
            float x = r[0], y = r[1], z = r[2];
            r[0] = o[0] * s + (x * turn_cos);
            r[1] = o[1] * s + (y * turn_cos);
            r[2] = o[2] * s + (z * turn_cos);
            o[0] = ((-s) * x) + (o[0] * turn_cos);
            o[1] = ((-s) * y) + (o[1] * turn_cos);
            o[2] = ((-s) * z) + (o[2] * turn_cos);
        }
        matrix_rotate_x(tilt);
        {
            float *m = matrix_current.m;
            m[12] += point.x;
            m[13] += point.y;
            m[14] += point.z;
        }
        matrix_scale(size, height, size);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1a, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}
