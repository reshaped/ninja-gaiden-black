// MESH_KIND_COMMAND nodes run a command on creation, placement, drawing and
// release. node_joint_place handles MESH_KIND_JOINT nodes
#ifndef MODEL_NODE_COMMAND_H
#define MODEL_NODE_COMMAND_H

#include "math/matrix.h"
#include "math/vector.h"

struct MeshCommand;
struct ModelNode;
struct Unit;

// creation and release hooks ignore nodes without commands
int node_command_start_if_any(ModelNode *node); // returns 0
void node_command_release_if_any(ModelNode *node);

// enter with the node's matrix current. movement commands update it in place
void node_command_step(Unit *unit, ModelNode *node);
// queue the node and its morphs or the command's replacement meshes. glare and
// pair commands queue extra nodes
void node_command_queue(Unit *unit, ModelNode *node);

#define NODE_SWINGS 16

// all other swing styles hinge about the mesh's local x axis
#define MESH_SWING_PENDULUM 10

#define NODE_SWING_KICK 5 // duration in steps

struct NodeSwing {
    ModelNode *node; // or null while the swing is free
    short style;
    unsigned short kick; // kick steps left
    float angle; // radians. hinges use angle <= -0.4
    float speed; // hinge speed in radians per step
    // world position. a pendulum swings freely, a hinge keeps this point
    // directly below the node
    Vector point;
    Vector previous; // previous world position
    union {
        Matrix hinge; // the mesh's angles as a turn. row 0 is the axis
        struct {
            // local rotation axis from straight down to the pendulum point
            Vector axis;
            Vector velocity; // subtracted from the point each step
            Vector origin; // where the node was a step ago
            float unk_60[4];
        };
    };
};

extern NodeSwing node_swings[NODE_SWINGS];

// return 0 if the pool is full. hinges start at -45 degrees but inherit the
// previous occupant's motion
int node_swing_add(ModelNode *node, short *style);
// return 0 if the node has no swing
int node_swing_free(ModelNode *node);
// rotate the current matrix, holding the swing angle while paused. hinges avoid
// the capsules on parts 6 and 12
void node_swing_apply(ModelNode *node, Unit *unit);
// kick all visible hinges in the range. each mesh must have a node
void unit_node_swings_kick(short index, short mesh_index, short count);

#define NODE_TILTS 26

// NodeTilt.flags
#define NODE_TILT_RISING 0x1 // easing to its target, or there
#define NODE_TILT_FALLING 0x2 // easing to 0, or there
#define NODE_TILT_BOUNCE 0x4 // turns back once it is there

// adjacent slots form pairs (0 and 1, 2 and 3, ...). partners ease together
// between zero and their target angles in radians
struct NodeTilt {
    ModelNode *node; // or null while the tilt is free
    NodeTilt *partner;
    unsigned short flags; // 0 while only its partner has been eased
    int left; // steps left of total
    int total;
    float angle;
    float from;
    float to;
    float target; // 30 degrees for an even tilt, -30 for an odd one
    char pad_24[0xc];
    Vector axis; // the x axis, turned by its mesh's angles
};

typedef void (*NodeTiltVisitor)(NodeTilt *tilt, int argument);

extern NodeTilt node_tilts[NODE_TILTS];

// start at zero radians but keep any steps left by the previous occupant or
// partner. return 0 if the pool is full
int node_tilt_add(ModelNode *node, void *unused);
// return 0 if the node has no tilt
int node_tilt_free(ModelNode *node);
// apply the angle even when paused. idle tilts occasionally rock back and forth
void node_tilt_apply(ModelNode *node);
// visit each mesh in the tilt_mesh range. the model needs a node at the start
// of the range and another beyond its end
void unit_node_tilts_each(Unit *unit, NodeTiltVisitor visitor, int argument);
// maximum remaining steps across the unit's tilts
int unit_node_tilts_steps_left(Unit *unit);

// these visitors move both partners over the given number of steps

// reverse direction for one round trip. skip unflagged tilts and those already
// bouncing
void node_tilt_reverse_bouncing(NodeTilt *tilt, int steps);
void node_tilt_rise_once(NodeTilt *tilt, int steps); // ease it to its target
void node_tilt_fall_once(NodeTilt *tilt, int steps); // ease it to 0

// advance the spin unless paused, then rotate the current matrix. returns 0
int node_spin_apply(MeshCommand *command);

// an exhausted pool freezes the aim and suppresses pair and glare draws.
// failing to add an extra model node can leave a null pointer for the draw or
// release path, including MeshExtra

// pitch commands rotate the current matrix. MESH_AIM_PAIR updates part 1 of the
// unit. pause holds the angles
int node_aim_command_step(Unit *unit, ModelNode *node, MeshCommand *command);
// free the slot and its extra nodes. return 0 if no slot was assigned
int node_aim_command_release(ModelNode *node, MeshCommand *command);
// always returns 0
int node_aim_pair_queue(Unit *unit, ModelNode *node);
// queue the camera-facing nodes only when the glare points toward the camera.
// return 0 if the pool is full and this node has no slot
int node_aim_glare_queue(Unit *unit, ModelNode *node);
// snap a CHAR_HELI glare toward point within its angle limits. return 0 for
// other units or before the glare's first update
int unit_glare_aim_at(Unit *unit, const float *point);

// lateral offsets from part 0. positive x is left
#define CHAIN_SIDE_X 1.6039F

// only MESH_EXTRA_CHAIN_WHEELS advances while the game runs. returns 0
int node_extra_step(MeshCommand *command, Unit *unit, ModelNode *node);
// return 1 for a chain on a non-tank or for links without a free slot. part
// copies return 0 even if no slot was available and nothing was queued
//
// @bug memory: returning 1 for MESH_EXTRA_CHAIN_WHEELS leaves a matrix on the
// stack
int node_extra_queue(Unit *unit, ModelNode *node, MeshCommand *command);
// release extra nodes and pool slots. returns 0
int node_extra_release(MeshCommand *command, ModelNode *node);
// report both tracks' last displacements along part 0's z axis. return 0 before
// the first step without writing either result. a character without a chain can
// receive another character's displacement
int unit_chain_moved(Unit *unit, float *left, float *right);

// enter with the unit matrix current. save the resulting matrix on the node.
// D3DTS_WORLD1 uses the parent part, D3DTS_WORLD2 the midpoint between parent
// and node. the parent needs a parent of its own
//
// exhausted state or command pools leave the node unchanged. a full matrix pool
// leads to a null dereference at draw time. SCENE_TOMB_KASEK and
// SCENE_MAKAI_21_SPRAYS hide selected joints on CHAR_KASEK and CHAR_KOT_W.
// CHAR_HYU_L and CHAR_HYU_R use triple scale
void node_joint_place(Unit *unit, ModelNode *node, float alpha);

#endif
