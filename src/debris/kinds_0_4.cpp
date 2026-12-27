// the debris kinds at indexes 0 to 4 of the starts' and the steps' tables,
// and the three draws. their pieces spread, fly toward the camera or
// outward, and fall, bounce or settle on a side, some with puffs and drifts

#include <stdlib.h>
#include "camera/view.h"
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
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/drift.h"
#include "object/state.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// the count and the limit that the drifting steps give drifts_start
#define DRIFTING_DRIFTS 3
#define DRIFTING_MOVE_LIMIT 20

void debris_start_spread(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0];
    piece->velocity.y =
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * parameters->velocity[1];
    piece->velocity.z = (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0];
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
    piece->position.x += piece->velocity.x;
    piece->position.y += piece->velocity.y;
    piece->position.z += piece->velocity.z;
    debris_piece_turn(piece, parameters);
}

void debris_start_toward_camera(int index, unsigned int number,
                                DebrisParameters *parameters, DebrisSet *set,
                                DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    float life = parameters->life;
    piece->life = FLOAT_WORD(life / frame_step);
    piece->moving = 1;
    if (pass->way_kept != DEBRIS_WAY_KEPT) {
        pass->way.x = camera.position.x - camera.target.x;
        pass->way.y = camera.position.y - camera.target.y;
        pass->way.z = camera.position.z - camera.target.z;
        vector_set_length(&pass->way, &pass->way, parameters->velocity[2]);
    }
    piece->velocity.x = (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0];
    piece->velocity.y = RANDOM_FRACTION() * parameters->velocity[1];
    piece->velocity.z = (RANDOM_FRACTION() - 0.5F) * parameters->velocity[0];
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    piece->velocity.x +=
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * pass->way.x;
    piece->velocity.y +=
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * pass->way.y;
    piece->velocity.z +=
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * pass->way.z;
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[2]);
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    piece->position.x += piece->velocity.x;
    piece->position.y += piece->velocity.y;
    piece->position.z += piece->velocity.z;
    debris_piece_turn(piece, parameters);
}

void debris_step_fall(int index, unsigned int number,
                      DebrisParameters *parameters, DebrisSet *set,
                      DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->life > 0) {
        if (piece->age >= piece->life) {
            return;
        }
        piece->age++;
    }
    piece->position.x += piece->velocity.x;
    piece->position.y += piece->velocity.y;
    piece->position.z += piece->velocity.z;
    piece->velocity.y -= frame_step * DEBRIS_FALL;
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}

void debris_start_outward_relay(int index, unsigned int number,
                                DebrisParameters *parameters, DebrisSet *set,
                                DebrisPiece *piece, DebrisPass *pass)
{
    debris_start_outward(index, number, parameters, set, piece, pass);
}

// debris_start_outward_drifting gives drifts_start a velocity of up to half
// this either way in x and z
#define OUTWARD_DRIFT_SPREAD 0.2F

void debris_start_outward_drifting(int index, unsigned int number,
                                   DebrisParameters *parameters, DebrisSet *set,
                                   DebrisPiece *piece, DebrisPass *pass)
{
    debris_start_outward(index, number, parameters, set, piece, pass);
    Vector velocity;
    velocity.x = (random_fraction() - 0.5F) * OUTWARD_DRIFT_SPREAD;
    velocity.y = piece->velocity.y;
    velocity.z = (random_fraction() - 0.5F) * OUTWARD_DRIFT_SPREAD;
    drifts_start(&piece->position.x, steps_per_second * 2, debris_drift_count,
                 DRIFT_DRAGGED, &velocity.x);
}

void debris_step_settle_side(int index, unsigned int number,
                             DebrisParameters *parameters, DebrisSet *set,
                             DebrisPiece *piece, DebrisPass *pass)
{
    debris_settle_side(index, number, parameters, set, piece, pass);
}

void debris_step_bounce_drifting(int index, unsigned int number,
                                 DebrisParameters *parameters, DebrisSet *set,
                                 DebrisPiece *piece, DebrisPass *pass)
{
    ObjectState *state = &object_states[units[index].record];
    debris_step_bounce_puffing(index, number, parameters, set, piece, pass);
    // @bug logic: expired pieces still spawn drifts after they stop drawing
    if (state->move_steps < DEBRIS_EARLY_STEPS && (rand() & 3) == 0) {
        drifts_start(&piece->position.x, DRIFTING_MOVE_LIMIT, DRIFTING_DRIFTS,
                     DRIFT_DRAGGED, 0);
    }
}

void debris_step_settle_side_drifting(int index, unsigned int number,
                                      DebrisParameters *parameters,
                                      DebrisSet *set, DebrisPiece *piece,
                                      DebrisPass *pass)
{
    ObjectState *state = &object_states[units[index].record];
    debris_settle_side(index, number, parameters, set, piece, pass);
    // @bug logic: expired pieces still spawn drifts after they stop drawing
    if (state->move_steps < DEBRIS_EARLY_STEPS && (rand() & 1) == 0) {
        drifts_start(&piece->position.x, DRIFTING_MOVE_LIMIT, DRIFTING_DRIFTS,
                     DRIFT_DRAGGED, 0);
    }
}

void debris_start_outward(int index, unsigned int number,
                          DebrisParameters *parameters, DebrisSet *set,
                          DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    piece->velocity.x = parameters->position[0] * parameters->velocity[0];
    piece->velocity.y = 0.0F;
    piece->velocity.z = parameters->position[2] * parameters->velocity[0];
    vector_set_length(&piece->velocity, &piece->velocity,
                      parameters->velocity[0] * DEBRIS_SPEED_SHARE);
    piece->velocity.y = parameters->velocity[1];
    // @hack spelling: each scale has - 0.5F + 1.0F, which combines to + 0.5F.
    // lift is drawn before x *= frame_step, though the draw can follow it
    piece->velocity.x *= RANDOM_FRACTION() - 0.5F + 1.0F;
    float lift = (RANDOM_FRACTION() + (number & 3)) * DEBRIS_LIFT;
    piece->velocity.x *= frame_step;
    float_add(&piece->velocity.y, lift);
    piece->velocity.y *= frame_step;
    piece->velocity.z *= (RANDOM_FRACTION() - 0.5F + 1.0F) * frame_step;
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

void debris_step_bounce_puffing(int index, unsigned int number,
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
        // @hack type: the group kind is read as the low byte of surface.
        // surface & SURFACE_GROUP_KIND selects it by name
        if ((unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            met = 0;
        }
        if (met) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            // @hack spelling: the push scale is in parentheses and multiplied
            // by -1.0F. a leading minus also negates it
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

#define FADE_OVER_THIRD 3.0F
#define FADE_OVER_HALF 2.0F

// fade the node of a piece with a life. a rate of n fades it over the last nth
// of the life
//
// @hack link: piece_fade is forced in line rather than marked inline. this
// keeps its body in the draws
static __forceinline void piece_fade(const DebrisPiece *piece, ModelNode *node,
                                     float rate)
{
    if (piece->life > 0) {
        float alpha = (piece->life - piece->age) * rate / piece->life;
        // @hack redundant: this store, which the clamped one overwrites
        node->alpha = alpha;
        node->alpha = alpha < 1.0F ? alpha : 1.0F;
    }
}

void debris_draw_on_current(int index, unsigned int number,
                            DebrisParameters *parameters, DebrisSet *set,
                            DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->life > 0 && piece->age >= piece->life) {
        return;
    }
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    ModelNode *node = piece->node;
    Matrix *matrix = node->matrix;
    Model *model = set->owner->unit->model;
    matrix_translate_xyz(piece->position.x, piece->position.y,
                         piece->position.z);
    matrix_rotate_z_radians(piece->angles[2]);
    matrix_rotate_x_radians(piece->angles[0]);
    matrix_rotate_y_radians(piece->angles[1]);
    matrix_current_get(matrix);
    piece_fade(piece, node, FADE_OVER_THIRD);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    matrix_load(&saved);
}

void debris_draw_on_base(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->life > 0 && piece->age >= piece->life) {
        return;
    }
    ObjectState *state = set->owner;
    ModelNode *node = piece->node;
    Matrix *matrix = node->matrix;
    Model *model = state->unit->model;
    matrix_base_get(matrix);
    floats3_copy(&matrix->m[12], &piece->position.x);
    matrix_rotate_z_radians_in(matrix, piece->angles[2]);
    matrix_rotate_x_radians_in(matrix, piece->angles[0]);
    matrix_rotate_y_radians_in(matrix, piece->angles[1]);
    piece_fade(piece, node, FADE_OVER_HALF);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
}

void debris_draw_as_stepped(int index, unsigned int number,
                            DebrisParameters *parameters, DebrisSet *set,
                            DebrisPiece *piece, DebrisPass *pass)
{
    if (piece->life > 0 && piece->age >= piece->life) {
        return;
    }
    ModelNode *node = piece->node;
    Model *model = set->owner->unit->model;
    piece_fade(piece, node, FADE_OVER_HALF);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
}
