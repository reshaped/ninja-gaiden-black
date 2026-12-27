// actor scripts animate a model one mesh at a time. actors can keep moving and
// drawing after their scripts end
#ifndef ACTOR_ACTOR_H
#define ACTOR_ACTOR_H

#include "actor/operand.h"
#include "unit/unit.h"

struct Model;
struct ModelNode;

#define ACTORS 512
#define ACTOR_PENDING_TAKES 128

// update velocity and spin before applying them to position and angles
#define ACTOR_POSITION 0 // relative to actor_place
#define ACTOR_VELOCITY 1
#define ACTOR_ACCELERATION 2
// wrap radians to [-pi, pi] and truncate to engine angles each step. apply
// rotations about local z, y, then x
#define ACTOR_ANGLES 3
#define ACTOR_SPIN 4
#define ACTOR_SPIN_RATE 5
#define ACTOR_SCALE 6
#define ACTOR_SCALE_FROM 7
#define ACTOR_SCALE_CHANGE 8
#define ACTOR_POINTS 9

// scale and alpha use normalized time p from 0 to 1. unknown curves interpolate
// linearly
#define ACTOR_EASE_LINEAR 0
#define ACTOR_EASE_SQUARE 1 // p * p
#define ACTOR_EASE_ROOT 2 // sqrt(p)
// curves from here on repeat
#define ACTOR_EASE_REPEATING 3
#define ACTOR_EASE_SINE 0x100 // sin(2 pi p) / 2
#define ACTOR_EASE_COSINE 0x101 // (1 - cos(2 pi p)) / 2

#define ACTOR_NO_FRAME 0xffff
#define ACTOR_NO_PART (-1)
#define ACTOR_LIFE_ENDLESS (-1)

// after frame_end, STOP advances one more mesh and stays there. that mesh must
// have a node
#define ACTOR_FRAMES_STOP 0
#define ACTOR_FRAMES_LOOP 1 // return to frame_start
#define ACTOR_FRAMES_END 2 // release the actor

// copy selected fields from the parent each step. setting a field by command
// clears its bit, except for owners, life or clearing a part or kind. direct
// writes through operands preserve every bit
#define ACTOR_INHERIT_OTHER 0x1
#define ACTOR_INHERIT_MODEL 0x2
#define ACTOR_INHERIT_NODE 0x4
#define ACTOR_INHERIT_OWNERS 0x8
#define ACTOR_INHERIT_ANIMATE 0x10
// with inherited life, ending the actor only stops its script
#define ACTOR_INHERIT_LIFE 0x20
#define ACTOR_INHERIT_FRAME 0x40 // current frame only
#define ACTOR_INHERIT_PLACE_KIND 0x80
#define ACTOR_INHERIT_TURN_KIND 0x100
#define ACTOR_INHERIT_PLACE_PART 0x200
#define ACTOR_INHERIT_TURN_PART 0x400
#define ACTOR_INHERIT_POSITION 0x800 // position only
#define ACTOR_INHERIT_TURNS 0x1000 // angles, spin and spin rate
#define ACTOR_INHERIT_SCALE 0x2000 // the scale and its tween
#define ACTOR_INHERIT_FACING 0x4000 // facing and facing_turns
#define ACTOR_INHERIT_ALPHA 0x8000 // tween parameters only
#define ACTOR_INHERIT_FADE 0x10000 // fade, fade_far and fade_near
#define ACTOR_INHERIT_ALL (-1)

// releasing model_unit always frees the actor. these flags add other owners
#define ACTOR_OWNED_BY_UNIT 0x1 // set on allocation
#define ACTOR_OWNED_BY_OTHER 0x2

// camera-facing axes used by facing and facing_turns
#define ACTOR_FACE_X 0x1
#define ACTOR_FACE_Y 0x10

enum ActorUnitKind {
    ACTOR_UNIT = 2, // Actor.unit
    ACTOR_UNIT_MODEL = 3, // Actor.model_unit
    ACTOR_UNIT_OTHER = 4, // Actor.other
    ACTOR_UNIT_PLAYER = 7
};

struct Actor {
    Unit *unit; // null marks a free slot
    Unit *model_unit; // script source
    Unit *other; // selected by script, or null
    Model *model; // model to draw, or null
    ModelNode *node; // node for the current frame, or null
    unsigned short id; // script ID in model_unit's model
    short argument; // script argument
    // steps remaining, or ACTOR_LIFE_ENDLESS. release on the next update at
    // zero
    short life;
    // exceeding either percentage frees the actor. compare CPU load and last
    // frame's mesh draws as a fraction of MESH_DRAWS. zero disables the limit
    unsigned char load_limit;
    unsigned char draw_limit;
    unsigned char owners; // ACTOR_OWNED_BY_ bits
    unsigned char animate; // nonzero to run node's texture animations
    unsigned char buffered; // nonzero to draw in DRAW_GROUP_BUFFER too
    char pad_1f;
    // releasing the parent leaves this pointer intact
    Actor *parent;
    int inherit; // ACTOR_INHERIT_ bits

    // mesh index or ACTOR_NO_FRAME. writing frame alone leaves node unchanged
    unsigned short frame;
    unsigned short frame_start; // loop target
    unsigned short frame_end;
    unsigned short frame_mode; // an ACTOR_FRAMES_
    // steps per mesh, zero to disable. advancing requires a model and a node
    // for each mesh. after STOP the next run draws its first mesh one step less
    short frame_steps;
    short frame_tick; // still 1 after ACTOR_FRAMES_STOP
    // actor_place takes the origin from place_kind and the axes from turn_kind.
    // place_part adds a local offset. turn_part adds a local rotation. setting
    // a part requires a valid unit of the corresponding kind
    unsigned short place_kind; // an ActorUnitKind, or 0 for none
    unsigned short turn_kind; // an ActorUnitKind, or 0 for none
    short place_part; // or ACTOR_NO_PART
    short turn_part; // or ACTOR_NO_PART
    // facing_turns replaces the base rotation when facing is set. enabling both
    // axes in facing_turns aims +z at the camera. facing then adds a quarter
    // turn about y for ACTOR_FACE_Y, otherwise x for ACTOR_FACE_X. apply the
    // actor's own angles last
    unsigned short facing;
    unsigned short facing_turns;
    float points[ACTOR_POINTS][4];
    // scale = ACTOR_SCALE_FROM + eased fraction * ACTOR_SCALE_CHANGE
    short scale_ease; // an ACTOR_EASE_
    short scale_steps; // 0 for no tween
    short scale_step; // elapsed steps
    char pad_d6[2];
    float alpha; // before fade and fade_unit scale it
    float alpha_from;
    float alpha_to;
    short alpha_ease; // an ACTOR_EASE_
    short alpha_steps; // 0 for no tween
    short alpha_step; // elapsed steps
    // multiply by this unit's alpha, or use 0 to skip
    unsigned short fade_unit;
    char pad_ec[4];
    // distance fade multiplies alpha by a factor clamped between 0 at fade_near
    // and 1 at fade_far
    float fade_far;
    float fade_near;
    short fade;
    char pad_fa[6];
    // four views of the same 32 bytes of script storage
    union {
        float values[8];
        float value_points[2][4];
        short words[16];
        unsigned short unsigned_words[16];
    };

    // unsupported operand types and indices return null
    float *variable(int kind, short index);
    short *word(int kind, short index);
    unsigned short *unsigned_word(int kind, short index);
    float *point(int kind, short index);
    Matrix *matrix(int kind, short index);
};

// child creation waits until actor_pending_takes_run
struct PendingTake {
    Actor *parent;
    Unit *unit;
    unsigned short id;
    short inherit_all;
    short argument;
    short pad_e;
};

extern PendingTake actor_pending_takes[ACTOR_PENDING_TAKES];
extern int actor_pending_take_count;

inline float *Actor::variable(int kind, short index)
{
    float *result = 0;
    switch (kind) {
    case ACTOR_OPERAND_PARENT:
        if (parent) {
            result = parent->variable(index, ACTOR_OPERAND_NO_INDEX);
        }
        break;
    case ACTOR_OPERAND_ALPHA:
        result = &alpha;
        break;
    case ACTOR_OPERAND_ALPHA_FROM:
        result = &alpha_from;
        break;
    case ACTOR_OPERAND_ALPHA_TO:
        result = &alpha_to;
        break;
    case ACTOR_OPERAND_VALUES:
        if (index >= 0 && index < sizeof(values) / sizeof(values[0])) {
            result = &values[index];
        }
        break;
    case ACTOR_OPERAND_SHARED_VARIABLES:
        if (index >= 0 && index < ACTOR_SHARED_VARIABLES) {
            result = &actor_shared_variables[index];
        }
        break;
    case ACTOR_OPERAND_FIXED:
        if (index == ACTOR_FIXED_1) {
            result = &actor_fixed_1;
        } else if (index == ACTOR_FIXED_2) {
            result = &actor_fixed_2;
        }
        break;
    case ACTOR_OPERAND_FADE_FAR:
        result = &fade_far;
        break;
    case ACTOR_OPERAND_FADE_NEAR:
        result = &fade_near;
        break;
    }
    return result;
}

// null for unknown selectors or an unset ACTOR_UNIT_OTHER
inline Unit *actor_unit(Actor *actor, unsigned short kind)
{
    Unit *result = 0;
    switch (kind) {
    case ACTOR_UNIT:
        result = actor->unit;
        break;
    case ACTOR_UNIT_MODEL:
        result = actor->model_unit;
        break;
    case ACTOR_UNIT_OTHER:
        // @hack redundant: assigning other directly would also copy null
        if (actor->other) {
            result = actor->other;
        }
        break;
    case ACTOR_UNIT_PLAYER:
        result = &units[0];
        break;
    }
    return result;
}

// initialize the actor pool before the first allocation. also discard queued
// children
void actors_reset(void);
// look for the script in the unit's model, then its carrier's. if the unit has
// no model, start at its carrier and try one carrier farther. an item's first
// owner substitutes for a missing carrier
//
// the parent supplies ACTOR_OPERAND_PARENT and inherited fields. inherit_all
// selects every field when a parent exists. return null if both searches fail
// or the pool is full
Actor *actor_take(Unit *unit, unsigned short id, short argument, Actor *parent,
                  short inherit_all);
// start without a parent and report success
bool actor_start(Unit *unit, unsigned short id, short argument);
// return the number of actors released
int actors_release_unit(Unit *unit);
// create queued children in request order
void actor_pending_takes_run(void);
// reaching the end of a script doesn't free the actor
void actor_scripts_step(void);
// update transforms and animation. an inheriting actor dies with its parent
// unless the parent's slot has already been reused. then it inherits from the
// new occupant
void actors_step(void);
// skip actors until they have both a model and a node. a failed actor_place
// also skips drawing. losing a node after a successful update can leave a
// queued draw with a null node
void actors_queue_meshes(void);
// set the current matrix to the actor's coordinate space. omit inactive parts
// and return false if either part is missing
bool actor_place(Actor *actor);

#endif
