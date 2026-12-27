// an object can break into a set of up to 32 pieces. each piece names a launch,
// motion and draw handler in debris/kinds.h
#ifndef DEBRIS_DEBRIS_H
#define DEBRIS_DEBRIS_H

#include "math/matrix.h"
#include "math/vector.h"

struct ModelNode;
struct ObjectState;

#define DEBRIS_SETS 16
#define DEBRIS_PIECES 32

struct DebrisPiece {
    Matrix matrix; // world or local transform, set by the draw or step
    Vector position;
    Vector velocity; // displacement per step
    float angles[3]; // about x, y and z, in radians
    float spins[3]; // radians per step
    // only active pieces step and draw. clear or release resets used
    int used;
    ModelNode *node; // reserved until release
    unsigned int age; // in steps, counted only while life is above 0
    unsigned int life; // expiry age, or 0 for no expiry
    int moving; // cleared when the piece settles
    char pad_8c[4];
};

struct DebrisSet {
    DebrisPiece pieces[DEBRIS_PIECES];
    int used; // reserved by an object
    ObjectState *owner;
    char pad_1208[8];
};

// per-piece data from the object file. handlers can interpret the same fields
// differently, especially height, speed and scale
struct DebrisParameters {
    unsigned int mesh; // mesh index in the object model
    // indices into debris_starts, debris_steps and debris_draws
    int start;
    int step;
    int draw;
    unsigned int life; // 0 disables ageing
    float position[3]; // local starting position
    float angles[3]; // about x, y and z, in degrees
    union {
        // a bounce leaves the piece this far above the point it met. for
        // debris_step_dragged, it is the radius of the piece's sphere
        float height;
        float width; // of debris_step_topple_bounce's rectangle, along z
    };
    union {
        float speed; // launch speed for debris_start_aimed
        float length; // of debris_step_topple_bounce's rectangle, along y
    };
    float velocity[3]; // initial velocity or spread by axis
    float spins[3]; // degrees per step
    // scales gravity, drag or lift depending on the handler
    float scale;
    float bounce; // normal speed retained after impact
    float friction; // tangential speed retained after impact
};

// dust puff settings passed to puff_add
struct DebrisPuff {
    // fraction of the piece velocity inherited by the puff
    float velocity_share;
    float alpha;
    float size;
    float drag;
    float rise;
    int life;
    int fade_from;
};

#define DEBRIS_WAY_KEPT 1
#define DEBRIS_WAY_NOT_KEPT -1

// scratch space shared across all pieces in one pass
struct DebrisPass {
    // debris_start_toward_camera points this vector from the camera target
    // toward the camera and sets its length to velocity[2]
    Vector way;
    Vector pad_10;
    Vector pad_20;
    // DEBRIS_WAY_KEPT would reuse the previous vector. no handler sets it
    int way_kept;
    char pad_34[12];
};

// free every set, but leave the pieces' nodes on their models
void debris_sets_reset(void);

// features 0 through 2 store the piece count in feature[1] and the
// DebrisParameters offset in feature[2]. offsets are relative to section 1 of
// the object file. without that section, feature[2] is an address
//
// except for take, each handler acts on the first set owned by the object and
// does nothing if there is none

// reserve a free set and one model node per piece. pieces stay inactive until
// feature 1 starts them. repeated calls can reserve multiple sets for the same
// object
int *debris_feature_take(int index, int *feature);
// detach the nodes and release one set
int *debris_feature_release(int index, int *feature);
// update active pieces using the lighting of the first piece
int *debris_feature_step(int index, int *feature);
int *debris_feature_queue(int index, int *feature);
// clear the set on the first step of the move
int *debris_feature_clear(int index, int *feature);
// feature 1 starts all pieces on the first step of the move
int *debris_feature_start(int index, int *feature);

// feature 22 shares two trail lists across all objects. the last release frees
// both. a failed particle_list_take leads to a null write
int *debris_trails_feature_take(int index, int *feature);
int *debris_trails_feature_release(int index, int *feature);
// feature 32 shares one list for debris_start_scatter_emitting
int *debris_scatter_feature_take(int index, int *feature);
int *debris_scatter_feature_release(int index, int *feature);

#endif
