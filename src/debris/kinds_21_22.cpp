// the start at index 22 of debris_starts and the step at 21 of debris_steps

#include <stdlib.h>
#include "debris/debris.h"
#include "debris/kinds.h"
#include "effect/puff.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"

void debris_start_aimed(int index, unsigned int number,
                        DebrisParameters *parameters, DebrisSet *set,
                        DebrisPiece *piece, DebrisPass *pass)
{
    piece->age = 0;
    piece->life = parameters->life;
    piece->moving = 1;
    piece->velocity.x = parameters->velocity[0] * parameters->position[0];
    piece->velocity.y = parameters->velocity[1] * parameters->position[1];
    piece->velocity.z = parameters->velocity[2] * parameters->position[2];
    vector_set_length(&piece->velocity, &piece->velocity, parameters->speed);
    piece->spins[0] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[0]);
    piece->spins[1] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[1]);
    piece->spins[2] = DEBRIS_RANDOM_SPIN(-0.5F, parameters->spins[2]);
    piece->position.x = parameters->position[0];
    piece->position.y = parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    // @hack redundant: the angles, which the matrix's angles overwrite
    piece->angles[0] = radians_from_degrees(parameters->angles[0]);
    piece->angles[1] = radians_from_degrees(parameters->angles[1]);
    piece->angles[2] = radians_from_degrees(parameters->angles[2]);
    matrix_push_base();
    matrix_rotate_z_radians(radians_from_degrees(parameters->angles[2]));
    matrix_rotate_y_radians(radians_from_degrees(parameters->angles[1]));
    matrix_rotate_x_radians(radians_from_degrees(parameters->angles[0]));
    int angles[3];
    matrix_angle_units_yxz(angles, &matrix_current);
    // @hack type: cast each angle to short, as debris_piece_turn does, though
    // the int already holds the angle
    piece->angles[0] = (short)angles[0] * ANGLE_TO_RADIANS;
    piece->angles[1] = (short)angles[1] * ANGLE_TO_RADIANS;
    piece->angles[2] = (short)angles[2] * ANGLE_TO_RADIANS;
    matrix_pop(1);
    Vector placed;
    matrix_transform_point(&matrix_current, &placed.x, &piece->position.x);
    puff_add(&placed.x, &vector_zero.x, debris_puff.alpha, debris_puff.size,
             debris_puff.drag, debris_puff.rise, debris_puff.life,
             debris_puff.fade_from);
}

void debris_step_fall_weighted(int index, unsigned int number,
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
    piece->velocity.y -= parameters->scale * frame_step * DEBRIS_FALL;
    piece->angles[0] += piece->spins[0];
    piece->angles[1] += piece->spins[1];
    piece->angles[2] += piece->spins[2];
}
