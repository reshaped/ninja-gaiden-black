// the draw of EFFECT_KAEN_BALL. at level 1 the ball trails copies as it flies.
// from level 3, meshes stretch from its unit toward the player

#include <math.h>
#include <stddef.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/curve.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/unit.h"

// store (goal - from) * part in the output vector
static inline void vector_offset_toward(Vector *to, const Vector *from,
                                        const Vector *goal, float part)
{
    Vector apart;
    vector_subtract(&apart, goal, from);
    vector_scale(to, &apart, part);
}

// @hack link: the alias for units[0].points[11] in unit/units.asm preserves the
// addressing in effect_kaen_ball_draw
#ifdef NGB_ARM64
#define player_part_11_point units[0].points[11]
#else
extern Vector player_part_11_point;

// sizeof units and player_part_11_point's offset must match unit/units.asm
typedef char UnitsAsmSizeAgrees[sizeof units == 0xa0000 ? 1 : -1];
typedef char UnitsAsmPointAgrees
    [offsetof(Unit, points) + 11 * sizeof(Vector) == 0xa00 ? 1 : -1];
#endif

// below level 3, move the near mesh a fixed distance toward the camera. from
// level 3, use a fraction of the distance to the camera per end step
#define EFFECT_KAEN_BALL_NEAR_DISTANCE 1.2F
#define EFFECT_KAEN_BALL_NEAR_SHARE 0.0499F

// copies per span, spacing as a fraction of the span and alpha lost per copy as
// a fraction of the ball's alpha
#define EFFECT_KAEN_BALL_TRAIL_COPIES 5
#define EFFECT_KAEN_BALL_TRAIL_SHARE 0.2F
#define EFFECT_KAEN_BALL_TRAIL_ALPHA_FALL 0.1F

// from level 3, the ball leaves part 11 at this age. meshes 0x5e to 0x60 then
// stretch from the unit toward the player's part 11, where that is farther than
// the least distance. their size is a share of the distance
#define EFFECT_KAEN_BALL_STRETCH_AGE 0xad
#define EFFECT_KAEN_BALL_STRETCH_DISTANCE_MIN 1.5F
#define EFFECT_KAEN_BALL_STRETCH_SIZE 0.2F

// a ball at least this large draws its meshes again inside itself, each copy
// smaller by the fall. from level 3 it has to have touched something first
#define EFFECT_KAEN_BALL_SMALLER_LEAST_SCALE 1.15F
#define EFFECT_KAEN_BALL_SMALLER_COPIES 2
#define EFFECT_KAEN_BALL_SMALLER_FALL 0.15F

void effect_kaen_ball_draw(Effect *effect)
{
    Effect *trail = effect->linked;
    int in_flight = 0;
    if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM &&
        units[effect->variant].move == EFFECT_KAEN_BALL_FLIGHT_MOVE) {
        in_flight = 1;
    }
    // the near mesh sets yaw and tilt for the ball. the update keeps
    // near_mesh_scale positive while the ball is visible
    int tilt;
    int turn;
    Vector toward_camera;
    __declspec(align(16)) Matrix matrix;
    // @bug memory: here and below, a missing node makes model_node_find return
    // null. the draw reads its states through null
    if (effect->kaen_ball.near_mesh_scale > 0.0F) {
        // @hack spelling: both branches repeat the code to face the camera and
        // queue a mesh instead of sharing one block
        if (effect->level < 3) {
            camera_facing(&effect->kaen_ball.ball_point, &toward_camera, &tilt,
                          &turn);
            Vector point;
            vector_scale(&point, &toward_camera,
                         EFFECT_KAEN_BALL_NEAR_DISTANCE);
            vector_add(&point, &point, &effect->kaen_ball.ball_point);
            matrix_load_base();
            matrix_rotate_y(turn);
            matrix_rotate_x(tilt);
            matrix_scale(effect->kaen_ball.near_mesh_scale,
                         effect->kaen_ball.near_mesh_scale,
                         effect->kaen_ball.near_mesh_scale);
            matrix_move(&point.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x14)->states, 0x14,
                       &matrix, effect->kaen_ball.near_mesh_alpha,
                       DRAW_GROUP_FRAME);
        } else {
            camera_facing(&effect->kaen_ball.ball_point, &toward_camera, &tilt,
                          &turn);
            Vector point;
            vector_offset_toward(&point, &effect->kaen_ball.ball_point,
                                 &camera.position,
                                 effect->kaen_ball_words.end_steps *
                                     EFFECT_KAEN_BALL_NEAR_SHARE);
            vector_add(&point, &effect->kaen_ball.ball_point, &point);
            matrix_load_base();
            matrix_rotate_y(turn);
            matrix_rotate_x(tilt);
            matrix_scale(effect->kaen_ball.near_mesh_scale,
                         effect->kaen_ball.near_mesh_scale,
                         effect->kaen_ball.near_mesh_scale);
            matrix_move(&point.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x11)->states, 0x11,
                       &matrix, effect->kaen_ball.near_mesh_alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    // @hack redundant: here and in the smaller copies, each mesh repeats the
    // first matrix
    //
    // @hack spelling: both branches copy the matrix for the first three meshes
    // instead of copying it once before the level test
    if (effect->kaen_ball.ball_point.w > 0.0F) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(effect->kaen_ball.ball_scale, effect->kaen_ball.ball_scale,
                     effect->kaen_ball.ball_scale);
        matrix_move(&effect->kaen_ball.ball_point.x);
        if (effect->level < 3) {
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x17)->states, 0x17,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
        } else {
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x13)->states, 0x13,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
        }
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(effect->kaen_ball.ball_scale, effect->kaen_ball.ball_scale,
                     effect->kaen_ball.ball_scale);
        matrix_move(&effect->kaen_ball.ball_point.x);
        if (effect->level < 3) {
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x18)->states, 0x18,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
        } else {
            matrix_current_get(&matrix);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x14)->states, 0x14,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
        }
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(effect->kaen_ball.ball_scale, effect->kaen_ball.ball_scale,
                     effect->kaen_ball.ball_scale);
        // @hack redundant: unmoved, a copy of the matrix that nothing reads
        __declspec(align(16)) Matrix unmoved;
        matrix_current_get(&unmoved);
        matrix_move(&effect->kaen_ball.ball_point.x);
        if (effect->level < 3) {
            matrix_current_get(&matrix);
            model_node_additive_queue(effect->model, 0x19);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x19)->states, 0x19,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
            // trace a Catmull-Rom spline from the current position through the
            // previous two. the third previous position controls the curve at
            // the end
            if (in_flight && trail && effect->level == 1) {
                // @hack spelling: use a CurveSpan for both spans instead of
                // passing the vectors and t directly to catmull_rom_point
                CurveSpan span;
                vector_copy3(&span.points[0], &effect->kaen_ball.ball_point);
                vector_copy3(&span.points[1], &effect->kaen_ball.ball_point);
                vector_copy3(&span.points[2], &trail->vectors[0]);
                vector_copy3(&span.points[3], &trail->vectors[1]);
                for (int i = 0; i < EFFECT_KAEN_BALL_TRAIL_COPIES; i++) {
                    span.t = i * EFFECT_KAEN_BALL_TRAIL_SHARE;
                    catmull_rom_point(&span.point, &span.points[0],
                                      &span.points[1], &span.points[2],
                                      &span.points[3], span.t);
                    floats3_copy(&matrix.m[12], &span.point.x);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x19)->states,
                               0x19, &matrix,
                               1.0F - (i * EFFECT_KAEN_BALL_TRAIL_ALPHA_FALL) *
                                          effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
                vector_copy3(&span.points[0], &effect->kaen_ball.ball_point);
                vector_copy3(&span.points[1], &trail->vectors[0]);
                vector_copy3(&span.points[2], &trail->vectors[1]);
                vector_copy3(&span.points[3], &trail->vectors[2]);
                for (int i = 0; i < EFFECT_KAEN_BALL_TRAIL_COPIES; i++) {
                    span.t = i * EFFECT_KAEN_BALL_TRAIL_SHARE;
                    catmull_rom_point(&span.point, &span.points[0],
                                      &span.points[1], &span.points[2],
                                      &span.points[3], span.t);
                    floats3_copy(&matrix.m[12], &span.point.x);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x19)->states,
                               0x19, &matrix,
                               1.0F - (i * EFFECT_KAEN_BALL_TRAIL_ALPHA_FALL +
                                       EFFECT_KAEN_BALL_TRAIL_COPIES *
                                           EFFECT_KAEN_BALL_TRAIL_ALPHA_FALL) *
                                          effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
            }
        } else {
            matrix_current_get(&matrix);
            model_node_additive_queue(effect->model, 0x15);
            mesh_queue(effect->model,
                       model_node_find(effect->model, 0x15)->states, 0x15,
                       &matrix, effect->kaen_ball.ball_point.w,
                       DRAW_GROUP_FRAME);
            // @hack redundant: the enclosing block already tested the ball's
            // alpha
            if (effect->age >= EFFECT_KAEN_BALL_STRETCH_AGE &&
                effect->kaen_ball.ball_point.w > 0.0F) {
                Vector apart;
                vector_subtract(&apart, &player_part_11_point,
                                &effect->unit->positions[0]);
                float length = vector_length(&apart);
                if (length > EFFECT_KAEN_BALL_STRETCH_DISTANCE_MIN) {
                    matrix_load_base();
                    matrix_rotate_y_radians(atan2(apart.x, apart.z));
                    // @hack type: flat and tilt_radians use the double sqrt and
                    // atan2 and narrow each result to float instead of using
                    // the float overloads
                    float flat =
                        sqrt((double)(apart.x * apart.x + apart.z * apart.z));
                    float tilt_radians = -atan2((double)apart.y, (double)flat);
                    matrix_rotate_x_radians(tilt_radians);
                    matrix_move(effect->unit->position);
                    float size = length * EFFECT_KAEN_BALL_STRETCH_SIZE;
                    matrix_scale(size * 0.5F, size * 0.5F, size * 2.0F);
                    matrix_current_get(&matrix);
                    model_node_additive_queue(effect->model, 0x5e);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x5e)->states,
                               0x5e, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                    model_node_additive_queue(effect->model, 0x5f);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x5f)->states,
                               0x5f, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                    model_node_additive_queue(effect->model, 0x60);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x60)->states,
                               0x60, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
            }
        }
        if (effect->kaen_ball.ball_scale >=
            EFFECT_KAEN_BALL_SMALLER_LEAST_SCALE) {
            float size = effect->kaen_ball.ball_scale;
            for (int i = 0; i < EFFECT_KAEN_BALL_SMALLER_COPIES; i++) {
                if (effect->level >= 3 && !effect->kaen_ball_words.touched) {
                    return;
                }
                size -= EFFECT_KAEN_BALL_SMALLER_FALL;
                // @hack redundant: a lower bound that size never meets
                if (size < 0.0F) {
                    return;
                }
                matrix_load_base();
                matrix_rotate_y(turn);
                matrix_rotate_x(tilt);
                matrix_scale(size, size, size);
                matrix_move(&effect->kaen_ball.ball_point.x);
                matrix_current_get(&matrix);
                if (effect->level < 3) {
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x17)->states,
                               0x17, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                } else {
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x13)->states,
                               0x13, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
                matrix_load_base();
                matrix_rotate_y(turn);
                matrix_rotate_x(tilt);
                matrix_scale(size, size, size);
                matrix_move(&effect->kaen_ball.ball_point.x);
                matrix_current_get(&matrix);
                if (effect->level < 3) {
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x18)->states,
                               0x18, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                } else {
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x14)->states,
                               0x14, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
                matrix_load_base();
                matrix_rotate_y(turn);
                matrix_rotate_x(tilt);
                matrix_scale(size, size, size);
                matrix_move(&effect->kaen_ball.ball_point.x);
                matrix_current_get(&matrix);
                if (effect->level < 3) {
                    model_node_additive_queue(effect->model, 0x19);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x19)->states,
                               0x19, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                } else {
                    model_node_additive_queue(effect->model, 0x15);
                    mesh_queue(effect->model,
                               model_node_find(effect->model, 0x15)->states,
                               0x15, &matrix, effect->kaen_ball.ball_point.w,
                               DRAW_GROUP_FRAME);
                }
            }
        }
    }
}
