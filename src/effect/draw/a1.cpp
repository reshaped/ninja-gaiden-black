// aim and draw the bolts for EFFECT_SPARK_BOLT

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/move.h"
#include "character/query.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/random.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/draw/a1/values.inc"

void effect_spark_bolt_level_3_draw(Effect *effect);
void effect_spark_bolt_lower_draw(Effect *effect);
void effect_spark_bolt_aim(Vector *out, Unit *unit, const Vector *target,
                           const Vector *origin, Matrix *matrix,
                           unsigned int steps);

// the age at which mesh 0x19 starts to fade in variant 2
#define EFFECT_SPARK_BOLT_LEVEL_2_FADE_AGE 16
// the age at which mesh 0x19 starts to fade in the other variants below 3
#define EFFECT_SPARK_BOLT_FADE_AGE 12
// the range of each bolt's random turn about y and about x. a turn goes up to
// half of it either way
#define EFFECT_SPARK_BOLT_SPREAD (4 * DEGREES_TO_RADIANS)
#define EFFECT_SPARK_BOLT_FIRST_MESH 0x12
#define EFFECT_SPARK_BOLT_MESHES 6

// the range, in radians, of the random error effect_spark_bolt_aim adds to a
// bolt's turn about x. the error goes up to half of it either way
float effect_spark_bolt_pitch_jitter = EFFECT_SPARK_BOLT_PITCH_JITTER_INITIAL;
// the same for the turn about y
float effect_spark_bolt_yaw_jitter = EFFECT_SPARK_BOLT_YAW_JITTER_INITIAL;

float unread_422e88 = EFFECT_SPARK_BOLT_UNREAD_0_INITIAL;
float unread_422e8c = EFFECT_SPARK_BOLT_UNREAD_1_INITIAL;

void effect_spark_bolt_draw(Effect *effect)
{
    if (effect->variant == 3) {
        effect_spark_bolt_level_3_draw(effect);
    } else {
        effect_spark_bolt_lower_draw(effect);
    }
}

// bolts start at player part 0. CHAR_RYU gets two bolts aimed at the target
// selected at startup. other units get one bolt aimed at a unit point. below
// level 3, mesh 0x19 grows and fades along the ground normal beneath the unit
//
// rotate the aim matrix randomly before effect_spark_bolt_aim turns it toward
// the target. each bolt presents its broad side to the camera
void effect_spark_bolt_level_3_draw(Effect *effect)
{
    Vector velocity;
    __declspec(align(16)) Matrix turn;
    vector_copy3(&effect->position, &effect->other->points[0]);
    int count;
    unsigned short kind = effect->unit->kind;
    if (kind == CHAR_KASEK || kind == CHAR_KAS_F) {
        vector_copy3(&effect->spark_bolt.target,
                     &effect->unit->points[effect->target_part]);
        count = 1;
    } else if (kind != CHAR_RYU) {
        vector_copy3(&effect->spark_bolt.target, &effect->unit->points[0]);
        count = 1;
    } else {
        count = 2;
    }
    // @hack redundant: the code reads the kind again although kind
    // already holds it
    kind = effect->unit->kind;
    if (kind != CHAR_KASEK && kind != CHAR_KAS_F && kind != CHAR_HYU_R &&
        kind != CHAR_HYU_L && kind != CHAR_UNAGI && kind != CHAR_YOKU &&
        kind != CHAR_GARRA && kind != CHAR_HORSE && kind != CHAR_SUMAU &&
        kind != CHAR_SMU_F && kind != CHAR_S_KOT && kind != CHAR_S_KOH &&
        kind != CHAR_F_UNA && kind != CHAR_S_HOR && kind != CHAR_M_HOR &&
        effect->variant < 3 &&
        (effect->unit->move_class == MOVE_CLASS_GROUND ||
         effect->unit->move_class == MOVE_CLASS_KEPT_ON_REST)) {
        unit_ground_normals_get(0, &effect->spark_bolt.rest_normal.x,
                                effect->unit - units);
        float alpha;
        float size;
        if (effect->variant == 2) {
            if (effect->age < EFFECT_SPARK_BOLT_LEVEL_2_FADE_AGE) {
                float grown = (float)(effect->age - 2) * 0.1F;
                alpha = random_fraction() * 0.25F + 0.75F;
                size = (grown + 1.0F) * 2.0F;
            } else {
                float faded =
                    (float)(effect->age - EFFECT_SPARK_BOLT_LEVEL_2_FADE_AGE) *
                    0.1F;
                alpha = 1.0F - faded;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (0.0F > alpha) {
                    alpha = 0.0F;
                }
                size = (faded + 2.4F) * 2.0F;
            }
        } else {
            if (effect->age < EFFECT_SPARK_BOLT_FADE_AGE) {
                float grown = (float)(effect->age - 2) * 0.15F;
                alpha = random_fraction() * 0.25F + 0.75F;
                size = grown + 0.5F;
            } else {
                float faded =
                    (float)(effect->age - EFFECT_SPARK_BOLT_FADE_AGE) * 0.15F;
                alpha = 1.0F - faded;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (0.0F > alpha) {
                    alpha = 0.0F;
                }
                size = faded + 2.0F;
            }
        }
        Vector axis;
        vector_cross(&axis, &axis_y, &effect->spark_bolt.rest_normal);
        vector_normalize(&axis, &axis);
        matrix_load_base();
        matrix_move(effect->unit->position);
        matrix_rotate_axis(
            &axis.x,
            vector_angle_units(&axis_y, &effect->spark_bolt.rest_normal));
        matrix_scale(size, size, size);
        // @hack spelling: reuse turn for both the bolt and the mesh transform.
        // axis holds the offset along the normal
        matrix_current_get(&turn);
        vector_scale(&axis, &effect->spark_bolt.rest_normal, -0.05F);
        turn.m[12] += axis.x;
        turn.m[13] += axis.y;
        turn.m[14] += axis.z;
        mesh_queue(effect->model, 0, 0x19, &turn, alpha, DRAW_GROUP_FRAME);
    }
    if (effect->age < effect->spark_bolt_words.bolt_steps) {
        for (int i = 0; i < count; i++) {
            Vector start;
            vector_copy3(&start, &effect->position);
            matrix_copy_inline(&turn, &effect->spark_bolt.aim);
            float yaw = (RANDOM_FRACTION() - 0.5F) * EFFECT_SPARK_BOLT_SPREAD;
            float pitch = (RANDOM_FRACTION() - 0.5F) * EFFECT_SPARK_BOLT_SPREAD;
            matrix_load(&turn);
            matrix_rotate_y_radians(yaw);
            matrix_rotate_x_radians(pitch);
            matrix_current_get(&turn);
            effect_spark_bolt_aim(&velocity, effect->unit,
                                  &effect->spark_bolt.target, &start, &turn, 1);
            Vector end;
            vector_add(&end, &velocity, &start);
            short mesh = rand() % EFFECT_SPARK_BOLT_MESHES +
                         EFFECT_SPARK_BOLT_FIRST_MESH;
            {
                Vector middle;
                float end_x = end.x;
                middle.x = start.x + end_x;
                middle.y = start.y + end.y;
                middle.z = start.z + end.z;
                vector_scale(&middle, &middle, 0.5F);
                // @hack spelling: a block computes the length from a separate
                // difference although vector_length of along gives it. the
                // first product also has unneeded parentheses
                float length;
                {
                    Vector span;
                    vector_subtract(&span, &end, &start);
                    length =
                        (sqrt(vector_dot_inline(&span, &span)) * 0.8333333F) *
                        1.02F;
                }
                Vector along;
                vector_subtract(&along, &end, &start);
                vector_set_length(&along, &along, length);
                Vector to_camera;
                vector_subtract(&to_camera, &camera.position, &middle);
                vector_normalize(&to_camera, &to_camera);
                Vector side;
                vector_cross_inline(&side, &along, &to_camera);
                vector_set_length(&side, &side, 3.0F);
                Vector up;
                vector_cross_inline(&up, &side, &along);
                vector_normalize(&up, &up);
                // @hack redundant: the base loaded as the current matrix, which
                // the draw doesn't read again
                matrix_load_base();
                __declspec(align(16)) Matrix placed;
                matrix_base_get(&placed);
                placed.m[0] = along.x;
                placed.m[1] = along.y;
                placed.m[2] = along.z;
                placed.m[4] = side.x;
                placed.m[5] = side.y;
                placed.m[6] = side.z;
                // @bug logic: the z row takes its x from side.x, not up.x. this
                // skews the z axis of each bolt mesh
                placed.m[8] = side.x;
                placed.m[9] = up.y;
                placed.m[10] = up.z;
                placed.m[12] = middle.x;
                placed.m[13] = middle.y;
                placed.m[14] = middle.z;
                float alpha = RANDOM_FRACTION() * 0.5F;
                alpha += 0.5F;
                mesh_queue(effect->model, 0, mesh, &placed, alpha,
                           DRAW_GROUP_FRAME);
            }
            // @hack redundant: start is never read again
            vector_copy3(&start, &end);
        }
    }
}

// the draw of every variant but 3. it shares its body with
// effect_spark_bolt_level_3_draw, and the tags on that body hold here too
//
// @hack link: this second function repeats that body, and the link folds it
// into the first. one function could serve both arms of effect_spark_bolt_draw,
// whose two calls would then become one
void effect_spark_bolt_lower_draw(Effect *effect)
{
    Vector velocity;
    __declspec(align(16)) Matrix turn;
    vector_copy3(&effect->position, &effect->other->points[0]);
    int count;
    unsigned short kind = effect->unit->kind;
    if (kind == CHAR_KASEK || kind == CHAR_KAS_F) {
        vector_copy3(&effect->spark_bolt.target,
                     &effect->unit->points[effect->target_part]);
        count = 1;
    } else if (kind != CHAR_RYU) {
        vector_copy3(&effect->spark_bolt.target, &effect->unit->points[0]);
        count = 1;
    } else {
        count = 2;
    }
    kind = effect->unit->kind;
    if (kind != CHAR_KASEK && kind != CHAR_KAS_F && kind != CHAR_HYU_R &&
        kind != CHAR_HYU_L && kind != CHAR_UNAGI && kind != CHAR_YOKU &&
        kind != CHAR_GARRA && kind != CHAR_HORSE && kind != CHAR_SUMAU &&
        kind != CHAR_SMU_F && kind != CHAR_S_KOT && kind != CHAR_S_KOH &&
        kind != CHAR_F_UNA && kind != CHAR_S_HOR && kind != CHAR_M_HOR &&
        effect->variant < 3 &&
        (effect->unit->move_class == MOVE_CLASS_GROUND ||
         effect->unit->move_class == MOVE_CLASS_KEPT_ON_REST)) {
        unit_ground_normals_get(0, &effect->spark_bolt.rest_normal.x,
                                effect->unit - units);
        float alpha;
        float size;
        if (effect->variant == 2) {
            if (effect->age < EFFECT_SPARK_BOLT_LEVEL_2_FADE_AGE) {
                float grown = (float)(effect->age - 2) * 0.1F;
                alpha = random_fraction() * 0.25F + 0.75F;
                size = (grown + 1.0F) * 2.0F;
            } else {
                float faded =
                    (float)(effect->age - EFFECT_SPARK_BOLT_LEVEL_2_FADE_AGE) *
                    0.1F;
                alpha = 1.0F - faded;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (0.0F > alpha) {
                    alpha = 0.0F;
                }
                size = (faded + 2.4F) * 2.0F;
            }
        } else {
            if (effect->age < EFFECT_SPARK_BOLT_FADE_AGE) {
                float grown = (float)(effect->age - 2) * 0.15F;
                alpha = random_fraction() * 0.25F + 0.75F;
                size = grown + 0.5F;
            } else {
                float faded =
                    (float)(effect->age - EFFECT_SPARK_BOLT_FADE_AGE) * 0.15F;
                alpha = 1.0F - faded;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (0.0F > alpha) {
                    alpha = 0.0F;
                }
                size = faded + 2.0F;
            }
        }
        Vector axis;
        vector_cross(&axis, &axis_y, &effect->spark_bolt.rest_normal);
        vector_normalize(&axis, &axis);
        matrix_load_base();
        matrix_move(effect->unit->position);
        matrix_rotate_axis(
            &axis.x,
            vector_angle_units(&axis_y, &effect->spark_bolt.rest_normal));
        matrix_scale(size, size, size);
        matrix_current_get(&turn);
        vector_scale(&axis, &effect->spark_bolt.rest_normal, -0.05F);
        turn.m[12] += axis.x;
        turn.m[13] += axis.y;
        turn.m[14] += axis.z;
        mesh_queue(effect->model, 0, 0x19, &turn, alpha, DRAW_GROUP_FRAME);
    }
    if (effect->age < effect->spark_bolt_words.bolt_steps) {
        for (int i = 0; i < count; i++) {
            Vector start;
            vector_copy3(&start, &effect->position);
            matrix_copy_inline(&turn, &effect->spark_bolt.aim);
            float yaw = (RANDOM_FRACTION() - 0.5F) * EFFECT_SPARK_BOLT_SPREAD;
            float pitch = (RANDOM_FRACTION() - 0.5F) * EFFECT_SPARK_BOLT_SPREAD;
            matrix_load(&turn);
            matrix_rotate_y_radians(yaw);
            matrix_rotate_x_radians(pitch);
            matrix_current_get(&turn);
            effect_spark_bolt_aim(&velocity, effect->unit,
                                  &effect->spark_bolt.target, &start, &turn, 1);
            Vector end;
            vector_add(&end, &velocity, &start);
            short mesh = rand() % EFFECT_SPARK_BOLT_MESHES +
                         EFFECT_SPARK_BOLT_FIRST_MESH;
            {
                Vector middle;
                float end_x = end.x;
                middle.x = start.x + end_x;
                middle.y = start.y + end.y;
                middle.z = start.z + end.z;
                vector_scale(&middle, &middle, 0.5F);
                float length;
                {
                    Vector span;
                    vector_subtract(&span, &end, &start);
                    length =
                        (sqrt(vector_dot_inline(&span, &span)) * 0.8333333F) *
                        1.02F;
                }
                Vector along;
                vector_subtract(&along, &end, &start);
                vector_set_length(&along, &along, length);
                Vector to_camera;
                vector_subtract(&to_camera, &camera.position, &middle);
                vector_normalize(&to_camera, &to_camera);
                Vector side;
                vector_cross_inline(&side, &along, &to_camera);
                vector_set_length(&side, &side, 3.0F);
                Vector up;
                vector_cross_inline(&up, &side, &along);
                vector_normalize(&up, &up);
                matrix_load_base();
                __declspec(align(16)) Matrix placed;
                matrix_base_get(&placed);
                placed.m[0] = along.x;
                placed.m[1] = along.y;
                placed.m[2] = along.z;
                placed.m[4] = side.x;
                placed.m[5] = side.y;
                placed.m[6] = side.z;
                // @bug logic: the z row's x is side's, as in
                // effect_spark_bolt_level_3_draw
                placed.m[8] = side.x;
                placed.m[9] = up.y;
                placed.m[10] = up.z;
                placed.m[12] = middle.x;
                placed.m[13] = middle.y;
                placed.m[14] = middle.z;
                float alpha = RANDOM_FRACTION() * 0.5F;
                alpha += 0.5F;
                mesh_queue(effect->model, 0, mesh, &placed, alpha,
                           DRAW_GROUP_FRAME);
            }
            vector_copy3(&start, &end);
        }
    }
}

// rotate about local y then x to point z at the target. out receives the
// displacement per step for a flight lasting steps updates. units other than
// CHAR_RYU and CHAR_E_RYU add random aim error. yaw uses world x and z, so a
// tilted y axis also affects aim. leaves the current matrix rotated
void effect_spark_bolt_aim(Vector *out, Unit *unit, const Vector *target,
                           const Vector *origin, Matrix *matrix,
                           unsigned int steps)
{
    Vector toward;
    vector_subtract(&toward, target, origin);
    Vector flat;
    vector_set(&flat, toward.x, 0.0F, toward.z, 1.0F);
    vector_normalize(&flat, &flat);
    Vector forward;
    vector_set(&forward, matrix->m[8], 0.0F, matrix->m[10], 1.0F);
    vector_normalize(&forward, &forward);
    float yaw;
    if (vector_dot_inline((Vector *)matrix, &flat) >= 0.0F) {
        yaw = vector_angle_radians(&forward, &flat);
    } else {
        yaw = -vector_angle_radians(&forward, &flat);
    }
    vector_set(&flat, toward.x, toward.y, toward.z, 1.0F);
    vector_normalize(&flat, &flat);
    matrix_load(matrix);
    matrix_rotate_y_radians(yaw);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    vector_normalize(&forward, (Vector *)&turned.m[MATRIX_ROW_Z]);
    float pitch;
    if (vector_dot_inline((Vector *)&turned.m[MATRIX_ROW_Y], &flat) >= 0.0F) {
        pitch = -vector_angle_radians(&forward, &flat);
    } else {
        pitch = vector_angle_radians(&forward, &flat);
    }
    if (unit->kind != CHAR_RYU && unit->kind != CHAR_E_RYU) {
        pitch += (random_fraction() - 0.5F) * effect_spark_bolt_pitch_jitter;
        yaw += (random_fraction() - 0.5F) * effect_spark_bolt_yaw_jitter;
    }
    matrix_load(matrix);
    matrix_rotate_y_radians(yaw);
    matrix_rotate_x_radians(pitch);
    matrix_current_get(matrix);
    floats3_copy(&out->x, &matrix->m[MATRIX_ROW_Z]);
    float speed = vector_distance(target, origin) / steps;
    vector_set_length(out, out, speed);
}
