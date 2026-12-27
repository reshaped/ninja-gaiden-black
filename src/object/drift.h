// the drifts: motes that rise or fall and wander about an object, drawn as
// point sprites. one set serves every object. it lies in the file of the object
// that last took it, in sections 4 and 5, and is lost with that file
#ifndef OBJECT_DRIFT_H
#define OBJECT_DRIFT_H

#define DRIFTS 1024

// how a drift's velocity changes each step
#define DRIFT_ACCELERATED 0 // by acceleration
#define DRIFT_DRAGGED 1 // by acceleration, less drag times the velocity

struct Drift {
    float position[3];
    float velocity[3]; // each step adds it, times frame_step, to position
    // x and z are picked at random every fourth step
    float acceleration[3];
    float drag;
    float alpha; // falls from 1 to 0 over the last quarter second of life
    int life; // the steps left, or below 0 for a free drift
    int move_life; // it holds still, unseen, while life is above this
    int color; // 0xRRGGBB, picked at random each step it moves
    char kind; // a DRIFT_ kind
    char pad_39[7];
};

struct DriftVertex {
    float position[3];
    unsigned int color; // the drift's color, with its alpha in the top byte
};

// keep the drifts in the object's file from now on, every one of them free. the
// file must have both sections. nothing gives the drifts back
int *drifts_feature_take(int index, int *feature);
// step every drift, unless world_paused is set. two objects that run this step
// the drifts twice
int *drifts_feature_step(int index, int *feature);
// queue the drifts to draw, at the depth of a point by the object. they draw
// once, however many objects queue them. the last object to queue them gives
// the texture, feature[1] of its model's file
int *drifts_feature_queue(int index, int *feature);
// start a DRIFT_ACCELERATED drift by the object, unless world_paused is set
int *drifts_feature_start_one(int index, int *feature);

// start count drifts at position, or as many as are free. a count below 1
// starts one. an object must have taken the drifts first.
//
// each drift holds still for up to 15 steps, then moves for 1 to limit + 1
// steps. limit must be 0 or more. a DRIFT_ACCELERATED drift rises from
// position, and velocity isn't read.
//
// DRIFT_DRAGGED falls. offset each position component by up to 0.1 and scale
// each velocity component by a random factor from 0.5 to 1.5. repeat from the
// previous drift's position and velocity. pass null for zero velocity
void drifts_start(const float *position, int limit, int count, int kind,
                  const float *velocity);
// write a vertex for each moving drift of the DRIFTS at drift, and return how
// many. vertex needs room for DRIFTS. past 10 from the camera a drift fades,
// down to a fifth of its alpha at 26
unsigned int drifts_fill_vertices(DriftVertex *vertex, Drift *drift);

#endif
