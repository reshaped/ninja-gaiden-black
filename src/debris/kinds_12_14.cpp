// the debris kinds at indexes 12 to 14 of debris_starts and debris_steps,
// and the two particle lists that debris_step_bounce_trailing leaves its
// trails on. an object's feature of kind 22 takes the lists and releases
// them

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
#include "model/node.h"
#include "object/feature.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// a piece's number picks one of the trails' particle lists
#define TRAIL_LISTS 2
// debris_trail_particle_step uses this mesh to distinguish trail particles from
// the particles they shed
#define TRAIL_MESH 3

static inline float length_xy_parenthesized(const Vector *v)
{
    float result = sqrt((v->x * v->x) + (v->y * v->y));
    return result;
}

// the trails' lists. each is null while no feature of kind 22 holds it
ParticleList *debris_trail_lists[TRAIL_LISTS] = {0};

// how many of kind 22's takes of each list are not yet released
int debris_trail_list_takes[TRAIL_LISTS] = {0};

void debris_start_tilted(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->velocity[0] * parameters->velocity[0];
    piece->velocity.y = 0.0F;
    piece->velocity.z = parameters->velocity[0] * parameters->velocity[0];
    vector_set_length(&piece->velocity, &piece->velocity,
                      parameters->velocity[0] * DEBRIS_SPEED_SHARE);
    piece->velocity.y = parameters->velocity[1];
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_push_base();
    matrix_rotate_y(number * (ANGLE_TURN / 8) & (ANGLE_TURN - 1));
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
    if ((rand() & 1) == 0) {
        debris_piece_puff(piece);
    }
}

void debris_step_stage_puffing_half(int index, unsigned int number,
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
                (rand() & 1) == 0) {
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

// the z of the direction a piece of debris_start_fan flies along
#define FAN_DIRECTION_Z 1.5F

void debris_start_fan(int index, unsigned int number,
                      DebrisParameters *parameters, DebrisSet *set,
                      DebrisPiece *piece, DebrisPass *pass)
{
    Vector *position = &piece->position;
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->position.x =
        (rand() / (RAND_MAX + 1.0F) - 0.5F) * debris_fan_spread +
        parameters->position[0];
    piece->position.y =
        (rand() / (RAND_MAX + 1.0F) - 0.5F) * debris_fan_spread +
        parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    piece->velocity.x = debris_fan_scale_x * piece->position.x;
    piece->velocity.y = piece->position.y * debris_fan_scale_y;
    piece->velocity.z = FAN_DIRECTION_Z;
    vector_normalize(&piece->velocity, &piece->velocity);
    vector_set_length(&piece->velocity, &piece->velocity,
                      debris_fan_speed / (length_xy_parenthesized(position) +
                                          debris_fan_falloff));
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
    if ((rand() & 3) == 0) {
        debris_piece_puff(piece);
    }
}

// debris_start_spread_by_unit_number picks a heading by the object's
// Unit.number for these meshes, and debris_step_stage_carrying_part carries
// part 0 for them
#define DEBRIS_FIRST_MESHES 3
// heading n is n times 5 / 16 of a turn
#define SPREAD_HEADINGS 3

void debris_start_spread_by_unit_number(int index, unsigned int number,
                                        DebrisParameters *parameters,
                                        DebrisSet *set, DebrisPiece *piece,
                                        DebrisPass *pass)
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
    // @hack spelling: each arm repeats the matrix push, the turn about x
    // and the velocity turn. one push can precede the test, with both
    // turns after it
    if (parameters->mesh < DEBRIS_FIRST_MESHES) {
        matrix_push_base();
        matrix_rotate_y(units[index].number % SPREAD_HEADINGS *
                        (ANGLE_TURN * 5 / 16));
        matrix_rotate_x(rand() & (ANGLE_TURN / 4 - 1));
        matrix_transform_direction(&matrix_current, &piece->velocity.x,
                                   &piece->velocity.x);
    } else {
        matrix_push_base();
        matrix_rotate_y(rand() * 2 & (ANGLE_TURN - 1));
        matrix_rotate_x(rand() & (ANGLE_TURN / 4 - 1));
        matrix_transform_direction(&matrix_current, &piece->velocity.x,
                                   &piece->velocity.x);
    }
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

void debris_step_stage_carrying_part(int index, unsigned int number,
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
    if (parameters->mesh < DEBRIS_FIRST_MESHES && unit->move != 7 &&
        unit->move != 13 && unit->move != 19) {
        matrix_stack_push();
        matrix_load_at(unit->matrices, unit->position);
        matrix_invert_rigid();
        matrix_product(&matrix_current, piece->node->matrix, &matrix_current);
        matrix_current_get(&unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_pop(1);
    }
}

// the most alpha a particle of the trails' lists takes
#define TRAIL_ALPHA 0.5F
// a particle's alpha as it fades in is this times the share of its life gone
#define TRAIL_FADE_IN 4.0F
// particle growth per axis per step
#define TRAIL_GROWTH 0.06F
// a particle that debris_trail_particle_step sheds lives TRAIL_SHED_LIFE
// steps. it draws TRAIL_SHED_MESH of the object's model. it spins about z by
// up to half of TRAIL_SHED_SPIN either way, in radians a step
#define TRAIL_SHED_LIFE 60
#define TRAIL_SHED_MESH 4
#define TRAIL_SHED_SPIN (TURN_RADIANS / 160)

extern "C" {
// hold TRAIL_ALPHA from one eighth of the lifetime to halfway, then fade out.
// at halfway, TRAIL_MESH spawns another particle at its position if the list
// selected by the piece number exists
void debris_trail_particle_step(ParticleList *list, Particle *particle)
{
    int life = particle->life;
    float alpha;
    if (life / 2 > particle->signed_age) {
        alpha = particle->age * (1.0F / life) * TRAIL_FADE_IN;
    } else {
        alpha = 1.0F - particle->age * (1.0F / life);
    }
    if (alpha > TRAIL_ALPHA) {
        alpha = TRAIL_ALPHA;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->size.x += TRAIL_GROWTH;
    particle->size.y += TRAIL_GROWTH;
    particle->size.z += TRAIL_GROWTH;
    if (particle->mesh == TRAIL_MESH && life * 2 / 4 == particle->signed_age &&
        debris_trail_lists[particle->piece_number % TRAIL_LISTS]) {
        Vector spread = {0.0F};
        Particle shed;
        particle_reset(&shed);
        // @hack redundant: size, alpha and color, and the velocity below, set
        // to what particle_reset set them to. trail_count is stored too,
        // though neither these lists' step nor their draw reads it
        shed.size.x = shed.size.y = shed.size.z = shed.alpha = 1.0F;
        shed.life = TRAIL_SHED_LIFE;
        shed.trail_count = 0;
        shed.color = OPAQUE_WHITE;
        shed.fall = 0.0F;
        shed.model = particle->model;
        shed.meshes = 0;
        shed.kind = 0;
        shed.faces_camera = 1;
        shed.mesh = TRAIL_SHED_MESH;
        vector_copy3(&shed.position, &particle->position);
        shed.angles.z = random_fraction() * TURN_RADIANS;
        shed.spin.z = (random_fraction() - 0.5F) * TRAIL_SHED_SPIN;
        shed.velocity.x = shed.velocity.y = shed.velocity.z = 0.0F;
        particle_emit(debris_trail_lists[particle->piece_number % TRAIL_LISTS],
                      &shed, &spread.x);
    }
}
}

int *debris_trails_feature_take(int index, int *feature)
{
    Unit *unit = &units[index];
    for (unsigned int i = 0; i < TRAIL_LISTS; i++) {
        if (!debris_trail_lists[i]) {
            debris_trail_lists[i] =
                particle_list_take(unit->model, PARTICLE_DRAW_ANIMATED,
                                   debris_trail_particle_step, 0);
            // @bug memory: if the list pool is full, particle_list_take returns
            // null and both stores dereference it
            //
            // @hack redundant: wind already starts at zero. particle_list_step
            // only reads meshes_end for particles with meshes, and these have
            // none
            debris_trail_lists[i]->wind = 0.0F;
            debris_trail_lists[i]->meshes_end = PARTICLE_MESHES_REMOVE;
        }
        debris_trail_list_takes[i]++;
    }
    return feature + FEATURE_WORDS;
}

int *debris_trails_feature_release(int index, int *feature)
{
    for (unsigned int i = 0; i < TRAIL_LISTS; i++) {
        if (debris_trail_list_takes[i] > 0 &&
            --debris_trail_list_takes[i] == 0) {
            if (debris_trail_lists[i]) {
                particle_list_free(debris_trail_lists[i]);
            }
            debris_trail_lists[i] = 0;
        }
    }
    return feature + FEATURE_WORDS;
}

// gravity for debris_step_bounce_trailing, in place of DEBRIS_FALL
#define TRAIL_FALL 0.006F
// the steps a particle of TRAIL_MESH lives
#define TRAIL_LIFE 30
// a particle of TRAIL_MESH spins about z by up to half of this either way, in
// radians a step
#define TRAIL_SPIN (TURN_RADIANS / 40)

void debris_step_bounce_trailing(int index, unsigned int number,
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
        // @hack type: wrap the surface word in a struct with a constructor,
        // though an unsigned short can hold it. under this compiler surface()
        // in the constructor leaves the word unset
        struct Contact {
            unsigned short surface[1];
            Contact() : surface()
            {
            }
        };
        Contact contact;

        if (0 == piece->age % 2 && debris_trail_lists[number % TRAIL_LISTS]) {
            Vector spread = {0.0F};
            Particle particle;
            particle_reset(&particle);
            // @hack redundant: size, alpha and color, and the velocity
            // below, set to what particle_reset set them to. trail_count is
            // stored too, though neither these lists' step nor their draw
            // reads it
            particle.size.x = particle.size.y = particle.size.z =
                particle.alpha = 1.0F;
            particle.life = TRAIL_LIFE;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.fall = 0.0F;
            particle.model = unit->model;
            particle.meshes = 0;
            particle.kind = 0;
            particle.faces_camera = 1;
            particle.mesh = TRAIL_MESH;
            particle.position.x = piece->position.x;
            particle.position.y = piece->position.y;
            particle.position.z = piece->position.z;
            particle.angles.z = (random_fraction() * TURN_RADIANS);
            particle.spin.z = ((random_fraction() - 0.5F) * TRAIL_SPIN);
            particle.velocity.x = particle.velocity.y = particle.velocity.z =
                0.0F;
            particle.piece_number = number;
            particle_emit(debris_trail_lists[number % TRAIL_LISTS], &particle,
                          &spread.x);
        }
        from.x = piece->position.x;
        from.y = piece->position.y;
        from.z = piece->position.z;
        vector_add(&to, &piece->position, &piece->velocity);
        from.y -= parameters->height;
        to.y -= parameters->height;
        const float *start = &from.x;
        const float *end = &to.x;
        Vector *hit_out = &hit;
        Vector *normal_out = &normal;
        float *distance_out = &distance;
        unsigned short *surface_out = &contact.surface[0];
        unsigned char met = probe_segment(unit, start, end, hit_out, normal_out,
                                          distance_out, surface_out);
        // @hack type: take the group kind from a cast of contact.surface[0]
        // to unsigned char. contact.surface[0] & SURFACE_GROUP_KIND also
        // isolates that byte
        if ((unsigned char)contact.surface[0] == GROUP_KIND_PASSED_OVER) {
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
            piece->velocity.y -= frame_step * TRAIL_FALL;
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
