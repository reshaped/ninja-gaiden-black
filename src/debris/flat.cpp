// the debris start and step at index 15 of debris_starts and debris_steps.
// their pieces are flat squares that rise, bounce off the stage by their
// lowest corner, and turn on toward lying flat once they rest

#include <math.h>
#include <new>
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
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/state.h"
#include "unit/unit.h"

// set the four corners of a flat piece about its centre, turned as its matrix
// turns. corners[2] and corners[3] lie opposite corners[0] and corners[1]
void flat_piece_corners(Vector *corners, float half_width, float half_height,
                        float about_x, float about_y, float about_z);

void debris_start_rising(int index, unsigned int number,
                         DebrisParameters *parameters, DebrisSet *set,
                         DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = FLOAT_WORD(parameters->life / frame_step);
    piece->moving = 1;
    // @hack spelling: velocity writes out its random draws but spin calls
    // random_fraction, although one spelling can serve both. parentheses wrap
    // the x fraction and the y and z products, though none are needed
    piece->velocity.x =
        ((rand() / (RAND_MAX + 1.0F)) - 0.5F) * parameters->velocity[0] * 2.0F;
    piece->velocity.y =
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * parameters->velocity[1];
    piece->velocity.z =
        ((rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F) * parameters->velocity[2];
    piece->velocity.x *= frame_step;
    piece->velocity.y *= frame_step;
    piece->velocity.z *= frame_step;
    matrix_transform_direction(&matrix_current, &piece->velocity.x,
                               &piece->velocity.x);
    piece->spins[0] = ((random_fraction() - 0.5F) *
                       radians_from_degrees(parameters->spins[0])) *
                      2.0F;
    piece->spins[1] = ((random_fraction() - 0.5F) *
                       radians_from_degrees(parameters->spins[1])) *
                      2.0F;
    piece->spins[2] = ((random_fraction() - 0.5F) *
                       radians_from_degrees(parameters->spins[2])) *
                      2.0F;
    piece->spins[0] *= frame_step;
    piece->spins[1] *= frame_step;
    piece->spins[2] *= frame_step;
    debris_piece_place(piece, parameters);
    // @bug logic: debris_piece_turn stores angles in z, x, y order. the flat
    // step applies them in x, y, z order, changing the orientation for
    // rotations about multiple axes
    debris_piece_turn(piece, parameters);
}

// the object's move_steps past which a wall pushes a moving piece out
#define FLAT_WALL_STEPS 10
// the factor a resting piece hands speed_damp for its spin about z
#define FLAT_REST_SPIN_DAMP 0.5F

void debris_step_flat(int index, unsigned int number,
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
    Vector now[4];
    Vector next[4];
    if (piece->moving) {
        Vector normal;
        float depth;
        int lowest = 0;
        flat_piece_corners(now, debris_flat_half_size, debris_flat_half_size,
                           piece->angles[0], piece->angles[1],
                           piece->angles[2]);
        flat_piece_corners(next, debris_flat_half_size, debris_flat_half_size,
                           piece->angles[0] + piece->spins[0],
                           piece->angles[1] + piece->spins[1],
                           piece->angles[2] + piece->spins[2]);
        for (int i = 1; i < 4; i++) {
            if (next[lowest].y > next[i].y) {
                lowest = i;
            }
        }
        // trace the corner that will end up lowest from its current position to
        // its next position
        Vector from;
        vector_copy3(&from, &now[lowest]);
        vector_add(&from, &piece->position, &from);
        Vector to;
        vector_copy3(&to, &next[lowest]);
        vector_add(&to, &piece->position, &to);
        vector_add(&to, &piece->velocity, &to);
        from.y -= parameters->height;
        to.y -= parameters->height;
        Vector hit;
        // @hack type: placement new wraps a single unsigned short in Contact.
        // this compiler leaves the surface word unset despite surface()
        struct Contact {
            unsigned short surface[1];
            Contact() : surface()
            {
            }
        };
        unsigned short slot;
        Contact *contact = new (&slot) Contact;
        const float *start = &from.x;
        const float *const &end = &to.x;
        unsigned char met = probe_segment_stage(unit, start, end, &hit, &normal,
                                                &depth, &contact->surface[0]);
        // @hack spelling: the group kind is tested before met. met && followed
        // by the kind test expresses the same condition
        //
        // @hack type: the group kind is read as the low byte of
        // contact->surface[0]. contact->surface[0] & SURFACE_GROUP_KIND selects
        // the same byte
        if ((unsigned char)contact->surface[0] != GROUP_KIND_PASSED_OVER &&
            met) {
            Vector *velocity = &piece->velocity;
            float along = vector_dot_inline(&normal, velocity);
            Vector push;
            // @hack spelling: the push scale is in parentheses and multiplied
            // by -1.0F. a leading minus also negates it
            vector_scale(
                &push, &normal,
                ((vector_dot_inline(&normal, &normal) * along) * -1.0F));
            vector_add(velocity, velocity, &push);
            vector_scale(velocity, velocity, parameters->friction);
            vector_scale(&push, &push, parameters->bounce);
            // the bounce is scaled by the cosine of the turn about x after the
            // step's spin, whatever the other two turns. a quarter turn about x
            // keeps none of it
            float upright = cosf(piece->angles[0] + piece->spins[0]);
            vector_scale(&push, &push,
                         upright >= 0.0F ? upright : 0.0F - upright);
            vector_add(velocity, velocity, &push);
            if (normal.y >= DEBRIS_GROUND_NORMAL_Y &&
                vector_dot_inline(velocity, velocity) <
                    DEBRIS_REST_SPEED * DEBRIS_REST_SPEED) {
                piece->moving = 0;
            }
            if (state->move_steps > DEBRIS_LATE_STEPS && (rand() & 0x1f) == 0) {
                piece->moving = 0;
            }
            // reflect the lowest corner's predicted height across the hit point
            // and place the piece around that corner
            //
            // @bug logic: reflecting only y leaves the corner and piece beyond
            // a wall after impact
            //
            // @hack spelling: end_point aliases &to through a pointer
            // reference. multiplication by -1.0F negates corner.y
            Vector *const &end_point = &to;
            Vector corner;
            vector_subtract(&corner, end_point, &hit);
            corner.y *= -1.0F;
            vector_add(&corner, &hit, &corner);
            if (!piece->moving) {
                corner.y = hit.y;
            }
            vector_subtract(&piece->position, &corner, &next[lowest]);
            piece->position.y += parameters->height;
            piece->angles[0] += piece->spins[0];
            piece->angles[1] += piece->spins[1];
            piece->angles[2] += piece->spins[2];
            piece->spins[0] = spin_pull_to_half_turns(
                piece->angles[0] - QUARTER_TURN_RADIANS, piece->spins[0],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                DEBRIS_PULL_REBOUND);
            piece->spins[1] = spin_pull_to_half_turns(
                piece->angles[1], piece->spins[1],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                DEBRIS_PULL_REBOUND);
            piece->spins[2] =
                speed_damp(piece->spins[2],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                           DEBRIS_SPIN_DAMP);
        } else {
            piece->position.x += piece->velocity.x;
            piece->position.y += piece->velocity.y;
            piece->position.z += piece->velocity.z;
            piece->velocity.y -= frame_step * DEBRIS_FALL;
            piece->angles[0] += piece->spins[0];
            piece->angles[1] += piece->spins[1];
            piece->angles[2] += piece->spins[2];
        }
        if (state->move_steps > FLAT_WALL_STEPS) {
            // the sphere's lowest point is as high as the highest corner
            Vector sphere;
            sphere.x = piece->position.x;
            sphere.y =
                (debris_flat_half_size - next[lowest].y) + piece->position.y;
            sphere.z = piece->position.z;
            sphere.w = debris_flat_half_size;
            if (probe_sphere_stage(0, &sphere.x, &hit, &normal, &depth, 0) &&
                normal.y <= DEBRIS_GROUND_NORMAL_Y) {
                Vector out;
                vector_scale(&out, &normal, depth);
                vector_add(&piece->position, &piece->position, &out);
                // @bug logic: the velocity's x is made 0 or more, whatever way
                // the wall faces. a piece that flies along +x keeps flying
                // into it, and each later step pushes it back out
                if (piece->velocity.x < 0.0F) {
                    piece->velocity.x *= -1.0F;
                }
            }
        }
    } else {
        float c = cosf(piece->angles[0]);
        float s = sinf(piece->angles[1]);
        if ((c >= 0.0F ? c : 0.0F - c) > debris_flat_tilt_limit ||
            (s >= 0.0F ? s : 0.0F - s) > debris_flat_tilt_limit) {
            int lowest = 0;
            flat_piece_corners(now, debris_flat_half_size,
                               debris_flat_half_size, piece->angles[0],
                               piece->angles[1], piece->angles[2]);
            flat_piece_corners(next, debris_flat_half_size,
                               debris_flat_half_size,
                               piece->angles[0] + piece->spins[0],
                               piece->angles[1] + piece->spins[1],
                               piece->angles[2] + piece->spins[2]);
            for (int i = 1; i < 4; i++) {
                if (now[lowest].y > now[i].y) {
                    lowest = i;
                }
            }
            // keep the lowest corner fixed unless rotation lifts it above the
            // centre. then place the opposite corner at the old height
            if (next[lowest].y <= 0.0F) {
                Vector delta;
                vector_subtract(&delta, &next[lowest], &now[lowest]);
                vector_subtract(&piece->position, &piece->position, &delta);
            } else {
                piece->position.y += (now[lowest].y + next[lowest].y);
            }
            piece->angles[0] += piece->spins[0];
            piece->angles[1] += piece->spins[1];
            piece->angles[2] += piece->spins[2];
            piece->spins[0] = spin_pull_to_half_turns(
                piece->angles[0] - QUARTER_TURN_RADIANS, piece->spins[0],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[0]),
                DEBRIS_PULL_REBOUND);
            piece->spins[1] = spin_pull_to_half_turns(
                piece->angles[1], piece->spins[1],
                DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[1]),
                DEBRIS_PULL_REBOUND);
            piece->spins[2] =
                speed_damp(piece->spins[2],
                           DEBRIS_PULL_BY_RECIPROCAL(parameters->spins[2]),
                           FLAT_REST_SPIN_DAMP);
        }
    }
    Matrix *matrix = piece->node->matrix;
    matrix_copy_inline(matrix, &matrix_base);
    matrix->m[12] = piece->position.x;
    matrix->m[13] = piece->position.y;
    matrix->m[14] = piece->position.z;
    matrix_rotate_x_radians_in(matrix, piece->angles[0]);
    matrix_rotate_y_radians_in(matrix, piece->angles[1]);
    matrix_rotate_z_radians_in(matrix, piece->angles[2]);
}

void flat_piece_corners(Vector *corners, float half_width, float half_height,
                        float about_x, float about_y, float about_z)
{
    __declspec(align(16)) Matrix local;
    matrix_copy_inline(&local, &matrix_base);
    matrix_rotate_x_radians_in(&local, about_x);
    matrix_rotate_y_radians_in(&local, about_y);
    matrix_rotate_z_radians_in(&local, about_z);
    Vector half_x = {half_width, 0.0F, 0.0F, 0.0F};
    point_transform_inline(&half_x.x, &half_x.x, &local);
    Vector half_y = {0.0F, half_height, 0.0F, 0.0F};
    point_transform_inline(&half_y.x, &half_y.x, &local);
    vector_add(&corners[0], &half_y, &half_x);
    vector_subtract(&corners[1], &half_y, &half_x);
    vector_scale(&corners[2], &corners[0], -1.0F);
    vector_scale(&corners[3], &corners[1], -1.0F);
}
