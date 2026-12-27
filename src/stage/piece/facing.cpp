// pieces turned to face the camera: ribbons, flares and quads

#include <math.h>
#include "camera/view.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "stage/piece.h"
#include "stage/piece/facing.h"
#include "stage/stage.h"

// piece parameters in stage space
struct Ribbon {
    Vector a; // its two ends
    Vector b;
    Vector up;
};

struct FacingFlare {
    Vector position;
    // the way it shines. w is its scale, or 0 for FLARE_SCALE
    Vector direction;
};

struct AxisQuad {
    Vector position;
    Vector axis;
    float width;
    float length;
};

#define RIBBON_STRETCH (1.0F / 0.7F) // the scale of its length
#define RIBBON_TOWARD_CAMERA 0.1F // how far it is moved toward the camera
// full opacity within TURN_FADE_FROM half-turns of down. TURN_FADE_RATE
// controls the fall to zero an eighth of a turn from up
#define TURN_FADE_FROM 0.5F
#define TURN_FADE_RATE 4.0F
// fade out along the ribbon. opacity falls from 1 at |view.x| = 0.5 to 0
// at 1 - END_FADE_CLEAR, with slope -END_FADE_RATE
#define END_FADE_CLEAR 0.1F
#define END_FADE_RATE 2.5F

void piece_ribbon_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (!piece->ribbon) {
        return;
    }
    Ribbon *ribbon = piece->ribbon;
    matrix_push(0);
    matrix_load(&map_frames[stage->map_frame].to_world);
    Vector a;
    Vector b;
    Vector up;
    matrix_current_transform_point(&a.x, &ribbon->a.x);
    matrix_current_transform_point(&b.x, &ribbon->b.x);
    matrix_current_transform_direction(&up.x, &ribbon->up.x);
    // the ribbon's own space, about its middle: x along its length, and y its
    // up made square to the length
    Vector space[4];
    vector_subtract(&space[0], &a, &b);
    // @hack spelling: copy up to space[1] before the cross product
    vector_copy3(&space[1], &up);
    vector_cross_inline(&space[2], &space[0], &space[1]);
    vector_cross_inline(&space[1], &space[2], &space[0]);
    vector_normalize(&space[0], &space[0]);
    vector_normalize(&space[1], &space[1]);
    vector_normalize(&space[2], &space[2]);
    vector_add(&space[3], &b, &a);
    vector_scale(&space[3], &space[3], 0.5F);
    space[2].w = 0.0F;
    space[1].w = 0.0F;
    space[0].w = 0.0F;
    space[3].w = 1.0F;
    matrix_load((Matrix *)space);
    matrix_invert_rigid();
    // in ribbon space, aim at the camera from its projection onto the x axis,
    // clamped to one unit either side of the midpoint
    Vector view;
    vector_copy3(&view, &camera.position);
    matrix_current_transform_point_in_place(&view.x);
    if (view.x > 0.0F) {
        if (view.x > 1.0F) {
            view.x -= 1.0F;
        } else {
            view.x = 0.0F;
        }
    }
    if (view.x < 0.0F) {
        if (view.x < -1.0F) {
            view.x += 1.0F;
        } else {
            view.x = 0.0F;
        }
    }
    vector_normalize(&view, &view);
    // the camera's angle round the length from down, which the short wraps to
    // within a half turn either way
    short turn =
        ANGLE_QUARTER_TURN + (int)(atan2(view.y, view.z) * RADIANS_TO_ANGLE);
    float around = angle_radians(turn) * (1.0F / HALF_TURN_RADIANS);
    float turn_fade = level_clamp(1.0F - (float_abs(around) - TURN_FADE_FROM) *
                                             TURN_FADE_RATE);
    // view.x is the cosine of the angle to the ribbon's length
    float end_fade = level_clamp((1.0F - float_abs(view.x) - END_FADE_CLEAR) *
                                 END_FADE_RATE);
    float alpha = end_fade > turn_fade ? turn_fade : end_fade;
    // the matrix it is drawn with: x along its length, and y square to that and
    // to the way to the camera
    Vector placed[4];
    // @hack redundant: this code recomputes the middle that space[3]
    // already holds
    vector_add(&placed[3], &b, &a);
    vector_scale(&placed[3], &placed[3], 0.5F);
    vector_subtract(&view, &camera.position, &placed[3]);
    vector_subtract(&placed[0], &a, &b);
    vector_cross_inline(&placed[1], &view, &placed[0]);
    vector_cross_inline(&placed[2], &placed[0], &placed[1]);
    vector_scale(&placed[0], &placed[0], RIBBON_STRETCH);
    vector_normalize(&placed[1], &placed[1]);
    vector_normalize(&placed[2], &placed[2]);
    vector_set_length(&view, &view, RIBBON_TOWARD_CAMERA);
    vector_add(&placed[3], &placed[3], &view);
    // @hack spelling: store w in the same index order as above (2, 1, 0, 3)
    placed[2].w = 0.0F;
    placed[1].w = 0.0F;
    placed[0].w = 0.0F;
    placed[3].w = 1.0F;
    piece_alphas[stage_index * STAGE_PIECES + index] = alpha;
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    matrix_copy_inline(matrix, (Matrix *)placed);
    matrix_pop(1);
}

#define FLARE_SCALE 3.0F
#define FLARE_TOWARD_CAMERA 1.0F // how far it is moved toward the camera

void piece_facing_flare_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    FacingFlare *flare = piece->facing_flare;
    if (!flare) {
        return;
    }
    matrix_push(0);
    matrix_load(&map_frames[stage->map_frame].to_world);
    Vector position;
    vector_copy3(&position, &flare->position);
    Vector direction;
    vector_copy3(&direction, &flare->direction);
    matrix_current_transform_point_in_place(&position.x);
    matrix_current_transform_direction_in_place(&direction.x);
    direction.w = flare->direction.w;
    Vector to_camera;
    to_camera.x = camera.position.x - position.x;
    to_camera.y = camera.position.y - position.y;
    to_camera.z = camera.position.z - position.z;
    vector_normalize(&to_camera, &to_camera);
    Vector facing;
    facing.x = direction.x;
    facing.y = direction.y;
    facing.z = direction.z;
    vector_normalize(&facing, &facing);
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    if (0.0F == direction.w) {
        matrix_scale(FLARE_SCALE, FLARE_SCALE, FLARE_SCALE);
    } else {
        matrix_scale(direction.w, direction.w, direction.w);
    }
    {
        // @hack redundant: this subtraction recomputes to_camera
        Vector toward;
        vector_subtract(&toward, &camera.position, &position);
        vector_set_length(&toward, &toward, FLARE_TOWARD_CAMERA);
        vector_add(&toward, &toward, &position);
        matrix_move(&toward.x);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    }
    float cosine = level_clamp(vector_dot_inline(&to_camera, &facing));
    piece_alphas[stage_index * STAGE_PIECES + index] = cosine * cosine;
    matrix_pop(1);
}

#define QUAD_FADE_RATE 4.0F
#define QUAD_ALPHA_MOST 0.995F

void piece_axis_quad_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    AxisQuad *quad = piece->quad;
    if (!quad) {
        return;
    }
    matrix_push(0);
    matrix_load(&map_frames[stage->map_frame].to_world);
    Vector position;
    vector_copy3(&position, &quad->position);
    Vector axis;
    vector_copy3(&axis, &quad->axis);
    matrix_current_transform_point_in_place(&position.x);
    matrix_current_transform_direction_in_place(&axis.x);
    Vector to_camera;
    vector_subtract(&to_camera, &camera.position, &position);
    Vector along;
    vector_copy3(&along, &axis);
    vector_normalize(&along, &along);
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    Vector rows[3];
    vector_copy3(&rows[2], &axis);
    vector_cross_inline(&rows[0], &to_camera, &rows[2]);
    vector_cross_inline(&rows[1], &rows[2], &rows[0]);
    vector_set_length(&rows[0], &rows[0], quad->width);
    vector_set_length(&rows[1], &rows[1], quad->width);
    vector_set_length(&rows[2], &rows[2], quad->length);
    matrix_base_get(matrix);
    matrix_set_axes(matrix, &rows[0], &rows[1], &rows[2]);
    matrix->_41 = position.x;
    matrix->_42 = position.y;
    matrix->_43 = position.z;
    vector_normalize(&to_camera, &to_camera);
    float cosine = vector_dot_inline(&to_camera, &along);
    float alpha = (1.0F - float_abs(cosine)) * QUAD_FADE_RATE;
    if (alpha > QUAD_ALPHA_MOST) {
        alpha = QUAD_ALPHA_MOST;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    piece_alphas[stage_index * STAGE_PIECES + index] = alpha;
    matrix_pop(1);
}
