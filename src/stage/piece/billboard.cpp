// billboards: pieces turned with the camera, some by an angle held to an arc

#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "model/node.h"
#include "render/texture_animation.h"
#include "stage/piece.h"
#include "stage/piece/billboard.h"

// d whole degrees as an angle, truncated
#define DEGREES(d) ((d) * ANGLE_TURN / 360)

// negated where it is used, as the other billboards negate camera.angle_x. the
// turn about x is then 35 degrees
#define TILTED_PITCH DEGREES(325)

void piece_store_billboard_upright(StagePiece *pieces, int stage_index,
                                   int index)
{
    StagePiece *piece = &pieces[index];
    __declspec(align(16)) Matrix turned;
    matrix_push_base();
    matrix_rotate_y(camera.angle_y);
    matrix_current_get(&turned);
    matrix_pop(1);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}

void piece_billboard_upright_start(StagePiece *pieces, int stage_index,
                                   int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        ModelNode *node = piece->node;
        if (node && node->animations) {
            texture_animations_randomize(node->animations);
        }
        piece->kind = PIECE_BILLBOARD_UPRIGHT;
        piece_billboard_upright(pieces, stage_index, index);
    }
}

void piece_billboard_upright(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_base_get(matrix);
        matrix_rotate_y_angle_in(matrix, camera.angle_y);
        matrix->_41 = piece->position.x;
        matrix->_42 = piece->position.y;
        matrix->_43 = piece->position.z;
    }
}

void piece_billboard_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        ModelNode *node = piece->node;
        if (node && node->animations) {
            texture_animations_randomize(node->animations);
        }
        piece->kind = PIECE_BILLBOARD;
        piece_billboard(pieces, stage_index, index);
    }
}

void piece_billboard(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_base_get(matrix);
        matrix_rotate_y_angle_in(matrix, camera.angle_y);
        matrix_rotate_x_angle_in(matrix, -camera.angle_x);
        matrix->_41 = piece->position.x;
        matrix->_42 = piece->position.y;
        matrix->_43 = piece->position.z;
    }
}

void piece_billboard_held_270(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    int pitch;
    int pitch_raised = (camera.angle_x & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the pitch is raised by a turn, and the arc's ends are not. so
    // the pitch is never held
    if (pitch_raised < DEGREES(330) && pitch_raised > DEGREES(30)) {
        if (pitch_raised > DEGREES(390) && pitch_raised < DEGREES(540) - 1) {
            pitch = DEGREES(390);
        } else {
            pitch = DEGREES(330);
        }
    } else {
        pitch = camera.angle_x;
    }
    if (pitch > ANGLE_TURN - 1) {
        pitch -= ANGLE_TURN;
    }
    int heading;
    int heading_within = camera.angle_y & (ANGLE_TURN - 1);
    if (heading_within <= DEGREES(210) || heading_within >= DEGREES(330)) {
        // @bug logic: the test below leaves out DEGREES(210), an end of the
        // arc, which takes the other end
        if (heading_within > DEGREES(90) - 1 && heading_within < DEGREES(210)) {
            heading = DEGREES(210);
        } else {
            heading = DEGREES(330);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-pitch);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_billboard_held_180(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    int pitch;
    int pitch_raised = (camera.angle_x & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the pitch is raised by a turn, and the arc's ends are not. so
    // the pitch is never held
    if (pitch_raised < DEGREES(340) && pitch_raised > DEGREES(20)) {
        if (pitch_raised > DEGREES(380) && pitch_raised < DEGREES(540) - 1) {
            pitch = DEGREES(380);
        } else {
            pitch = DEGREES(340);
        }
    } else {
        pitch = camera.angle_x;
    }
    if (pitch > ANGLE_TURN - 1) {
        pitch -= ANGLE_TURN;
    }
    int heading;
    int heading_within = camera.angle_y & (ANGLE_TURN - 1);
    if (heading_within <= DEGREES(120) || heading_within >= DEGREES(240)) {
        // @bug logic: the test below leaves out DEGREES(240), an end of the
        // arc, and DEGREES(360) - 1. either takes the other end
        if (heading_within > DEGREES(240) &&
            heading_within < DEGREES(360) - 1) {
            heading = DEGREES(240);
        } else {
            heading = DEGREES(120);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-pitch);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_billboard_held_0(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    int pitch;
    int pitch_raised = (camera.angle_x & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the pitch is raised by a turn, and the arc's ends are not. so
    // the pitch is never held
    if (pitch_raised < DEGREES(340) && pitch_raised > DEGREES(20)) {
        if (pitch_raised > DEGREES(380) && pitch_raised < DEGREES(540) - 1) {
            pitch = DEGREES(380);
        } else {
            pitch = DEGREES(340);
        }
    } else {
        pitch = camera.angle_x;
    }
    if (pitch > ANGLE_TURN - 1) {
        pitch -= ANGLE_TURN;
    }
    int heading;
    int heading_raised = (camera.angle_y & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the heading is raised by a turn, and the arc's ends are not.
    // so the heading is never held
    if (heading_raised < DEGREES(300) && heading_raised > DEGREES(60)) {
        if (heading_raised > DEGREES(420) &&
            heading_raised < DEGREES(540) - 1) {
            heading = DEGREES(420);
        } else {
            heading = DEGREES(300);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-pitch);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_billboard_held_180_tilted(StagePiece *pieces, int stage_index,
                                     int index)
{
    StagePiece *piece = &pieces[index];
    int heading;
    int heading_within = camera.angle_y & (ANGLE_TURN - 1);
    if (heading_within <= DEGREES(135) || heading_within >= DEGREES(225)) {
        // @bug logic: the test below leaves out DEGREES(135), an end of the
        // arc, which takes the other end
        if (heading_within > 0 && heading_within < DEGREES(135)) {
            heading = DEGREES(135);
        } else {
            heading = DEGREES(225);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-TILTED_PITCH);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_billboard_held_0_tilted(StagePiece *pieces, int stage_index,
                                   int index)
{
    StagePiece *piece = &pieces[index];
    int heading;
    int heading_raised = (camera.angle_y & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the heading is raised by a turn, and the arc's ends are not.
    // so the heading is never held
    if (heading_raised < DEGREES(315) && heading_raised > DEGREES(45)) {
        if (heading_raised > DEGREES(405) && heading_raised < DEGREES(540)) {
            heading = DEGREES(405);
        } else {
            heading = DEGREES(315);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-TILTED_PITCH);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_store_billboard(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    __declspec(align(16)) Matrix turned;
    camera_facing_matrix(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}

void piece_billboard_held_90(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    int pitch;
    int pitch_raised = (camera.angle_x & (ANGLE_TURN - 1)) + ANGLE_TURN;
    // @bug logic: the pitch is raised by a turn, and the arc's ends are not. so
    // the pitch is never held
    if (pitch_raised < DEGREES(330) && pitch_raised > DEGREES(30)) {
        if (pitch_raised > DEGREES(390) && pitch_raised < DEGREES(540) - 1) {
            pitch = DEGREES(390);
        } else {
            pitch = DEGREES(330);
        }
    } else {
        pitch = camera.angle_x;
    }
    if (pitch > ANGLE_TURN - 1) {
        pitch -= ANGLE_TURN;
    }
    int heading;
    int heading_within = camera.angle_y & (ANGLE_TURN - 1);
    if (heading_within <= DEGREES(30) || heading_within >= DEGREES(150)) {
        // @bug logic: the test below leaves out DEGREES(150), an end of the
        // arc, and DEGREES(270) - 1. either takes the other end
        if (heading_within > DEGREES(150) &&
            heading_within < DEGREES(270) - 1) {
            heading = DEGREES(150);
        } else {
            heading = DEGREES(30);
        }
    } else {
        heading = camera.angle_y;
    }
    if (heading > ANGLE_TURN - 1) {
        heading -= ANGLE_TURN;
    }
    __declspec(align(16)) Matrix turned;
    matrix_load_base();
    matrix_rotate_y(heading);
    matrix_rotate_x(-pitch);
    matrix_current_get(&turned);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&turned, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        piece_alphas[slot] = 1.0F;
    }
}
