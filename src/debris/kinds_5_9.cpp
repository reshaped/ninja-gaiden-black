// debris kinds 5 to 9 launch turned pieces, cones, rings, sprays and floating
// pieces. two bounce handlers share debris_settle_side

#include <math.h>
#include <stdlib.h>
#include "collision/probe.h"
#include "debris/debris.h"
#include "debris/kinds.h"
#include "effect/puff.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "object/state.h"
#include "scene/scene.h"
#include "unit/unit.h"

// the distance of v from the z axis
static inline float length_xy(const Vector *v)
{
    return sqrt(v->x * v->x + v->y * v->y);
}
// spin_pull_to_zero of the angle's distance from tilt, or from -tilt while
// the angle is below 0
static inline float spin_pull_to_tilt(float radians, float spin, float pull,
                                      float tilt)
{
    if (radians >= 0.0F) {
        return spin_pull_to_zero(radians - tilt, spin, pull,
                                 DEBRIS_PULL_REBOUND);
    }
    return spin_pull_to_zero(radians + tilt, spin, pull, DEBRIS_PULL_REBOUND);
}

// outward tilt at the midpoint of each edge, about 10 degrees in game angle
// units
#define CONE_EDGE_ANGLE 1820.0
// the speed of a debris_start_cone piece that starts on the object's z axis,
// for each unit of the parameters' velocity[2]
#define CONE_AXIS_SPEED 0.13F
// the scene in which debris_start_cone's pieces take debris_cone_lean and
// debris_cone_speed_gain. one start in 64 puffs in this scene alone
#define CONE_LEAN_SCENE 6

float debris_cone_strength = debris_cone_falloff * CONE_AXIS_SPEED;
float debris_cone_tangent = tan(CONE_EDGE_ANGLE * ANGLE_TO_RADIANS);

void debris_start_turned(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->velocity[0] * parameters->velocity[0];
    piece->velocity.y = 0.0F;
    piece->velocity.z = -parameters->velocity[0] * parameters->velocity[0];
    vector_set_length(&piece->velocity, &piece->velocity,
                      parameters->velocity[0] * DEBRIS_SPEED_SHARE);
    piece->velocity.y = parameters->velocity[1];
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_push(&units[index].matrices[0]);
    matrix_rotate_y(number * (ANGLE_TURN / 32) & (ANGLE_TURN - 1));
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    matrix_pop(1);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(0.5F, parameters->spins[2]);
    piece->spins[0] = (piece->spins[0] + DEBRIS_SPIN_X_BIAS) * frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    debris_piece_turn(piece, parameters);
    if ((rand() & 3) == 0) {
        debris_piece_puff(piece);
    }
}

void debris_step_stage_puffing(int index, unsigned int number,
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
    if (piece->moving == 1) {
        Vector from;
        Vector to;
        Vector hit;
        Vector normal;
        float distance;
        unsigned short surface;
        unsigned char stage;
        unsigned char stage_piece;
        Vector *position = &piece->position;
        from.x = position->x;
        from.y = position->y;
        from.z = position->z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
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
            float speed_squared =
                vector_dot_inline(&piece->velocity, &piece->velocity);
            if (speed_squared > DEBRIS_PUFF_SPEED_SQUARED) {
                debris_piece_puff(piece);
            }
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= frame_step * DEBRIS_FALL;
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

void debris_start_cone(int index, unsigned int number,
                       DebrisParameters *parameters, DebrisSet *set,
                       DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    Vector *position = &piece->position;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->position.x =
        (RANDOM_FRACTION() - 0.5F) * parameters->position[0] * 2.0F;
    piece->position.y =
        (rand() / (RAND_MAX + 1.0F) - 0.5F) * parameters->position[1] * 2.0F;
    piece->position.z = 0.0F;
    piece->position.w = 1.0F;
    // @bug arithmetic: a zero half-width or half-height puts the starting point
    // at zero on that axis. x then multiplies infinity by 0 and y divides 0 by
    // 0. either makes the velocity NaN
    piece->velocity.x =
        (debris_cone_tangent / parameters->position[0]) * piece->position.x;
    if (scene_current == CONE_LEAN_SCENE) {
        piece->velocity.x += debris_cone_lean;
    }
    piece->velocity.y =
        piece->position.y / parameters->position[1] * debris_cone_tangent;
    piece->velocity.z = 1.0F;
    vector_normalize(&piece->velocity, &piece->velocity);
    // @hack spelling: both arms repeat the call and differ only by the factor
    // debris_cone_speed_gain. one call can cover both
    if (scene_current == CONE_LEAN_SCENE) {
        vector_set_length(&piece->velocity, &piece->velocity,
                          debris_cone_strength * debris_cone_speed_gain *
                              parameters->velocity[2] /
                              (length_xy(position) + debris_cone_falloff));
    } else {
        vector_set_length(&piece->velocity, &piece->velocity,
                          debris_cone_strength * parameters->velocity[2] /
                              (length_xy(position) + debris_cone_falloff));
    }
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    matrix_transform_point(&matrix_current, &piece->position.x,
                           &piece->position.x);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(0.5F, parameters->spins[2]);
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_turn(piece, parameters);
    if (scene_current == CONE_LEAN_SCENE && (rand() & 0x3f) == 0) {
        debris_piece_puff(piece);
    }
}

#define WALL_LEAST_SPEED 0.02F

void debris_step_bounce_clear_of_objects(int index, unsigned int number,
                                         DebrisParameters *parameters,
                                         DebrisSet *set, DebrisPiece *piece,
                                         DebrisPass *pass)
{
    Unit *unit = &units[index];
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
        from.x = piece->position.x;
        from.y = piece->position.y;
        from.z = piece->position.z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        if (!probe_segment_objects(unit, &from.x, &to.x) &&
            probe_segment_stage(0, &from.x, &to.x, &hit, &normal, 0, 0)) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            vector_scale(&push, &normal,
                         vector_dot_inline(&normal, &normal) * along * -1.0F);
            vector_add(velocity, velocity, &push);
            vector_scale(velocity, velocity, parameters->friction);
            vector_scale(&push, &push, parameters->bounce);
            if (normal.y < DEBRIS_GROUND_NORMAL_Y) {
                // @bug arithmetic: neither length is tested for 0. a friction
                // or a bounce of 0 leaves a length of 0. scaled by
                // WALL_LEAST_SPEED / 0, it makes the velocity NaN
                float length = vector_length(velocity);
                if (length < WALL_LEAST_SPEED) {
                    vector_scale(velocity, velocity, WALL_LEAST_SPEED / length);
                }
                length = vector_length(&push);
                if (length < WALL_LEAST_SPEED) {
                    vector_scale(&push, &push, WALL_LEAST_SPEED / length);
                }
            }
            vector_add(velocity, velocity, &push);
            if (normal.y >= DEBRIS_GROUND_NORMAL_Y) {
                if (vector_dot(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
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
            }
            vector_copy3(&piece->position, &hit);
            piece->position.y += parameters->height;
        } else {
            vector_add(&piece->position, &piece->position, &piece->velocity);
            piece->velocity.y -= frame_step * DEBRIS_FALL;
        }
    } else {
        debris_piece_spins_pull(piece, parameters);
    }
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}

void debris_start_ring(int index, unsigned int number,
                       DebrisParameters *parameters, DebrisSet *set,
                       DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->velocity[0] * parameters->velocity[0];
    piece->velocity.y = 1.0F;
    piece->velocity.z = parameters->velocity[0] * parameters->velocity[0];
    vector_set_length(&piece->velocity, &piece->velocity,
                      parameters->velocity[0] * DEBRIS_SPEED_SHARE);
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_push_base();
    // @hack type: declare place as an unsigned char. an int also holds
    // its values
    unsigned char place;
    if (number < 4) {
        matrix_rotate_y(number * (ANGLE_TURN / 4) & (ANGLE_TURN - 1));
    } else if (number < 12) {
        place = number - 4;
        matrix_rotate_y(place * ANGLE_TURN / 8 + ANGLE_TURN / 8 &
                        (ANGLE_TURN - 1));
    } else {
        place = number - 12;
        place %= 4;
        matrix_rotate_y(place * ANGLE_TURN / 4 + ANGLE_TURN / 8 &
                        (ANGLE_TURN - 1));
    }
    matrix_rotate_x(rand() & (ANGLE_TURN / 4 - 1));
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    matrix_pop(1);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(0.5F, parameters->spins[2]);
    piece->spins[0] = (piece->spins[0] + DEBRIS_SPIN_X_BIAS) * frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    debris_piece_turn(piece, parameters);
    if ((rand() & 3) == 0) {
        debris_piece_puff(piece);
    }
}

void debris_step_stage_puffing_quarter(int index, unsigned int number,
                                       DebrisParameters *parameters,
                                       DebrisSet *set, DebrisPiece *piece,
                                       DebrisPass *pass)
{
    Unit *unit = &units[index];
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
        unsigned char stage;
        unsigned char stage_piece;
        Vector *position = &piece->position;
        from.x = position->x;
        from.y = position->y;
        from.z = position->z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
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
            float speed_squared =
                vector_dot_inline(&piece->velocity, &piece->velocity);
            if (speed_squared > DEBRIS_PUFF_SPEED_SQUARED &&
                (rand() & 3) == 0) {
                debris_piece_puff(piece);
            }
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= frame_step * DEBRIS_FALL;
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

#define SPRAY_SPEED 0.11F
// the height of the point that debris_start_spray's pieces fly away from
#define SPRAY_SOURCE_Y 1.0F

void debris_start_spray(int index, unsigned int number,
                        DebrisParameters *parameters, DebrisSet *set,
                        DebrisPiece *piece, DebrisPass *pass)
{
    // @hack redundant: an axis 0.15 long along x, which nothing reads
    Vector axis;
    axis.x = 1.0F;
    axis.y = 0.0F;
    axis.z = 0.0F;
    piece->age = 0;
    piece->life = 0;
    piece->moving = 1;
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(0.5F, parameters->spins[2]);
    piece->spins[0] = (piece->spins[0] + DEBRIS_SPIN_X_BIAS) * frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    piece->position.x =
        (RANDOM_FRACTION() - 0.5F) * 0.5F + parameters->position[0];
    piece->position.y =
        (RANDOM_FRACTION() - 0.5F) * 0.5F + parameters->position[1];
    piece->position.z =
        (RANDOM_FRACTION() - 0.5F) * 0.5F + parameters->position[2];
    piece->position.w = 1.0F;
    piece->velocity.x = piece->position.x * 1.1F;
    piece->velocity.y = (RANDOM_FRACTION() - 0.5F) * 0.3F +
                        (piece->position.y - SPRAY_SOURCE_Y);
    piece->velocity.z = piece->position.z * 1.1F;
    vector_set_length(&piece->velocity, &piece->velocity, SPRAY_SPEED);
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    vector_set_length(&axis, &axis, 0.15F);
    matrix_transform_point(&matrix_current, &piece->position.x,
                           &piece->position.x);
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    debris_piece_turn(piece, parameters);
    if (rand() % 6 == 0) {
        Vector puff_velocity;
        puff_velocity.x = piece->velocity.x * debris_puff.velocity_share;
        puff_velocity.y = piece->velocity.y * debris_puff.velocity_share;
        puff_velocity.z = piece->velocity.z * debris_puff.velocity_share;
        // @bug logic: scaling world position by 1.1 places the puff beyond the
        // piece. the gap grows with distance from the world origin
        Vector position;
        position.x = piece->position.x * 1.1F;
        position.y = piece->position.y * 1.1F;
        position.z = piece->position.z * 1.1F;
        puff_add(&position.x, &puff_velocity.x, debris_puff.alpha,
                 debris_puff.size, debris_puff.drag, debris_puff.rise,
                 debris_puff.life, debris_puff.fade_from);
    }
}

#define FLOAT_SPEED 0.13F

void debris_start_float(int index, unsigned int number,
                        DebrisParameters *parameters, DebrisSet *set,
                        DebrisPiece *piece, DebrisPass *pass)
{
    // @hack redundant: the unused x axis still consumes a random number for its
    // length, between 0.08 and 0.12
    Vector axis;
    axis.x = 1.0F;
    axis.y = 0.0F;
    axis.z = 0.0F;
    piece->age = 0;
    piece->life = 0;
    piece->moving = 1;
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(0.5F, parameters->spins[2]);
    piece->spins[0] += DEBRIS_SPIN_X_BIAS;
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    piece->position.x = parameters->position[0];
    piece->position.y = parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    piece->velocity.x = (RANDOM_FRACTION() - 0.5F) * 0.05F;
    float rise = RANDOM_FRACTION() * 0.05F;
    piece->velocity.y = rise + 0.05F;
    piece->velocity.z = (RANDOM_FRACTION() - 0.5F) * 0.05F;
    vector_set_length(&piece->velocity, &piece->velocity, FLOAT_SPEED);
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    vector_set_length(&axis, &axis, random_around(0.1F, 0.04F));
    matrix_transform_point(&matrix_current, &piece->position.x,
                           &piece->position.x);
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    debris_piece_turn(piece, parameters);
    if ((rand() & 7) == 0) {
        debris_piece_puff(piece);
    }
}

void debris_step_stage_dragged(int index, unsigned int number,
                               DebrisParameters *parameters, DebrisSet *set,
                               DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->moving == 1) {
        Vector from;
        Vector to;
        Vector hit;
        Vector normal;
        vector_copy3(&from, &piece->position);
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        if (probe_segment_stage(0, &from.x, &to.x, &hit, &normal, 0, 0)) {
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
                vector_dot_inline(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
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
            vector_add(&piece->position, &piece->position, &piece->velocity);
            piece->velocity.x -= parameters->scale * piece->velocity.x;
            piece->velocity.y -= parameters->scale * piece->velocity.y;
            piece->velocity.z -= parameters->scale * piece->velocity.z;
            piece->velocity.y -= frame_step * DEBRIS_FALL;
        }
    } else {
        debris_piece_spins_pull(piece, parameters);
    }
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}

void debris_step_stage_tilted(int index, unsigned int number,
                              DebrisParameters *parameters, DebrisSet *set,
                              DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->moving == 1) {
        Vector from;
        Vector to;
        Vector hit;
        Vector normal;
        // @hack spelling: from reads *position, and hit is stored through
        // position, member by member without vector_copy3
        Vector *position = &piece->position;
        from.x = position->x;
        from.y = position->y;
        from.z = position->z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        if (probe_segment_stage(0, &from.x, &to.x, &hit, &normal, 0, 0)) {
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
                vector_dot_inline(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                piece->moving = 0;
            }
            piece->spins[0] = spin_pull_to_tilt(
                piece->angles[0], piece->spins[0],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                radians_from_degrees(parameters->angles[0]));
            piece->spins[1] =
                speed_damp(piece->spins[1],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[2] = spin_pull_to_zero(
                piece->angles[2], piece->spins[2],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                DEBRIS_PULL_REBOUND);
            position->x = hit.x;
            position->y = hit.y;
            position->z = hit.z;
            piece->position.y += parameters->height;
            float speed_squared =
                vector_dot_inline(&piece->velocity, &piece->velocity);
            if (speed_squared > DEBRIS_PUFF_SPEED_SQUARED &&
                (rand() & 3) == 0) {
                // @hack spelling: debris_piece_puff written out, not called
                Vector puff_velocity;
                puff_velocity.x =
                    piece->velocity.x * debris_puff.velocity_share;
                puff_velocity.y =
                    piece->velocity.y * debris_puff.velocity_share;
                puff_velocity.z =
                    piece->velocity.z * debris_puff.velocity_share;
                puff_add(&piece->position.x, &puff_velocity.x,
                         debris_puff.alpha, debris_puff.size, debris_puff.drag,
                         debris_puff.rise, debris_puff.life,
                         debris_puff.fade_from);
            }
        } else {
            vector_add(&piece->position, &piece->position, &piece->velocity);
            piece->velocity.y -= frame_step * DEBRIS_FALL;
        }
    } else {
        piece->spins[0] =
            spin_pull_to_tilt(piece->angles[0], piece->spins[0],
                              DEBRIS_PULL(parameters->spins[0]),
                              radians_from_degrees(parameters->angles[0]));
        piece->spins[1] =
            speed_damp(piece->spins[1], DEBRIS_PULL(parameters->spins[1]),
                       DEBRIS_SPIN_DAMP);
        piece->spins[2] = spin_pull_to_zero(piece->angles[2], piece->spins[2],
                                            DEBRIS_PULL(parameters->spins[2]),
                                            DEBRIS_PULL_REBOUND);
    }
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}

// spin in degrees per step used to calculate the z pull in debris_settle_side
#define SETTLE_SIDE_PULL_DEGREES 10.0F

void debris_settle_side(int index, unsigned int number,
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
        unsigned char stage;
        unsigned char stage_piece;
        Vector *position = &piece->position;
        from.x = position->x;
        from.y = position->y;
        from.z = position->z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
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
            if (state->move_steps > DEBRIS_LATE_STEPS && (rand() & 0x1f) == 0) {
                piece->moving = 0;
            }
            piece->spins[0] =
                speed_damp(piece->spins[0],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[1] =
                speed_damp(piece->spins[1],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                           DEBRIS_SPIN_DAMP);
            piece->spins[2] = spin_pull_to_half_turns(
                piece->angles[2] - QUARTER_TURN_RADIANS, piece->spins[2],
                frame_step * (SETTLE_SIDE_PULL_DEGREES * TURN_RADIANS /
                              TURN_DEGREES / DEBRIS_PULL_STEPS),
                DEBRIS_PULL_REBOUND);
            vector_copy3(&piece->position, &hit);
            piece->position.y += parameters->height;
            float speed_squared =
                vector_dot_inline(&piece->velocity, &piece->velocity);
            if (speed_squared > DEBRIS_PUFF_SPEED_SQUARED &&
                (rand() & 3) == 0) {
                // @hack spelling: debris_piece_puff written out, not called
                Vector puff_velocity;
                puff_velocity.x =
                    piece->velocity.x * debris_puff.velocity_share;
                puff_velocity.y =
                    piece->velocity.y * debris_puff.velocity_share;
                puff_velocity.z =
                    piece->velocity.z * debris_puff.velocity_share;
                puff_add(&piece->position.x, &puff_velocity.x,
                         debris_puff.alpha, debris_puff.size, debris_puff.drag,
                         debris_puff.rise, debris_puff.life,
                         debris_puff.fade_from);
            }
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= frame_step * DEBRIS_FALL;
        }
    } else {
        piece->spins[0] =
            speed_damp(piece->spins[0], DEBRIS_PULL(parameters->spins[0]),
                       DEBRIS_SPIN_DAMP);
        piece->spins[1] =
            speed_damp(piece->spins[1], DEBRIS_PULL(parameters->spins[1]),
                       DEBRIS_SPIN_DAMP);
        piece->spins[2] = spin_pull_to_half_turns(
            piece->angles[2] - QUARTER_TURN_RADIANS, piece->spins[2],
            frame_step * (SETTLE_SIDE_PULL_DEGREES * TURN_RADIANS /
                          TURN_DEGREES / DEBRIS_PULL_STEPS),
            DEBRIS_PULL_REBOUND);
    }
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}
