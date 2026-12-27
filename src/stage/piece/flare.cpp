// flares, which pulse in size as they face the camera and fade into the fog

#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "stage/piece.h"
#include "stage/piece/flare.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define FLARE_PULSES 100 // the steps of the pulse

// scale factors for each step of the flare pulse
struct FlarePulse {
    float width;
    float height;
};

FlarePulse flare_pulses[FLARE_PULSES] = {
#include "stage/piece/flare/flare_pulses.inc"
};

void piece_flare_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Flare *flare = piece->flare;
        // @hack type: flare->step taken as an unsigned remainder, not a
        // signed one
        flare->step = (unsigned int)rand() % FLARE_PULSES;
        flare->fade = 1.0F;
        flare->flicker = 1.0F;
        matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                    &piece->matrix);
        piece_matrices[stage_index * STAGE_PIECES + index].m[12] =
            piece->position.x;
        piece_matrices[stage_index * STAGE_PIECES + index].m[13] =
            piece->position.y;
        piece_matrices[stage_index * STAGE_PIECES + index].m[14] =
            piece->position.z;
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        piece->kind = PIECE_FLARE;
        piece_flare_step(pieces, stage_index, index);
    }
}

// the flicker is the pulse's width times a random scale: the least, and the
// most added to it
#define FLARE_FLICKER_LEAST 0.7F
#define FLARE_FLICKER_SPREAD 0.6F
#define FLARE_TOWARD_CAMERA 0.01F // the length of to_camera
// the alpha of piece_flare_step and piece_flare_place, before the fade
#define FLARE_ALPHA 0.8F

void piece_flare_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Flare *flare = piece->flare;
        if (!world_paused) {
            flare->step = (flare->step + 1) % FLARE_PULSES;
            if (system_state.frame_count & 1) {
                flare->flicker = flare_pulses[flare->step].width;
                flare->flicker = (random_fraction() * FLARE_FLICKER_SPREAD +
                                  FLARE_FLICKER_LEAST) *
                                 flare->flicker;
            }
        }
        Fog fog = fog_current();
        Vector *position = &piece->position;
        float distance = vector_distance(&camera.position, position);
        if (distance <= fog.start) {
            flare->fade = 1.0F;
        } else if (distance >= fog.end) {
            flare->fade = 0.0F;
        } else {
            flare->fade = 1.0F - (distance - fog.start) / (fog.end - fog.start);
        }
        Vector to_camera;
        to_camera.x = camera.position.x - piece->position.x;
        to_camera.y = camera.position.y - piece->position.y;
        to_camera.z = camera.position.z - piece->position.z;
        vector_set_length(&to_camera, &to_camera, FLARE_TOWARD_CAMERA);
        flare->to_camera[0] = to_camera.x;
        flare->to_camera[1] = to_camera.y;
        flare->to_camera[2] = to_camera.z;
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_copy_inline(matrix, &matrix_base);
        int angle = camera.angle_y;
        matrix_rotate_y_angle_in(matrix, angle);
        float width = flare_pulses[flare->step].width * flare->width;
        float height = flare_pulses[flare->step].height * flare->height;
        width *= 0.5F;
        height *= 0.5F;
        float *m = matrix->m;
        for (int i = 0; i < 3; i++, m++) {
            m[0] *= width;
            m[4] *= height;
        }
        matrix->m[12] = position->x;
        matrix->m[13] = position->y;
        matrix->m[14] = position->z;
        piece_alphas[stage_index * STAGE_PIECES + index] = FLARE_ALPHA;
        piece_alphas[stage_index * STAGE_PIECES + index] *= flare->fade;
    }
}

#define FLARE_PLACE_RAISE 0.0575F

void piece_flare_place(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Flare *flare = piece->flare;
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_copy_inline(matrix, &matrix_base);
        matrix_rotate_y_angle_in(matrix, camera.angle_y);
        float width = flare_pulses[flare->step].width * flare->width;
        float height = flare_pulses[flare->step].height * flare->height;
        float *m = matrix->m;
        for (int i = 0; i < 3; i++, m++) {
            m[0] *= width;
            m[4] *= height;
        }
        matrix->m[12] = piece->position.x + flare->to_camera[0];
        matrix->m[13] =
            piece->position.y + flare->to_camera[1] + FLARE_PLACE_RAISE;
        matrix->m[14] = piece->position.z + flare->to_camera[2];
        piece_alphas[stage_index * STAGE_PIECES + index] = FLARE_ALPHA;
        piece_alphas[stage_index * STAGE_PIECES + index] *= flare->fade;
    }
}

#define FLARE_RAISED_RAISE 0.065F
#define FLARE_RAISED_TOWARD 2.0F // multiplier for the to_camera vector
#define FLARE_RAISED_ALPHA 0.49F

void piece_flare_place_raised(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Flare *flare = piece->flare;
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_copy_inline(matrix, &matrix_base);
        matrix_rotate_y_angle_in(matrix, camera.angle_y);
        float width = flare_pulses[flare->step].width * flare->width;
        float height = flare_pulses[flare->step].height * flare->height;
        // @hack redundant: all three axes scaled, z by 1, not just x and y by
        // matrix_scale_xy_in
        for (int i = 0; i < 3; i++) {
            matrix->m[i] *= width;
            matrix->m[i + 4] *= height;
            matrix->m[i + 8] *= 1.0F;
        }
        matrix->m[12] =
            flare->to_camera[0] * FLARE_RAISED_TOWARD + piece->position.x;
        matrix->m[13] = flare->to_camera[1] * FLARE_RAISED_TOWARD +
                        piece->position.y + FLARE_RAISED_RAISE;
        matrix->m[14] =
            flare->to_camera[2] * FLARE_RAISED_TOWARD + piece->position.z;
        piece_alphas[stage_index * STAGE_PIECES + index] = FLARE_RAISED_ALPHA;
        piece_alphas[stage_index * STAGE_PIECES + index] *= flare->fade;
    }
}

#define FLARE_FACING_SIZE 1.7F
#define FLARE_FACING_RAISE 0.08F
#define FLARE_FACING_TOWARD 22.5F
#define FLARE_FACING_ALPHA 0.5F

void piece_flare_facing(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Flare *flare = piece->flare;
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_copy_inline(matrix, &matrix_base);
        matrix_rotate_y_angle_in(matrix, camera.angle_y);
        matrix_rotate_x_angle_in(matrix, -camera.angle_x);
        float width =
            flare_pulses[flare->step].width * flare->width * FLARE_FACING_SIZE;
        float height = flare_pulses[flare->step].height * flare->height *
                       FLARE_FACING_SIZE;
        matrix_scale_xy_in(matrix, width, height);
        matrix->m[12] =
            flare->to_camera[0] * FLARE_FACING_TOWARD + piece->position.x;
        matrix->m[13] = flare->to_camera[1] * FLARE_FACING_TOWARD +
                        piece->position.y + FLARE_FACING_RAISE;
        matrix->m[14] =
            flare->to_camera[2] * FLARE_FACING_TOWARD + piece->position.z;
        piece_alphas[stage_index * STAGE_PIECES + index] = FLARE_FACING_ALPHA;
        piece_alphas[stage_index * STAGE_PIECES + index] *= flare->fade;
        piece_alphas[stage_index * STAGE_PIECES + index] *= flare->flicker;
    }
}

void piece_flare_unless_aruma_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    StagePiece *piece = &pieces[index];
    piece_flare_start(pieces, stage_index, index);
    if (piece->used) {
        piece->kind = PIECE_FLARE_UNLESS_ARUMA;
    }
}

// @hack link: units_lack_aruma forced in line, not a plain static
static __forceinline int units_lack_aruma(void)
{
    unsigned int i;
    // @hack spelling: unit advanced beside i and i == UNITS tested after a
    // break, not a loop over units[i] that returns at the match
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->kind == CHAR_ARUMA && unit->family == UNIT_CHARACTER) {
            break;
        }
    }
    return i == UNITS;
}

void piece_flare_unless_aruma(StagePiece *pieces, int stage_index, int index)
{
    if (units_lack_aruma()) {
        piece_flare_step(pieces, stage_index, index);
        return;
    }
    piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
}

void piece_flare_facing_unless_aruma(StagePiece *pieces, int stage_index,
                                     int index)
{
    if (units_lack_aruma()) {
        piece_flare_facing(pieces, stage_index, index);
        return;
    }
    piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
}
