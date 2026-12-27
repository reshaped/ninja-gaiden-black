// doors, gates and other stage objects run one move at a time. each move
// defines the object's parts, how it moves and when to switch moves
#ifndef OBJECT_OBJECT_H
#define OBJECT_OBJECT_H

#include "math/matrix.h"
#include "math/vector.h"
#include "unit/unit.h"

#define OBJECT_NO_KIND 0xffff

// attachments reuse the number, move and info_byte fields for unit indices and
// the carrier's part
struct ObjectPlacement {
    // world coordinates on creation, relative to the carrier's part on
    // attachment
    union {
        Vector position;
        float position_floats[4];
    };
    Matrix matrix; // orientation
    unsigned short kind;
    union {
        unsigned char number; // the object's Unit.number
        unsigned char unit; // object to attach
    };
    union {
        unsigned char move;
        unsigned char carrier; // unit to attach it to
    };
    union {
        unsigned char info_byte; // for ObjectInfo.info_byte
        unsigned char part; // of the carrier, or UNIT_WHOLE
    };
    char pad_55;
    // use the stage's files and place the object in room. if stage is
    // stage_id_count() or room is ROOM_NONE, infer both from position
    unsigned short stage;
    unsigned char room;
};

// an empty key also has family UNIT_NO_FAMILY
#define CARRIER_KEY_NO_NUMBER 0xff
#define CARRIER_KEY_NO_KIND 0xffff

// objects_task detaches the object if its carrier changes family. character
// carriers are exempt. only the stored family is checked
struct CarrierKey {
    unsigned char family;
    unsigned char number;
    unsigned short kind;
};

extern CarrierKey carrier_keys[UNITS]; // by the object's index

// object_make, object_move_restart and object_move_enter need a model node for
// each part. a missing mesh or an empty node pool causes a null write

// return the new object's unit index, or UNITS if either pool is full or the
// object's model or file is missing
int object_make(const ObjectPlacement *placement);
// free the object, features and models. use unit_remove_object to stop sounds
// and remove attached units too
void object_release(Unit *unit);
// start at the origin in move 1 with identity rotation, number and info_byte
// zero, and no kind, stage or room
void object_placement_reset(ObjectPlacement *placement);
// choose the lowest unused number for this kind, or UNITS if all are taken
void object_placement_pick_number(ObjectPlacement *placement);
// find the first object matching kind and number. replace any pending move and
// rebuild the current move's parts immediately. the requested move starts next
// step. requesting the current move keeps its step counter. return the unit
// index or -1 if no object matches
int object_move_restart(ObjectPlacement *placement);
// queue a move for the next step. move 0 releases the object. return 1 on
// success or 0 if an earlier request takes precedence
int object_move_request(unsigned char index, unsigned char move);
// apply offset in map coordinates over the given number of steps, replacing any
// remaining shift. zero steps moves immediately. reject negative steps, null
// offsets and units that aren't objects
bool object_move_by(unsigned char index, const Vector *offset, int steps);

// attach placement->unit to the carrier's part. the local transform takes
// effect next step. UNIT_NONE detaches the object
void object_attach(ObjectPlacement *placement);
// both helpers attach matching objects to part 0, even if the carrier itself
// matches. see TRANSITION_HANG_ON_OBJECT for changes in position and rotation

// attach all SOBJ_PY_DR001, SOBJ_PY_DREXT, SOBJ_PY_DRENT and SOBJ_PY_MIROR
// objects in STG_PYRMD_01
void object_attach_doors_and_mirror(unsigned char index);
// attach the first SOBJ_TM_ELVSW
void object_attach_switch(unsigned char index);

#define OBJECT_LET_GO_BY_KIND 1 // any object, move depends on kind
#define OBJECT_LET_GO_KHORM_MOVE_2 2 // SOBJ_TM_KHORM only
#define OBJECT_LET_GO_KHORM_MOVE_8 3 // SOBJ_TM_KHORM only
#define OBJECT_LET_GO_MOVE_4 5 // any object
#define OBJECT_LET_GO_MOVE_3 7 // any object
// detach the first matching object from carrier and restart it in the selected
// move. OBJECT_LET_GO_BY_KIND detaches any kind but restarts only
// SOBJ_CH_BENCH, SOBJ_CH_POLE2, SOBJ_CH_GAREK and SOBJ_HE_ARSKL. unknown modes
// do nothing
void object_let_go(unsigned char how, unsigned char carrier);

// create ITEM_AR_TH for SOBJ_CH_BENCH, SOBJ_CH_POLE2, SOBJ_CH_GAREK or
// SOBJ_HE_ARSKL
#define OBJECT_HANG_ON_AR_TH 0
#define OBJECT_HANG_ON_SA_TH 4 // ITEM_SA_TH for SOBJ_PY_ARMA1
#define OBJECT_HANG_ON_AB_TH 6 // ITEM_AB_TH for SOBJ_HE_ARSKL
// create an item for owner at an eligible object, restart the object in its
// attached move and attach it to the item. unknown modes, no candidates and
// failed item creation leave the scene unchanged. if every candidate lies
// directly ahead of the camera, the selection can leave the index uninitialized
void object_hang_on_new_item(unsigned char how, unsigned char owner);

// save one object's mesh nodes across a change of parts
void object_parts_keep(int index);
// reuse saved nodes by mesh, free unmatched nodes and allocate any missing ones
void object_parts_restore(Unit *unit);
// copy part count to ObjectInfo and mesh indices and usage flags to Unit.
// update Unit.shown only when visibility changes
void object_parts_load(Unit *unit);
// find the nearest active part in world space. return 0 for non-objects or when
// no part is closer than 10,000 units
unsigned char object_part_nearest(unsigned char index, const Vector *point);

// a move without rules inherits the previous move's list
#define RULE_LOOK_TARGET 0 // unit_look_target_choose may pick it
#define RULE_TOUCH_PREFERRED 1 // touch_candidate_choose prefers its points
#define RULE_RECEIVES_NO_SHADOWS 2 // the shadow passes skip it
#define RULE_NEAREST_AHEAD 3 // current_nearest_object_ahead counts it
// use move 0xf for arrows that hit an object point, even for ARW03
#define RULE_ARROW_ATTACH_OVERRIDE 4

// COMMANDS_END terminates the list
struct ObjectRule {
    int kind; // RULE_ key
    int value; // used by LOOK_TARGET and TOUCH_PREFERRED
    int unk_8;
    int unk_c;
};

// optional header before the move's drive
struct ObjectRulesHead {
    int flags; // only OBJECT_MOVE_RULES is read
    union {
        int offset; // first rule relative to section 1
        ObjectRule *address; // direct address without a section
    };
};

// the last matching rule wins. leave *out alone if none applies. rules must be
// non-null. LOOK_TARGET and TOUCH_PREFERRED return their stored values,
// RECEIVES_NO_SHADOWS writes 0, and NEAREST_AHEAD and ARROW_ATTACH_OVERRIDE
// write 1
void object_rules_answer(int key, int *out, ObjectRulesHead *rules, Unit *unit);
// missing rules and non-object units default to 0 for look and touch, 1 for
// shadows
int object_is_look_target(int index);
int object_is_touch_preferred(int index);
int object_receives_shadows(int index);

// return the last hit transition's mode. TRANSITION_ON_DOWNWARD_STRIKE counts
// as TRANSITION_HIT_STRIKE. return -1 for non-objects and moves without a hit
// transition
int object_hit_mode(int index);
// require FEATURE_DEBRIS without FEATURE_DEBRIS_CLEAR. SOBJ_PY_PYRMD also
// requires move 9
int object_features_have_debris_without_clear(int index);
// after an object hit, request ITEM_MOVE_GONE for ITEM_ARW02 and move 2 for
// ITEM_ARW03. leave other items alone
void item_request_on_hit(int index);

#endif
