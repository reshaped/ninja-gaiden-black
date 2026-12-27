// kind 10 sways from an overhead pivot until it topples. then its lowest corner
// bounces against the stage. kind 11 uses that bounce from the start

#include <math.h>
#include "collision/probe.h"
#include "debris/debris.h"
#include "debris/kinds.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "unit/unit.h"

static inline void matrix_translate_xyz_in_x_held(float x, float y, float z,
                                                  Matrix *matrix)
{
    float *m = matrix->m;
    float a, b, c;
    a = m[0] * x;
    m[12] = a + m[4] * y + m[8] * z + m[12];
    m++;
    a = m[0] * x;
    m[12] = a + m[4] * y + m[8] * z + m[12];
    m++;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = a + b + c + m[12];
}
static inline void matrix_rotate_z_radians_in_row_first(Matrix *matrix,
                                                        float radians)
{
    float *row = matrix->m;
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->m[0];
    float y = matrix->m[1];
    float z = matrix->m[2];
    matrix->m[0] = x * c + s * matrix->m[4];
    matrix->m[1] = y * c + s * row[5];
    matrix->m[2] = z * c + s * matrix->m[6];
    float negative = -s;
    matrix->m[4] = negative * x + c * matrix->m[4];
    row[5] = negative * y + c * row[5];
    matrix->m[6] = negative * z + c * matrix->m[6];
}
static inline void matrix_rotate_y_radians_in_row_held(Matrix *matrix,
                                                       float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    float y = matrix->m[9];
    float z = matrix->m[10];
    float x = matrix->m[8];
    float product0 = x * c;
    matrix->m[8] = product0 + s * matrix->m[0];
    float product1 = y * c;
    matrix->m[9] = product1 + s * matrix->m[1];
    float product2 = z * c;
    matrix->m[10] = product2 + s * matrix->m[2];
    float negative = -s;
    matrix->m[0] = negative * x + c * matrix->m[0];
    matrix->m[1] = negative * y + c * matrix->m[1];
    matrix->m[2] = negative * z + c * matrix->m[2];
}
static inline void matrix_rotate_z_radians_in_other_held(Matrix *matrix,
                                                         float radians)
{
    float *row = matrix->m;
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->m[0];
    float y = matrix->m[1];
    float z = matrix->m[2];
    float product0 = s * row[4];
    matrix->m[0] = x * c + product0;
    float product1 = s * row[5];
    matrix->m[1] = y * c + product1;
    float product2 = s * matrix->m[6];
    matrix->m[2] = z * c + product2;
    float negative = -s;
    product0 = c * row[4];
    matrix->m[4] = negative * x + product0;
    float product3 = c * matrix->m[5];
    row[5] = negative * y + product3;
    float product4 = c * matrix->m[6];
    matrix->m[6] = negative * z + product4;
}
static inline void matrix_rotate_y_radians_in_other_held(Matrix *matrix,
                                                         float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    float y = matrix->m[9];
    float x = matrix->m[8];
    float z = matrix->m[10];
    float product0 = s * matrix->m[0];
    matrix->m[8] = x * c + product0;
    float product1 = s * matrix->m[1];
    matrix->m[9] = y * c + product1;
    float product2 = s * matrix->m[2];
    matrix->m[10] = z * c + product2;
    s = -s;
    product0 = c * matrix->m[0];
    matrix->m[0] = s * x + product0;
    product1 = c * matrix->m[1];
    matrix->m[1] = s * y + product1;
    product2 = c * matrix->m[2];
    matrix->m[2] = s * z + product2;
}
static inline void matrix_translate_xyz_in_y_held(float x, float y, float z,
                                                  Matrix *matrix)
{
    float *m = matrix->m;
    float a0 = m[0] * x;
    float b0 = m[4] * y;
    float c0 = m[8] * z;
    m[12] = a0 + b0 + c0 + m[12];
    m++;
    float b1 = m[4] * y;
    m[12] = m[0] * x + b1 + m[8] * z + m[12];
    m++;
    float b2 = m[4] * y;
    m[12] = m[0] * x + b2 + m[8] * z + m[12];
}

void debris_start_topple(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->velocity[0];
    piece->velocity.y = parameters->velocity[1];
    piece->velocity.z = parameters->velocity[2];
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    piece->spins[0] = radians_from_degrees(parameters->spins[0]);
    piece->spins[1] = radians_from_degrees(parameters->spins[1]);
    piece->spins[2] = radians_from_degrees(parameters->spins[2]);
    piece->position.x = 0.0F;
    piece->position.y = 0.0F;
    piece->position.z = 0.0F;
    piece->position.w = 1.0F;
    matrix_transform_point(&matrix_current, &piece->position.x,
                           &piece->position.x);
    // @bug logic: debris_piece_turn stores angles in z, x, y order. the topple
    // steps use y, z, x instead, changing the orientation for rotations about
    // multiple axes
    debris_piece_turn(piece, parameters);
}

void debris_step_topple(int index, unsigned int number,
                        DebrisParameters *parameters, DebrisSet *set,
                        DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    // @bug logic: debris_step_topple_bounce counts the age again, so a tipped
    // piece fades and ends in half the steps it has left
    if (piece->age > debris_topple_tip_age) {
        debris_step_topple_bounce(index, number, parameters, set, piece, pass);
        return;
    }
    if (piece->age == debris_topple_tip_age) {
        // the piece now tips around parameters->position, as in
        // debris_step_topple_bounce. from is the position at the end of the
        // sway and to is the position one step later. to - from becomes the
        // piece's velocity
        __declspec(align(16)) Matrix saved;
        Vector pivot;
        Vector down;
        Vector from;
        Vector to;
        // @hack spelling: each arm moves the piece by its velocity. one copy of
        // the move could come before the test
        piece->position.x += piece->velocity.x;
        piece->position.y += piece->velocity.y;
        piece->position.z += piece->velocity.z;
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
        Matrix *save_to = &saved;
        matrix_current_get(save_to);
        float drop = -debris_topple_pivot_height;
        down.x = 0.0F;
        down.y = drop;
        down.z = 0.0F;
        pivot.x = piece->position.x;
        pivot.y = piece->position.y + debris_topple_pivot_height;
        pivot.z = piece->position.z;
        matrix_load_base();
        matrix_translate(&pivot.x);
        matrix_rotate_y_radians(piece->angles[1]);
        matrix_rotate_z_radians(piece->angles[2]);
        matrix_rotate_x_radians(piece->angles[0]);
        matrix_translate(&down.x);
        matrix_translate_xyz(parameters->position[0], parameters->position[1],
                             parameters->position[2]);
        matrix_rotate_x_radians(-piece->angles[0]);
        matrix_rotate_z_radians(-piece->angles[2]);
        matrix_rotate_y_radians(-piece->angles[1]);
        matrix_translate_xyz(-parameters->position[0], -parameters->position[1],
                             -parameters->position[2]);
        from.x = 0.0F;
        from.y = 0.0F;
        from.z = 0.0F;
        matrix_current_transform_point(&from.x, &from.x);
        // @hack redundant: down set again to the (0, drop, 0) it holds
        down.x = 0.0F;
        down.y = drop;
        down.z = 0.0F;
        pivot.x = piece->position.x + piece->velocity.x;
        pivot.y =
            piece->position.y + piece->velocity.y + debris_topple_pivot_height;
        pivot.z = piece->position.z + piece->velocity.z;
        matrix_load_base();
        matrix_translate(&pivot.x);
        matrix_rotate_y_radians(piece->angles[1] + piece->spins[1]);
        matrix_rotate_z_radians(piece->angles[2] + piece->spins[2]);
        matrix_rotate_x_radians(piece->angles[0] + piece->spins[0]);
        matrix_translate(&down.x);
        matrix_translate_xyz(parameters->position[0], parameters->position[1],
                             parameters->position[2]);
        matrix_rotate_x_radians(-piece->angles[0] - piece->spins[0]);
        matrix_rotate_z_radians(-piece->angles[2] - piece->spins[2]);
        matrix_rotate_y_radians(-piece->angles[1] - piece->spins[1]);
        matrix_translate_xyz(-parameters->position[0], -parameters->position[1],
                             -parameters->position[2]);
        to.x = 0.0F;
        to.y = 0.0F;
        to.z = 0.0F;
        matrix_current_transform_point(&to.x, &to.x);
        piece->position.x = from.x;
        piece->position.y = from.y;
        piece->position.z = from.z;
        vector_subtract(&piece->velocity, &to, &from);
        const Matrix *restore_from = &saved;
        matrix_copy_inline(&matrix_current, restore_from);
        // @hack spelling: the multiply reads piece->spins[0] through the
        // reference spin. piece->spins[0] *= debris_topple_tip_spin_keep needs
        // no reference
        float &spin = piece->spins[0];
        piece->spins[0] = spin * debris_topple_tip_spin_keep;
        Matrix *matrix = piece->node->matrix;
        matrix_copy_inline(matrix, &matrix_base);
        matrix_translate_xyz_in(piece->position.x + parameters->position[0],
                                piece->position.y + parameters->position[1],
                                piece->position.z + parameters->position[2],
                                matrix);
        matrix_rotate_y_radians_in_other_held(matrix, piece->angles[1]);
        matrix_rotate_z_radians_in_other_held(matrix, piece->angles[2]);
        matrix_rotate_x_radians_in(matrix, piece->angles[0]);
        matrix_translate_xyz_in(-parameters->position[0],
                                -parameters->position[1],
                                -parameters->position[2], matrix);
    } else {
        piece->position.x += piece->velocity.x;
        piece->position.y += piece->velocity.y;
        piece->position.z += piece->velocity.z;
        piece->angles[0] = angle_wrap_pi(piece->angles[0]);
        piece->spins[0] =
            angle_wrap_pi(piece->spins[0]) * debris_topple_sway_keep -
            debris_topple_sway_pull * piece->angles[0];
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
        Matrix *matrix = piece->node->matrix;
        matrix_copy_inline(matrix, &matrix_base);
        matrix_translate_xyz_in_x_held(
            piece->position.x, piece->position.y + debris_topple_pivot_height,
            piece->position.z, matrix);
        matrix_rotate_y_radians_in_row_held(matrix, piece->angles[1]);
        matrix_rotate_z_radians_in_row_first(matrix, piece->angles[2]);
        matrix_rotate_x_radians_in(matrix, piece->angles[0]);
        matrix_translate_xyz_in(0.0F, -debris_topple_pivot_height, 0.0F,
                                matrix);
    }
}

void debris_start_topple_relay(int index, unsigned int number,
                               DebrisParameters *parameters, DebrisSet *set,
                               DebrisPiece *piece, DebrisPass *pass)
{
    debris_start_topple(index, number, parameters, set, piece, pass);
}

void debris_step_topple_bounce(int index, unsigned int number,
                               DebrisParameters *parameters, DebrisSet *set,
                               DebrisPiece *piece, DebrisPass *pass)
{
    Unit *unit = &units[index];
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    Vector upper_near;
    if (piece->moving == 1) {
        float half = parameters->width * 0.5F;
        float length = parameters->length;
        if (parameters->position[1] < 0.0F) {
            length *= -1.0F;
        }
        __declspec(align(16)) Matrix saved;
        matrix_current_get(&saved);
        Vector upper_far;
        Vector lower_near;
        Vector lower_far;
        Vector from;
        Vector to;
        // probe from the current pose to the next. at both ends use the pivot's
        // x and z and the lowest corner's y
        upper_near.x = 0.0F;
        upper_near.y = length;
        upper_near.z = half;
        upper_far.x = 0.0F;
        upper_far.y = length;
        upper_far.z = -half;
        lower_near.x = 0.0F;
        lower_near.y = 0.0F;
        lower_near.z = half;
        lower_far.x = 0.0F;
        lower_far.y = 0.0F;
        lower_far.z = -half;
        from.x = parameters->position[0];
        from.y = parameters->position[1];
        from.z = parameters->position[2];
        matrix_load_base();
        matrix_translate_xyz(piece->position.x + parameters->position[0],
                             piece->position.y + parameters->position[1],
                             piece->position.z + parameters->position[2]);
        matrix_rotate_y_radians(piece->angles[1]);
        matrix_rotate_z_radians(piece->angles[2]);
        matrix_rotate_x_radians(piece->angles[0]);
        matrix_translate_xyz(-parameters->position[0], -parameters->position[1],
                             -parameters->position[2]);
        matrix_transform_point(&matrix_current, &upper_near.x, &upper_near.x);
        matrix_transform_point(&matrix_current, &upper_far.x, &upper_far.x);
        matrix_transform_point(&matrix_current, &lower_near.x, &lower_near.x);
        matrix_transform_point(&matrix_current, &lower_far.x, &lower_far.x);
        matrix_transform_point(&matrix_current, &from.x, &from.x);
        from.y = upper_far.y > upper_near.y ? upper_near.y : upper_far.y;
        from.y = lower_near.y > from.y ? from.y : lower_near.y;
        from.y = lower_far.y > from.y ? from.y : lower_far.y;

        upper_near.x = 0.0F;
        upper_near.y = length;
        upper_near.z = half;
        upper_far.x = 0.0F;
        upper_far.y = length;
        upper_far.z = -half;
        lower_near.x = 0.0F;
        lower_near.y = 0.0F;
        lower_near.z = half;
        lower_far.x = 0.0F;
        lower_far.y = 0.0F;
        lower_far.z = -half;
        floats3_copy(&to.x, parameters->position);
        matrix_load_base();
        matrix_translate_xyz(
            piece->position.x + piece->velocity.x + parameters->position[0],
            piece->position.y + piece->velocity.y + parameters->position[1],
            piece->position.z + piece->velocity.z + parameters->position[2]);
        matrix_rotate_y_radians(piece->angles[1] + piece->spins[1]);
        matrix_rotate_z_radians(piece->angles[2] + piece->spins[2]);
        matrix_rotate_x_radians(piece->angles[0] + piece->spins[0]);
        matrix_translate_xyz(-parameters->position[0], -parameters->position[1],
                             -parameters->position[2]);
        matrix_transform_point(&matrix_current, &upper_near.x, &upper_near.x);
        matrix_transform_point(&matrix_current, &upper_far.x, &upper_far.x);
        matrix_transform_point(&matrix_current, &lower_near.x, &lower_near.x);
        matrix_transform_point(&matrix_current, &lower_far.x, &lower_far.x);
        matrix_transform_point(&matrix_current, &to.x, &to.x);
        to.y = upper_far.y > upper_near.y ? upper_near.y : upper_far.y;
        to.y = lower_near.y > to.y ? to.y : lower_near.y;
        to.y = lower_far.y > to.y ? to.y : lower_far.y;
        matrix_load(&saved);

        unsigned char stage;
        unsigned char stage_piece;
        Vector hit;
        Vector normal;
        float distance;
        unsigned short surface;
        if (probe_segment_stage_piece(unit, &from.x, &to.x, &stage,
                                      &stage_piece, &hit, &normal, &distance,
                                      &surface)) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            vector_scale(&push, &normal,
                         vector_dot_inline(&normal, &normal) * along * -1.0F);
            vector_add(velocity, velocity, &push);
            vector_scale(velocity, velocity, parameters->friction);
            vector_scale(&push, &push, parameters->bounce);
            vector_add(velocity, velocity, &push);
            if (normal.y >= DEBRIS_GROUND_NORMAL_Y &&
                vector_dot(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                piece->moving = 0;
            }
            // @bug logic: the y spin parameter damps x here and at rest. y spin
            // never decays, so a piece can keep turning after it lands
            piece->spins[0] =
                speed_damp(piece->spins[0],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[2] = spin_pull_to_half_turns(
                piece->angles[2] + QUARTER_TURN_RADIANS, piece->spins[2],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                DEBRIS_PULL_REBOUND);
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= parameters->scale * piece->velocity.y;
            piece->velocity.y -= debris_topple_fall * frame_step;
        }
        // @hack spelling: both arms of the moving test add the turn about x.
        // one addition after the test has the same effect
        piece->angles[0] += piece->spins[0];
    } else {
        piece->spins[0] = speed_damp(
            piece->spins[0], DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
            DEBRIS_SPIN_DAMP);
        piece->spins[2] = spin_pull_to_half_turns(
            piece->angles[2] + QUARTER_TURN_RADIANS, piece->spins[2],
            DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
            DEBRIS_PULL_REBOUND);
        piece->angles[0] += piece->spins[0];
    }
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
    Matrix *matrix = piece->node->matrix;
    matrix_copy_inline(matrix, &matrix_base);
    matrix_translate_xyz_in_y_held(piece->position.x + parameters->position[0],
                                   piece->position.y + parameters->position[1],
                                   piece->position.z + parameters->position[2],
                                   matrix);
    matrix_rotate_y_radians_in(matrix, piece->angles[1]);
    matrix_rotate_z_radians_in(matrix, piece->angles[2]);
    matrix_rotate_x_radians_in(matrix, piece->angles[0]);
    matrix_translate_xyz_in_y_held(-parameters->position[0],
                                   -parameters->position[1],
                                   -parameters->position[2], matrix);
}
