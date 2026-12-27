// a piece of debris that flies, falls, and tumbles about x and y. STG_TLNA_08's
// burst throws them. STG_RM_TLB01 sets some that nothing reads
#ifndef STAGE_SET_FALLING_PIECE_H
#define STAGE_SET_FALLING_PIECE_H
#include "math/vector.h"

// taken from velocity.y at each move. STG_CHRCH_03's sparks fall by it too
#define FALLING_PIECE_FALL 0.00163F

struct FallingPiece {
    Vector position; // in STG_TLNA_08, from the burst's place
    Vector velocity; // added to position at each move
    int turn_x; // an angle, kept below ANGLE_TURN (math/angle.h)
    int turn_y;
    int turn_x_speed; // added to turn_x at each move
    int turn_y_speed;
    float scale;
    char pad_34[0xc];
};

#endif
