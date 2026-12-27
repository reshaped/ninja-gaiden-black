// object moves live in section 1 of the model file. rebinding a move replaces
// the drive, setup, features and transitions but can leave the rules in force
#ifndef OBJECT_STATE_H
#define OBJECT_STATE_H

#include "math/matrix.h"
#include "math/vector.h"
#include "object/info.h"
#include "unit/unit.h"

struct DriveBlock;
struct ObjectCommand;
struct ObjectRulesHead;

#define OBJECT_POINTS 32
#define OBJECT_TAKEN 2 // pooled records per object
// the move starts with an ObjectRulesHead
#define OBJECT_MOVE_RULES 0x1000

struct ObjectPart {
    float position[4]; // in the object's space
    // part drives rotate this matrix. other commands leave it at the base
    // matrix
    Matrix matrix;
    unsigned char used;
    unsigned char entry; // mesh index in the object's model
    unsigned char z_bias; // 1 to 15, or 0 for none
    char pad_53[13];
};

// pooled record and its release callback
struct TakenEntry {
    void (*release)(void *taken);
    void *taken;
};

#define OBJECT_POINT_NO_PART (-1) // the object itself, not a part

// sound or rumble source attached to the object or one of its parts
struct ObjectPoint {
    float offset[4]; // in the space of its part
    float point[4]; // world position at the last step
    char part; // invalid parts fall back to the object
    unsigned char index; // index in object_points, unused
    unsigned char key; // lookup key for object_point_take_for_key
    unsigned char used;
    ObjectPoint *next; // in the state's list
    char pad_28[8];
};

// the state of one object, at object_states[Unit.record]
struct ObjectState {
    Matrix carrier_matrix; // last world transform of the carrier part
    Matrix on_carrier; // object relative to that part
    Vector home; // spawn position
    float mark[3]; // saved by the RANGE_MARK commands
    char pad_9c[4];
    Unit *unit;
    unsigned char made; // set on creation, unused
    unsigned char next_move; // pending while move_requested is set
    unsigned char move_requested;
    // copied to Unit.shown only on change
    unsigned char shown;
    int age; // steps since creation
    unsigned int move_steps; // steps in this move
    // waves and SETUP_COMMAND_SOUND_EVERY follow this clock. only certain part
    // steps and PART_COMMAND_ADVANCE_CLOCK advance it
    float clock;
    // last rate from PART_COMMAND_ADVANCE_CLOCK, unused
    float clock_rate;
    // null until the first move with rules
    ObjectRulesHead *rules;
    DriveBlock *drive;
    ObjectCommand *transitions;
    int *setup; // a SETUP_ kind, then its words
    // FEATURES_LIST and the list's offset. any other first word means none
    int *features;
    char pad_cc[4];
    ObjectPart parts[UNIT_PARTS];
    // slot 0 holds a Steering or GlowSlot, slot 1 a PointSpring
    TakenEntry taken[OBJECT_TAKEN];
    Vector shift; // map displacement per step
    int shift_steps;
    char pad_cf4[12];
    ObjectPoint *points; // head of the sound and rumble list
    unsigned char part_count;
    // last unit to trigger a transition by contact, unused
    unsigned char trigger;
    unsigned char shown_before; // previous step's visibility
    char pad_d07[9];
};

extern ObjectState object_states[OBJECTS];
extern ObjectPoint object_points[OBJECT_POINTS];

// reset states, carrier keys, feature handlers, part drives, debris, lights and
// mesh sets. only the first echo is cleared. objects stay allocated
void objects_reset(void);
// release pooled records and points. part drives survive the reset and may
// affect the next object to use this state
void object_state_reset(ObjectState *state);
// clear the part count, flags, mesh indices and z biases. reset rotations to
// the base matrix and zero the positions if requested
void object_parts_reset(ObjectState *state, int positions);
// bind the current move's tables. a missing section 1 causes a null read
void object_state_bind_move(Unit *unit);

// queue every object for drawing. skip updates only if the current and previous
// frames are both paused
//
// transitions run before the pending move takes effect. move 0 releases the
// object. otherwise update its placement on the carrier, run the drive, setup
// and features, then finish with object_state_step
void objects_task(void);
// on a move change, bind the new tables, reset the step counter, rebuild the
// parts and run the feature entry handlers
void object_move_enter(int index);
// apply the carrier's transform to the object's local pose
void object_place_on_carrier(int index);
// update points and parts, save the new pose relative to the carrier and
// advance both step counters
void object_state_step(int index);

// return the point for key. allocate the first point from the shared pool or
// return null if the pool is full
//
// a second key returns null. retrying can create a cycle that traps
// object_state_step in its point loop
ObjectPoint *object_point_take_for_key(ObjectState *state, unsigned char key);

#endif
