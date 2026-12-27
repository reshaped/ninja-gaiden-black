// the debris starts at indexes 16 to 18 and 21 of debris_starts, and the
// steps at 16 to 18 of debris_steps

#include <math.h>
#include <stdlib.h>
#include "collision/mesh.h"
#include "collision/probe.h"
#include "debris/debris.h"
#include "debris/kinds.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "object/state.h"
#include "unit/unit.h"

void debris_start_scatter(int index, unsigned int number,
                          DebrisParameters *parameters, DebrisSet *set,
                          DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    // @hack redundant: the velocity's y stored 0, which
    // parameters->velocity[1] overwrites
    piece->velocity.x =
        ((rand() / (RAND_MAX + 1.0F)) - 0.5F) * parameters->velocity[0] * 2.0F;
    piece->velocity.y = 0.0F;
    piece->velocity.z =
        (rand() / (RAND_MAX + 1.0F) - 0.5F) * parameters->velocity[0] * 2.0F;
    piece->velocity.y = parameters->velocity[1];
    piece->velocity.x *= rand() / (RAND_MAX + 1.0F) - 0.5F + 1.0F;
    piece->velocity.y += (rand() / (RAND_MAX + 1.0F) + (number & 3)) *
                         parameters->scale * DEBRIS_LIFT;
    piece->velocity.z *= rand() / (RAND_MAX + 1.0F) - 0.5F + 1.0F;
    if (0.0F == parameters->scale) {
        if (parameters->position[0] * piece->velocity.x < 0.0F) {
            piece->velocity.x *= -1.0F;
        }
        if (parameters->position[2] * piece->velocity.z < 0.0F) {
            piece->velocity.z *= -1.0F;
        }
    }
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[2]);
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    debris_piece_turn(piece, parameters);
}

void debris_step_bounce(int index, unsigned int number,
                        DebrisParameters *parameters, DebrisSet *set,
                        DebrisPiece *piece, DebrisPass *pass)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    if (piece->moving == 1) {
        Vector from;
        Vector to;
        Vector hit;
        Vector normal;
        float distance;
        unsigned short surface;
        vector_copy3(&from, &piece->position);
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        unsigned char met = probe_segment(unit, &from.x, &to.x, &hit, &normal,
                                          &distance, &surface);
        // @hack type: the unsigned char cast reads the group kind from surface.
        // the expression surface & SURFACE_GROUP_KIND reads the same bits
        if ((unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            met = 0;
        }
        if (met) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            // @hack spelling: multiply the push scale by -1.0F and parenthesize
            // it. prefixing a minus also reverses the sign
            vector_scale(&push, &normal,
                         (vector_dot_inline(&normal, &normal) * along * -1.0F));
            vector_add(velocity, velocity, &push);
            vector_scale(velocity, velocity, parameters->friction);
            vector_scale(&push, &push, parameters->bounce);
            vector_add(velocity, velocity, &push);
            if (normal.y >= DEBRIS_GROUND_NORMAL_Y &&
                vector_dot(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                piece->moving = 0;
            }
            if (state->move_steps > DEBRIS_LATE_STEPS && (rand() & 0x1f) == 0) {
                piece->moving = 0;
            }
            piece->spins[0] = spin_pull_to_half_turns(
                piece->angles[0], piece->spins[0],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                DEBRIS_PULL_REBOUND);
            piece->spins[1] =
                speed_damp(piece->spins[1],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[2] = spin_pull_to_half_turns(
                piece->angles[2], piece->spins[2],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                DEBRIS_PULL_REBOUND);
            vector_copy3(&piece->position, &hit);
            piece->position.y += parameters->height;
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= parameters->scale * frame_step * DEBRIS_FALL;
        }
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
    } else {
        debris_piece_spins_pull(piece, parameters);
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
    }
}

void debris_step_bounce_puffing_early(int index, unsigned int number,
                                      DebrisParameters *parameters,
                                      DebrisSet *set, DebrisPiece *piece,
                                      DebrisPass *pass)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    if (piece->moving == 1) {
        Vector from;
        Vector to;
        Vector hit;
        Vector normal;
        float distance;
        unsigned short surface;
        vector_copy3(&from, &piece->position);
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        unsigned char met = probe_segment(unit, &from.x, &to.x, &hit, &normal,
                                          &distance, &surface);
        // @hack type: narrow surface to its low byte for the group kind.
        // surface & SURFACE_GROUP_KIND keeps those bits too
        if ((unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            met = 0;
        }
        if (met) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            // @hack spelling: the parenthesized push scale ends in * -1.0F. a
            // unary minus gives the same negation
            vector_scale(&push, &normal,
                         (vector_dot_inline(&normal, &normal) * along * -1.0F));
            vector_add(velocity, velocity, &push);
            vector_scale(velocity, velocity, parameters->friction);
            vector_scale(&push, &push, parameters->bounce);
            vector_add(velocity, velocity, &push);
            if (normal.y >= DEBRIS_GROUND_NORMAL_Y &&
                vector_dot(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                piece->moving = 0;
            }
            if (state->move_steps > DEBRIS_LATE_STEPS && (rand() & 0x1f) == 0) {
                piece->moving = 0;
            }
            piece->spins[0] = spin_pull_to_half_turns(
                piece->angles[0], piece->spins[0],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                DEBRIS_PULL_REBOUND);
            piece->spins[1] =
                speed_damp(piece->spins[1],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[2] = spin_pull_to_half_turns(
                piece->angles[2] - QUARTER_TURN_RADIANS, piece->spins[2],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                DEBRIS_PULL_REBOUND);
            vector_copy3(&piece->position, &hit);
            piece->position.y += parameters->height;
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= parameters->scale * frame_step * DEBRIS_FALL;
        }
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
        if (state->move_steps < DEBRIS_EARLY_STEPS &&
            rand() % debris_early_puff_chance == 0) {
            debris_piece_puff(piece);
        }
    } else {
        piece->spins[0] = spin_pull_to_half_turns(
            piece->angles[0], piece->spins[0],
            DEBRIS_PULL(parameters->spins[0]), DEBRIS_PULL_REBOUND);
        piece->spins[1] =
            speed_damp(piece->spins[1], DEBRIS_PULL(parameters->spins[1]),
                       DEBRIS_SPIN_DAMP);
        piece->spins[2] = spin_pull_to_half_turns(
            piece->angles[2] - QUARTER_TURN_RADIANS, piece->spins[2],
            DEBRIS_PULL(parameters->spins[2]), DEBRIS_PULL_REBOUND);
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
    }
}

void debris_start_thrown(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[0];
    piece->velocity.y =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[1];
    piece->velocity.z =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[2];
    piece->velocity.w = 0.0F;
    piece->spins[0] = radians_from_degrees(parameters->spins[0]);
    piece->spins[1] = radians_from_degrees(parameters->spins[1]);
    piece->spins[2] = radians_from_degrees(parameters->spins[2]);
    piece->position.x = parameters->position[0];
    piece->position.y = parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    piece->angles[0] = radians_from_degrees(parameters->angles[0]);
    piece->angles[1] = radians_from_degrees(parameters->angles[1]);
    piece->angles[2] = radians_from_degrees(parameters->angles[2]);
}

void debris_start_tumbling(int index, unsigned int number,
                           DebrisParameters *parameters, DebrisSet *set,
                           DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[0];
    piece->velocity.y =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[1];
    piece->velocity.z =
        ((random_fraction() + 1.0F) * 0.5F) * parameters->velocity[2];
    piece->velocity.w = 0.0F;
    piece->spins[0] =
        ((parameters->spins[0] * TURN_RADIANS) * (1.0F / TURN_DEGREES)) *
        ((random_fraction() + 1.0F) * 0.5F);
    piece->spins[1] =
        ((parameters->spins[1] * TURN_RADIANS) * (1.0F / TURN_DEGREES)) *
        (random_fraction() - 0.5F);
    piece->spins[2] =
        ((parameters->spins[2] * TURN_RADIANS) * (1.0F / TURN_DEGREES)) *
        (random_fraction() - 0.5F);
    piece->position.x = parameters->position[0];
    piece->position.y = parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    piece->angles[0] = radians_from_degrees(parameters->angles[0]);
    piece->angles[1] = radians_from_degrees(parameters->angles[1]);
    piece->angles[2] = radians_from_degrees(parameters->angles[2]);
}

void debris_step_dragged(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    ObjectState *state = &object_states[units[index].record];
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    float step_time = frame_step;
    piece->position.x += step_time * piece->velocity.x;
    piece->position.y += step_time * piece->velocity.y;
    piece->position.z += step_time * piece->velocity.z;
    piece->angles[0] += step_time * piece->spins[0];
    piece->angles[1] += step_time * piece->spins[1];
    piece->angles[2] += step_time * piece->spins[2];
    piece->velocity.y += debris_drag_fall;
    piece->velocity.x *= parameters->scale;
    piece->velocity.y *= parameters->scale;
    piece->velocity.z *= parameters->scale;
    piece->spins[0] *= parameters->scale;
    piece->spins[1] *= parameters->scale;
    piece->spins[2] *= parameters->scale;
    float depth;
    Vector centre;
    matrix_transform_point(&matrix_current, &centre.x, &piece->position.x);
    centre.w = parameters->height;
    if (state->move_steps > debris_drag_delay) {
        Vector normal;
        if (probe_sphere_stage(0, &centre.x, 0, &normal, &depth, 0)) {
            // @bug logic: the bounce applies a world normal to local velocity
            // and position. rotating the object sends both the rebound and the
            // correction in the wrong direction
            float into = vector_dot_inline(&normal, &piece->velocity);
            into *= -1.0F;
            Vector across;
            vector_scale(&across, &normal, into);
            // @hack redundant: a read of across.y that nothing uses
            (void)across.y;
            Vector slide;
            vector_add(&slide, &piece->velocity, &across);
            Vector slid;
            vector_scale(&slid, &slide, parameters->friction);
            Vector rebound;
            vector_scale(&rebound, &across, parameters->bounce);
            vector_add(&piece->velocity, &slid, &rebound);
            vector_scale(&normal, &normal, depth);
            vector_add(&piece->position, &piece->position, &normal);
        }
    }
}

void debris_start_aimed_up(int index, unsigned int number,
                           DebrisParameters *parameters, DebrisSet *set,
                           DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    matrix_push_base();
    matrix_rotate_y(angle_from_degrees_by_reciprocal(debris_aim_up.heading));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(debris_aim_up.pitch));
    Vector direction;
    matrix_transform_direction(&matrix_current, &direction.x, &axis_y.x);
    matrix_pop(1);
    Vector offset;
    offset.x = parameters->position[0] - debris_aim_up.origin[0];
    offset.y = parameters->position[1] - debris_aim_up.origin[1];
    offset.z = parameters->position[2] - debris_aim_up.origin[2];
    float speed =
        debris_aim_up.strength /
        (sqrt(vector_dot_inline(&offset, &offset)) + debris_aim_up.falloff) *
        debris_aim_up.scale;
    piece->velocity.x =
        (debris_aim_up.spread * offset.x) + (direction.x * speed);
    piece->velocity.y = (debris_aim_up.spread * offset.y) +
                        (direction.y * speed) + debris_aim_up.rise;
    piece->velocity.z =
        (debris_aim_up.spread * offset.z) + (direction.z * speed);
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[2]);
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    debris_piece_turn(piece, parameters);
    if ((rand() & 3) == 0) {
        debris_piece_puff(piece);
    }
}
