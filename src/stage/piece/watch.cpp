
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/watch.h"
#include "stage/stage.h"
#include "unit/unit.h"

struct Watch {
    // map-space forward vector. normalized at startup
    Vector ahead;
    Vector direction; // world-space unit direction
    Vector point; // world-space target
    int wait; // steps until retargeting
    int target; // unit index or WATCH_NO_UNIT for the camera
};

#define WATCH_NO_UNIT (-1)

int piece_z_bias_saved;

#define TOWARD_CAMERA_DEFAULT_DISTANCE 0.5F
#define TOWARD_CAMERA_DEFAULT_ALPHA 0.995F

void piece_store_toward_camera(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    matrix_push(0);
    Vector at;
    at.x = camera.position.x - piece->position.x;
    at.y = camera.position.y - piece->position.y;
    at.z = camera.position.z - piece->position.z;
    const float *values = piece->values;
    if (!values) {
        vector_set_length(&at, &at, TOWARD_CAMERA_DEFAULT_DISTANCE);
        piece_alphas[stage_index * STAGE_PIECES + index] =
            TOWARD_CAMERA_DEFAULT_ALPHA;
    } else {
        vector_set_length(&at, &at, values[0]);
        piece_alphas[stage_index * STAGE_PIECES + index] = values[1];
    }
    at.x += piece->position.x;
    at.y += piece->position.y;
    at.z += piece->position.z;
    matrix_load_at(&camera_matrices.rotation, &at.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
}

void z_bias_save(int *saved)
{
    *saved = state_cache.render_states[D3DRS_ZBIAS];
}

#define Z_BIAS_DEFAULT 2

#define Z_BIAS_COMMANDS 3

void piece_store_z_bias(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    int bias = Z_BIAS_DEFAULT;
    if (!piece->used) {
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    if (piece->args) {
        bias = *piece->args;
    }
    PassStates *list = piece->node->states;
    PassStates *mesh_states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!mesh_states) {
        return;
    }
    StateCommand *command = state_commands_take(Z_BIAS_COMMANDS);
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->before, command, STATE_CALL,
                       STATE_STAGE_NONE, (StateWord)STATE_CALLBACK(z_bias_save),
                       (StateWord)&piece_z_bias_saved);
    command++;
    STATE_COMMAND_PUSH(mesh_states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_ZBIAS, bias);
    command++;
    STATE_COMMAND_PUSH(mesh_states->after, command, STATE_CALL,
                       STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(z_bias_restore),
                       (StateWord)&piece_z_bias_saved);
    piece->node->states = mesh_states;
}

// first target change after 60 to 299 unpaused steps
#define WATCH_FIRST_WAIT_LEAST 60
#define WATCH_FIRST_WAIT_SPREAD 240

void piece_watch_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    Watch *watch = piece->watch;
    if (!watch) {
        return;
    }
    vector_normalize(&watch->ahead, &watch->ahead);
    matrix_stack_push();
    matrix_load(&map_frames[stage->map_frame].to_world);
    Vector direction;
    matrix_current_transform_direction(&direction.x, &watch->ahead.x);
    matrix_pop(1);
    vector_copy3(&watch->direction, &direction);
    vector_add(&watch->point, &piece->position, &watch->direction);
    watch->wait = rand() % WATCH_FIRST_WAIT_SPREAD + WATCH_FIRST_WAIT_LEAST;
    watch->target = WATCH_NO_UNIT;
    piece_watch_step(stage, stage_index, index);
    piece->kind = PIECE_WATCH;
}

// subsequent targets last 300 to 419 unpaused steps
#define WATCH_WAIT_LEAST 300
#define WATCH_WAIT_SPREAD 120

// maximum change to the direction vector per step, before normalization
#define WATCH_TURN_STEP 0.05F

// limit the gaze to 30 degrees either side of straight ahead
#define WATCH_CONE (ANGLE_TURN / 12)

void piece_watch_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    Watch *watch = piece->watch;
    if (watch) {
        Vector ahead;
        matrix_stack_push();
        matrix_load(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_direction(&ahead.x, &watch->ahead.x);
        matrix_pop(1);
        int waited = 0;
        if (!world_paused) {
            watch->wait--;
        }
        if (watch->wait <= 0) {
            waited = 1;
        }
        if (watch->target >= 0 &&
                (units[watch->target].family == UNIT_NO_FAMILY ||
                 units[watch->target].fresh) ||
            waited) {
            // two rolls for the player, one for a character, one for the camera
            switch (rand() % 4) {
            case 0:
            case 1:
                watch->target = 0;
                break;
            case 2: {
                watch->target = WATCH_NO_UNIT;
                int count = 0;
                for (int i = 0; i < UNITS; i++) {
                    if (units[i].family == UNIT_CHARACTER) {
                        count++;
                    }
                }
                if (count >= 2) {
                    int n = rand() % count;
                    for (int i = UNITS - 1; i >= 0; i--) {
                        // @bug logic: predecrement picks the last character
                        // for both 0 and 1. it never picks the first
                        if (units[i].family == UNIT_CHARACTER && --n <= 0) {
                            watch->target = i;
                            break;
                        }
                    }
                }
                if (watch->target < 0) {
                    watch->target = 0;
                }
                break;
            }
            case 3:
                watch->target = WATCH_NO_UNIT;
                watch->point.x = piece->position.x + ahead.x;
                watch->point.y = piece->position.y + ahead.y;
                watch->point.z = piece->position.z + ahead.z;
                break;
            }
            watch->wait = rand() % WATCH_WAIT_SPREAD + WATCH_WAIT_LEAST;
        }
        if (watch->target >= 0) {
            floats3_copy(&watch->point.x, units[watch->target].position);
        } else {
            // @bug logic: this overwrites the straight-ahead point from
            // startup and case 3 before the piece can turn toward it
            watch->point.x = camera.position.x;
            watch->point.y = camera.position.y;
            watch->point.z = camera.position.z;
        }
        if (!world_paused) {
            Vector toward;
            toward.x = watch->point.x - piece->position.x;
            toward.y = watch->point.y - piece->position.y;
            toward.z = watch->point.z - piece->position.z;
            vector_normalize(&toward, &toward);
            Vector turn;
            vector_subtract(&turn, &toward, &watch->direction);
            float length = sqrt(vector_dot_inline(&turn, &turn));
            if (length > WATCH_TURN_STEP) {
                vector_scale(&turn, &turn, WATCH_TURN_STEP / length);
            }
            vector_add(&watch->direction, &watch->direction, &turn);
            vector_normalize(&watch->direction, &watch->direction);
        }
        // project a direction outside the cone back onto its rim
        float dot = vector_dot_inline(&watch->direction, &ahead);
        float edge = cos(angle_radians(WATCH_CONE));
        if (dot < edge) {
            Vector push;
            vector_set_length(&push, &ahead,
                              sqrt(1.0F - dot * dot) /
                                      sin(angle_radians(WATCH_CONE)) * edge -
                                  dot);
            vector_add(&watch->direction, &watch->direction, &push);
            vector_normalize(&watch->direction, &watch->direction);
        }
        {
            Vector forward;
            vector_normalize(&forward, &watch->direction);
            Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
            Vector side;
            vector_cross_inline(&side, &up, &forward);
            vector_cross_inline(&up, &forward, &side);
            vector_normalize(&side, &side);
            vector_normalize(&up, &up);
            matrix_base_get(&piece->matrix);
            piece->matrix._11 = side.x;
            piece->matrix._12 = side.y;
            piece->matrix._13 = side.z;
            piece->matrix._21 = up.x;
            piece->matrix._22 = up.y;
            piece->matrix._23 = up.z;
            piece->matrix._31 = forward.x;
            piece->matrix._32 = forward.y;
            piece->matrix._33 = forward.z;
        }
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
}
