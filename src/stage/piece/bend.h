// bends: pieces that bend while the player hangs from a unit at their end, and
// sway once the player lets go. also the pieces that turn about x
#ifndef STAGE_PIECE_BEND_H
#define STAGE_PIECE_BEND_H
#include "math/matrix.h"
#include "math/vector.h"

struct StagePiece;

enum BendState {
    BEND_AT_REST,
    BEND_CATCHING, // for the step that catches the player
    BEND_HOLDING,
    BEND_LETTING_GO, // for the step the player lets go
    BEND_SWAYING
};

// catch the unit the player hangs from when it comes within 1 of point. hold
// the unit at point + offset until the player lets go. positions use map space
// and angles use the units in math/angle.h
struct Bend {
    // turns a direction so that x is its length along the bend
    Matrix matrix;
    Vector position; // the root
    Vector point;
    Vector offset; // how far the end is moved, in the world
    // previous offset. while swaying, keep the offset at the moment the
    // player let go
    Vector previous;
    int angle_x; // the way it lies
    int angle_y;
    int angle_z;
    char pad_8c[4];
    int carrier_kind; // the kind of the unit the player must hang from
    int steps; // how long it sways
    int speed; // how far the sway's angle turns each step
    float reach; // offset length is reach * forward
    int state; // a BendState
    int left; // the sway's steps left, down to -1
    float forward; // how far along it the player hangs, 0 or more
    float length; // the length of offset while the player hangs
};

// turn the piece a 64th of a turn about its own x. it turns even while it isn't
// in use, and its alpha is left alone
void piece_turn_x_step(StagePiece *pieces, int stage_index, int index);
// store a piece in use, with its bend at rest
void piece_bend_start(StagePiece *pieces, int stage_index, int index);
// move the unit the player hangs from, emit puffs at fixed world positions on
// catching the player and bend the mesh vertices. requires a node. a piece not
// in use does all but bend the vertices. so does one without vertex_copies,
// which can also leave the current matrix changed
void piece_bend_step(StagePiece *pieces, int stage_index, int index);

#endif
