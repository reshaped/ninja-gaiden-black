// flocks and sways are pieces that hide their own mesh and draw a set of moving
// meshes from the stage model. a flock circles a ring and calls now and then.
// each sway in a set circles its own stretched ring, which rocks
#ifndef STAGE_PIECE_FLOCK_H
#define STAGE_PIECE_FLOCK_H

#include "math/vector.h"

struct Stage;

// a run of the members, which circle a ring
struct Flock {
    Vector sphere; // ring center and culling radius in w
    int started;
    unsigned int count; // of its members, from first
    float squash; // the ring's scale along z
    int turn; // the ring's, about y
    // angular speed before scaling. position on the ring adds up to
    // speed_wave to the base speed
    float speed_wave;
    float speed;
    float near; // the nearest a member lies to the centre, and the farthest
    float far;
    float low; // the lowest a member lies, before it bobs, and the highest
    float high;
    int speed_scale;
    unsigned int first;
    int random; // set to start at random places in the random tables
    int int_index; // its places in the stage model's random tables
    int float_index;
    int sounding; // set for a flock that calls
    int wait; // the steps to its next call
};

// a PIECE_FLOCK piece's data. flock and meshes are offsets in the map file's
// data until started is set, and addresses after
struct FlockState {
    int started;
    Flock *flock;
    unsigned int frames; // of meshes
    int *meshes; // a mesh of the stage's model for each frame of a member
};

// each start stores and hides a piece in use. the piece's new kind runs the
// step of the same name. each step runs for a piece in use

void piece_flock_start(Stage *stage, int stage_index, int index);
// move the flock on, make its calls, and queue its draw. a paused world stops
// it in place. by a shipped bug, a flock out of view leaves matrix_current as
// matrix_base
void piece_flock_step(Stage *stage, int stage_index, int index);
// the data names a PIECE_WOBBLE piece's data, whose wobble turns the whole set
// of sways. that piece must have started first, unchecked. the sways' own data
// must list more than one mesh, or the start divides by 0
void piece_sway_start(Stage *stage, int stage_index, int index);
// move the sways on, unless the world is paused, and queue their draw. scene
// 0x88 hides them
void piece_sway_step(Stage *stage, int stage_index, int index);

#endif
