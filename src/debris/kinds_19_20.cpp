// the debris starts and steps at indexes 19 and 20 of debris_starts and
// debris_steps, and the particle list that feature kind 32 takes for
// debris_start_scatter_emitting

#include <stdlib.h>
#include "collision/mesh.h"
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
#include "object/feature.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// the list debris_start_scatter_emitting emits onto, null while no
// debris_scatter_feature_take holds it
ParticleList *debris_scatter_list = 0;

// how many takes of debris_scatter_list are not yet released
int debris_scatter_list_takes = 0;

void debris_step_settle(int index, unsigned int number,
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
        vector_copy3(&from, &piece->position);
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        unsigned char met = probe_segment(unit, &from.x, &to.x, &hit, &normal,
                                          &distance, &surface);
        // @hack type: compare the low byte of surface as the group kind.
        // surface & SURFACE_GROUP_KIND yields that value
        if ((unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            met = 0;
        }
        if (met) {
            Vector push;
            Vector slide;
            Vector slid;
            Vector bounced;
            float into = vector_dot_inline(&normal, &piece->velocity) * -1.0F;
            vector_scale(&push, &normal, into);
            vector_add(&slide, &push, &piece->velocity);
            vector_scale(&slid, &slide, parameters->friction);
            vector_scale(&bounced, &push, parameters->bounce);
            vector_add(&piece->velocity, &slid, &bounced);
            if (vector_length_squared(&piece->velocity) <
                DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                float margin = debris_settle_margin - parameters->friction;
                // @bug logic: slid is slide times friction. the speed cancels
                // out, so only friction determines whether the piece can ever
                // settle
                if (vector_length_squared(&slid) * (margin * margin) >
                    vector_length_squared(&slide)) {
                    piece->moving = 0;
                }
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
            float placed_y = parameters->height + piece->position.y;
            piece->position.y = placed_y;
            if (vector_dot_inline(&piece->velocity, &piece->velocity) >
                    DEBRIS_PUFF_SPEED_SQUARED &&
                (rand() & 3) == 0) {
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
            piece->velocity.y -= ((frame_step * DEBRIS_FALL));
        }
        piece->angles[0] += piece->spins[0];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] += piece->spins[2];
    } else {
        const float *angles = piece->angles;
        piece->spins[0] = spin_pull_to_half_turns(
            angles[0], piece->spins[0], DEBRIS_PULL(parameters->spins[0]),
            DEBRIS_PULL_REBOUND);
        piece->spins[1] =
            speed_damp(piece->spins[1], DEBRIS_PULL(parameters->spins[1]),
                       DEBRIS_SPIN_DAMP);
        piece->spins[2] = spin_pull_to_half_turns(
            piece->angles[2], piece->spins[2],
            DEBRIS_PULL(parameters->spins[2]), DEBRIS_PULL_REBOUND);
        piece->angles[0] += piece->spins[0];
        // @hack spelling: sum about_z before angles[1] gains its spin, then
        // store the sum in angles[2]. piece->angles[2] += piece->spins[2] can
        // follow the angles[1] update and do both steps
        float about_z = angles[2] + piece->spins[2];
        piece->angles[1] += piece->spins[1];
        piece->angles[2] = about_z;
    }
}

void debris_start_outward_per_axis(int index, unsigned int number,
                                   DebrisParameters *parameters, DebrisSet *set,
                                   DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->position[0] * parameters->velocity[0];
    piece->velocity.y = 0.0F;
    piece->velocity.z = parameters->position[2] * parameters->velocity[2];
    vector_set_length(&piece->velocity, &piece->velocity,
                      parameters->velocity[0] * DEBRIS_SPEED_SHARE);
    piece->velocity.y = parameters->velocity[1];
    // @hack spelling: each scale has - 0.5F + 1.0F rather than + 0.5F. the lift
    // is drawn before x *= frame_step rather than after it, and added by
    // float_add rather than y +=
    piece->velocity.x *= RANDOM_FRACTION() - 0.5F + 1.0F;
    float lift = (RANDOM_FRACTION() + (number & 3)) * DEBRIS_LIFT;
    piece->velocity.x *= frame_step;
    float_add(&piece->velocity.y, lift);
    piece->velocity.y *= frame_step;
    piece->velocity.z =
        (random_fraction() - 0.5F + 1.0F) * piece->velocity.z * frame_step;
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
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

// the alpha a particle of the scatter's list fades in to. it holds there
// until the middle of its life
#define SCATTER_ALPHA 0.95F
// a particle's alpha as it fades in is this times the share of its life gone
#define SCATTER_FADE_IN 4.0F
// particle growth per axis per step
#define SCATTER_GROWTH 0.06F
// the share of its velocity a particle keeps each step
#define SCATTER_KEEP 0.995F

// at mid-life, a particle's alpha drops to 0.5. from there it fades to 0
void debris_scatter_particle_step(ParticleList *list, Particle *particle)
{
    float alpha;
    if (particle->life / 2 > particle->signed_age) {
        alpha = particle->age * (1.0F / particle->life) * SCATTER_FADE_IN;
    } else {
        alpha = 1.0F - particle->age * (1.0F / particle->life);
    }
    if (alpha > SCATTER_ALPHA) {
        alpha = SCATTER_ALPHA;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->size.x += SCATTER_GROWTH;
    particle->size.y += SCATTER_GROWTH;
    particle->size.z += SCATTER_GROWTH;
    particle->velocity.x *= SCATTER_KEEP;
    particle->velocity.y *= SCATTER_KEEP;
    particle->velocity.z *= SCATTER_KEEP;
}

int *debris_scatter_feature_take(int index, int *feature)
{
    if (!debris_scatter_list) {
        debris_scatter_list =
            particle_list_take(units[index].model, PARTICLE_DRAW_ANIMATED,
                               debris_scatter_particle_step, 0);
        // @bug memory: particle_list_take returns null where every list is
        // taken. the stores of wind and meshes_end below then write through
        // null
        //
        // @hack redundant: both stores. wind is already 0. particle_list_step
        // reads meshes_end only for a particle with meshes. each particle
        // debris_start_scatter_emitting emits has meshes 0
        debris_scatter_list->wind = 0.0F;
        debris_scatter_list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    debris_scatter_list_takes++;
    return feature + FEATURE_WORDS;
}

int *debris_scatter_feature_release(int index, int *feature)
{
    if (debris_scatter_list_takes > 0 && --debris_scatter_list_takes == 0) {
        if (debris_scatter_list) {
            particle_list_free(debris_scatter_list);
        }
        debris_scatter_list = 0;
    }
    return feature + FEATURE_WORDS;
}

// a particle that debris_start_scatter_emitting emits lives SCATTER_LIFE
// steps. it draws mesh SCATTER_MESH of the object's model. it starts scaled
// by SCATTER_SIZE
#define SCATTER_LIFE 60
#define SCATTER_MESH 20
#define SCATTER_SIZE 8.0F
// a particle starts at the piece's position moved along x and z by up to
// SCATTER_REACH times the piece's velocity. its velocity on each axis is up
// to SCATTER_VELOCITY_SHARE times the piece's
#define SCATTER_REACH 4.0F
#define SCATTER_VELOCITY_SHARE 0.2F
// a particle spins about z by up to half this either way, in radians a step
#define SCATTER_SPIN (TURN_RADIANS / 40)

void debris_start_scatter_emitting(int index, unsigned int number,
                                   DebrisParameters *parameters, DebrisSet *set,
                                   DebrisPiece *piece, DebrisPass *pass)
{
    Unit *unit = &units[index];
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x =
        (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0] * 2.0F;
    // @hack redundant: a 0 in y, which parameters->velocity[1] overwrites
    piece->velocity.y = 0.0F;
    piece->velocity.z =
        (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0] * 2.0F;
    piece->velocity.y = parameters->velocity[1];
    // @hack spelling: write each scale with - 0.5F + 1.0F though + 0.5F covers
    // both terms. y writes out its fraction rather than call random_fraction()
    piece->velocity.x *= RANDOM_FRACTION() - 0.5F + 1.0F;
    piece->velocity.y += (rand() / (RAND_MAX + 1.0F) + (number & 3)) *
                         parameters->scale * DEBRIS_LIFT;
    piece->velocity.z *= random_fraction() - 0.5F + 1.0F;
    if (0.0F == parameters->scale) {
        if (parameters->position[0] * piece->velocity.x < 0.0F) {
            piece->velocity.x *= -1.0F;
        }
        float position_z = parameters->position[2];
        if (position_z * piece->velocity.z < 0.0F) {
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
    if (debris_scatter_list) {
        Vector spread = {0.0F};
        Particle particle;
        particle_reset(&particle);
        particle.life = SCATTER_LIFE;
        // @hack redundant: trail_count, unread by this list's step and draw
        particle.trail_count = 0;
        // @hack redundant: color set to what particle_reset set it to
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.0F;
        particle.model = unit->model;
        // @hack redundant: alpha set to what particle_reset set it to
        particle.alpha = 1.0F;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.mesh = SCATTER_MESH;
        particle.size.x = particle.size.y = particle.size.z = SCATTER_SIZE;
        particle.position.x =
            piece->velocity.x * random_fraction() * SCATTER_REACH +
            piece->position.x;
        particle.position.y = piece->position.y;
        particle.position.z =
            piece->velocity.z * random_fraction() * SCATTER_REACH +
            piece->position.z;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * SCATTER_SPIN;
        particle.velocity.x =
            piece->velocity.x * random_fraction() * SCATTER_VELOCITY_SHARE;
        particle.velocity.y =
            piece->velocity.y * random_fraction() * SCATTER_VELOCITY_SHARE;
        particle.velocity.z =
            piece->velocity.z * random_fraction() * SCATTER_VELOCITY_SHARE;
        // @hack redundant: piece_number, unread by this list's step and draw
        particle.piece_number = number;
        particle_emit(debris_scatter_list, &particle, &spread.x);
    }
}

void debris_step_stage_puffing_side(int index, unsigned int number,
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
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                DEBRIS_PULL_REBOUND);
            vector_copy3(&piece->position, &hit);
            piece->position.y += parameters->height;
            if (vector_dot_inline(&piece->velocity, &piece->velocity) >
                    DEBRIS_PUFF_SPEED_SQUARED &&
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
        piece->spins[0] =
            speed_damp(piece->spins[0], DEBRIS_PULL(parameters->spins[0]),
                       DEBRIS_SPIN_DAMP);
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
