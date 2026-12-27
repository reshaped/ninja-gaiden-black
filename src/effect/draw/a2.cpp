// EFFECT_SPARK drawing. level 3 uses a2_3.cpp

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

void effect_spark_lower_draw(Effect *effect);

void effect_spark_draw(Effect *effect)
{
    if (effect->variant == 3) {
        effect_spark_level_3_draw(effect);
    } else {
        effect_spark_lower_draw(effect);
    }
}

// the pieces stand at the point under the player, and are gone once the update
// sets ending. from variant 2, pieces have a mesh beside them that faces the
// camera
void effect_spark_lower_draw(Effect *effect)
{
    float alpha;
    float size;
    for (int i = 0; i < EFFECT_SPARK_PIECES; i++) {
        // @hack type: narrow each mesh index to short for the node lookup
        ModelNode *node = model_node_find_inline(effect->model, (short)i);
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
    matrix_move(&effect->position.x);
    float s, c;
    angle_sin_cos(vector_angle_units(&axis_y, &effect->spark.rest_normal), &s,
                  &c);
    matrix_rotate_axis_in(&matrix_current, &axis.x, s, c);
    __declspec(align(16)) Matrix upright;
    matrix_current_get(&upright);
    __declspec(align(16)) Matrix matrix;
    if (effect->spark_words.shown) {
        alpha = random_fraction() * 0.25F + 0.75F;
        // @hack spelling: the random value reaches the ground_alpha product
        // through factor, a reference to alpha, not in one expression
        const float &factor = alpha;
        alpha = effect->spark.ground_alpha * factor;
        size = effect->spark.ground_scale;
        matrix_load(&upright);
        matrix_scale(size, size, size);
        matrix_current_get(&matrix);
        vector_scale(&axis, &effect->spark.rest_normal, -0.1F);
        floats3_add(&matrix.m[12], &matrix.m[12], &axis.x);
        mesh_queue(effect->model, 0, 0x19, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    if (effect->spark_words.ending) {
        return;
    }
    for (int j = 0; j < EFFECT_SPARK_PIECES; j++) {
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
        matrix_load_at(&effect->other->matrices[0], &effect->position.x);
        c = cos(yaw);
        s = sin(yaw);
        rows_rotate(&matrix_current.m[MATRIX_ROW_Z],
                    &matrix_current.m[MATRIX_ROW_X], s, c);
        matrix_scale(effect->spark.piece_scale_x,
                     effect->spark.piece_scale_y *
                         (1.2F - random_fraction() * 0.4F),
                     effect->spark.piece_scale_z);
        matrix_current_get(&matrix);
        short mesh = j;
        // @bug memory: the node is read untested. for a model with no node of
        // the mesh, model_node_find_inline returns null, and the draw reads
        // states through it
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, mesh)->states, mesh,
                   &matrix, alpha, DRAW_GROUP_FRAME);
        if (effect->variant < 2) {
            continue;
        }
        if (effect->spark.piece_scale_x < 0.7F && j % 2) {
            continue;
        }
        offset.x = random_fraction() * 0.2F + 0.5F;
        // @hack redundant: effect_spark_draw already routes level 3 to
        // effect_spark_level_3_draw
        offset.y = effect->variant >= 3 ? 0.15F : 0.11F;
        matrix_rotate_y_radians(j * EFFECT_SPARK_PIECE_TURN);
        Vector point;
        matrix_current_transform_point(&point.x, &offset.x);
        alpha = random_fraction() * 0.7F + 0.3F;
        float least_width = effect->variant >= 3 ? 1.0F : 0.66F;
        size = (random_fraction() * 0.5F + 1.0F) * least_width;
        float least_height = effect->variant >= 3 ? 0.9F : 0.66F;
        float height = (random_fraction() * 0.5F + 1.0F) * least_height;
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&point.x);
        matrix_scale(size, height, size);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1a, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}
