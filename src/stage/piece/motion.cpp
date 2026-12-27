// pieces that wobble, turn for part of a scene, bob, spin as they travel, or
// turn by a count of steps

#include <math.h>
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "stage/piece.h"
#include "stage/piece/motion.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"
#include "stage/piece/motion/values.inc"

// a PIECE_TURN piece's data
struct TimedTurn {
    unsigned short scene;
    char pad_2[2];
    int first; // the scene_clock at which it turns
    int last; // the scene_clock at which it turns back
    char pad_c[4];
    float about_x; // radians
    float about_y;
    float about_z;
    char pad_1c[4];
    Matrix saved; // its matrix from before the turn
};

// a bobbing piece's data. its alpha and height swing by amplitude about base
struct Bob {
    float amplitude;
    float base;
    int speed; // added to phase each frame
    int phase; // an angle
    int frame; // system_state.frame_count when phase last stepped
};

// a spinning piece's data, in the space of its stage's MapFrame. its angles are
// about x, y and z
struct Spin {
    float offset[3]; // where it starts
    int start[3]; // its angles as it starts
    float velocity[3]; // added to moved each frame
    int spin[3]; // added to turned each frame
    float moved[3];
    int turned[3];
    int frame; // system_state.frame_count when it last moved
};

// SCENE_HELL_AYANE scales spin, wobble strength and limits by this factor
float wobble_scale = WOBBLE_SCALE_INITIAL;

unsigned char turning_steps; // the count the turning pieces share

void piece_wobble_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_WOBBLE;
#ifdef NGB_ARM64
    piece->wobble =
        ngb::bind_record<wobble_state_record>((Pack *)map_file, piece->data);
#endif
    WobbleState *state = piece->wobble;
    if (!state->relocated) {
        state->wobble = (Wobble *)((char *)state->wobble + map_file_base());
        state->relocated = 1;
        if (scene_current == SCENE_HELL_AYANE) {
            vector_scale(&state->spin, &state->spin, wobble_scale);
            // @hack type: casts treat each three floats and their pad as a
            // Vector for vector_scale. only the three floats need scaling
            vector_scale((Vector *)state->wobble->strengths,
                         (Vector *)state->wobble->strengths, wobble_scale);
            vector_scale((Vector *)state->wobble->limits,
                         (Vector *)state->wobble->limits, wobble_scale);
        }
    }
    matrix_copy(&state->matrix,
                &piece_matrices[stage_index * STAGE_PIECES + index]);
}

void piece_wobble_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    WobbleState *state = piece->wobble;
    Wobble *wobble = state->wobble;
    if (!piece->used) {
        return;
    }
    if (world_paused) {
        return;
    }
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    if (state->frame != system_state.frame_count) {
        floats3_add(state->angles, state->angles, &state->spin.x);
        state->frame = system_state.frame_count;
    }
    if (wobble->frame != system_state.frame_count) {
        floats3_add(wobble->turns, wobble->turns, wobble->speeds);
        floats3_add(wobble->speeds, wobble->speeds, wobble->rates);
        for (unsigned int i = 0; i < 3; i++) {
            const float *period = wobble->periods;
            const float *strength = wobble->strengths;
            const float *limit = wobble->limits;
            const float *reach = wobble->reaches;
            float *rate = wobble->rates;
            float *speed = wobble->speeds;
            const float *turn = wobble->turns;
            if ((turn[i] < 0.0F - reach[i] && rate[i] < 0.0F) ||
                (turn[i] > reach[i] && rate[i] > 0.0F)) {
                rate[i] *= -1.0F;
            }
            if (speed[i] > limit[i]) {
                speed[i] = limit[i];
            } else if (speed[i] < 0.0F - limit[i]) {
                speed[i] = 0.0F - limit[i];
            }
            if ((float)wobble->counts[i] >= period[i]) {
                rate[i] = (random_fraction() - 0.5F) * strength[i] * 2.0F;
                wobble->counts[i] = 0;
            } else {
                wobble->counts[i]++;
            }
        }
        wobble->frame = system_state.frame_count;
    }
    matrix_copy(matrix, &state->matrix);
    matrix_rotate_z_radians_in(matrix, wobble->turns[2] + state->angles[2]);
    matrix_rotate_x_radians_in(matrix, wobble->turns[0] + state->angles[0]);
    matrix_rotate_y_radians_in(matrix, wobble->turns[1] + state->angles[1]);
}

void piece_turn_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_TURN;
    piece_turn_step(pieces, stage_index, index);
}

void piece_turn_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    TimedTurn *turn = piece->turn;
    if (!piece->used) {
        return;
    }
    if (world_paused) {
        return;
    }
    if (!scene_is_playing()) {
        return;
    }
    if (scene_current != turn->scene) {
        return;
    }
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    if (scene_clock == turn->first) {
        matrix_copy(&turn->saved, matrix);
        matrix_rotate_z_radians_in(matrix, turn->about_z);
        matrix_rotate_x_radians_in(matrix, turn->about_x);
        matrix_rotate_y_radians_in(matrix, turn->about_y);
    } else if (scene_clock == turn->last) {
        matrix_copy(matrix, &turn->saved);
    }
}

#define BOB_HEIGHT (-1.45F) // the y a bob stretches the piece about

void piece_bob_step(StagePiece *pieces, int stage_index, int index)
{
    Bob *bob = pieces[index].bob;
    if (!bob) {
        return;
    }
    int frame = system_state.frame_count;
    if (!world_paused && bob->frame != frame) {
        bob->phase += bob->speed;
        bob->frame = frame;
    }
    piece_alphas[stage_index * STAGE_PIECES + index] =
        sin(angle_radians(bob->phase)) * bob->amplitude + bob->base;
    matrix_push_base_inline();
    matrix_translate_xyz(0.0F, BOB_HEIGHT, 0.0F);
    matrix_scale(1.0F, piece_alphas[stage_index * STAGE_PIECES + index], 1.0F);
    matrix_translate_xyz(0.0F, -BOB_HEIGHT, 0.0F);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
}

void piece_spin_step(Stage *stage, int stage_index, int index)
{
    Spin *spin = stage->pieces[index].spin;
    if (!spin) {
        return;
    }
    int frame = system_state.frame_count;
    if (!world_paused && spin->frame != frame) {
        spin->turned[0] += spin->spin[0];
        spin->moved[0] += spin->velocity[0];
        spin->turned[1] += spin->spin[1];
        spin->moved[1] += spin->velocity[1];
        spin->moved[2] += spin->velocity[2];
        spin->turned[2] += spin->spin[2];
        spin->frame = frame;
    }
    matrix_stack_push();
    Vector at;
    at.x = spin->moved[0] + spin->offset[0];
    at.y = spin->moved[1] + spin->offset[1];
    at.z = spin->moved[2] + spin->offset[2];
    // @hack redundant: a load of matrix_base that the next line overwrites
    matrix_load_base();
    matrix_load(&map_frames[stage->map_frame].to_world);
    matrix_current_transform_point_in_place(&at.x);
    matrix_rotate_z(spin->start[2]);
    matrix_rotate_y(spin->start[1]);
    matrix_rotate_x(spin->start[0]);
    matrix_rotate_z(spin->turned[2]);
    matrix_rotate_y(spin->turned[1]);
    matrix_rotate_x(spin->turned[0]);
    // @bug logic: both at and the matrix include the translation from
    // to_world, so the piece moves by that offset twice
    matrix_move(&at.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
}

void piece_turning_start(StagePiece *pieces, int stage_index, int index)
{
    turning_steps = 0;
    piece_turning_step(pieces, stage_index, index);
}

// steps when the turn reaches TURNING_SPEED, begins slowing and stops
#define TURNING_STEADY 20
#define TURNING_SLOWING 40
#define TURNING_STEPS 60
#define TURNING_SPEED 3.0F // in degrees a step
#define TURNING_SPEED_CHANGE 0.15F // what the speed changes by in a step
#define TURNING_STEADY_ANGLE (TURNING_SPEED * TURNING_STEADY * -0.5F)
#define TURNING_SLOWING_ANGLE                                                  \
    (TURNING_STEADY_ANGLE - (TURNING_SLOWING - TURNING_STEADY) * TURNING_SPEED)
#define TURNING_RUMBLE 0x176

void piece_turning_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    unsigned char steps = turning_steps;
    float angle; // in degrees, below 0
    if (steps < TURNING_STEADY) {
        angle = (float)steps * (float)steps * (TURNING_SPEED_CHANGE * -0.5F);
    } else if (steps < TURNING_SLOWING) {
        angle = TURNING_STEADY_ANGLE -
                (float)(steps - TURNING_STEADY) * TURNING_SPEED;
    } else {
        float speed = (float)(steps - TURNING_STEPS) * -TURNING_SPEED_CHANGE;
        angle = TURNING_SLOWING_ANGLE - (speed + TURNING_SPEED) *
                                            (float)(steps - TURNING_SLOWING) *
                                            0.5F;
    }
    if (piece->used) {
        matrix_push_base();
        matrix_current.m[12] = piece->position.x;
        matrix_current.m[13] = piece->position.y;
        matrix_current.m[14] = piece->position.z;
        matrix_rotate_y_radians(DEGREES_RADIANS(angle));
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
    if (!world_paused) {
        if (steps == 0) {
            rumble_request_set(player_pads[0], TURNING_RUMBLE,
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
        }
        if (steps < TURNING_STEPS) {
            turning_steps = steps + 1;
        }
    }
}

void piece_turning_reset(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    turning_steps = 0;
    if (piece->used) {
        matrix_push_base();
        matrix_current.m[12] = piece->position.x;
        matrix_current.m[13] = piece->position.y;
        matrix_current.m[14] = piece->position.z;
        // @hack redundant: matrix_rotate_y_radians turns by 0. the alternative
        // is no call at all
        matrix_rotate_y_radians(0.0F);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}
