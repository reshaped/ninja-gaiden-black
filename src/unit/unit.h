// characters, objects and items share 64 slots. only C++ can access the units
// array through this header
#ifndef UNIT_UNIT_H
#define UNIT_UNIT_H

#include "contact/contact.h"
#include "math/matrix.h"
#include "math/vector.h"

typedef struct Matrix Matrix;
typedef struct Model Model;
typedef struct ModelFile ModelFile;
typedef struct ModelNode ModelNode;
typedef struct SoundBank SoundBank;

#define UNITS 64
// carrier and hung_on use UNIT_NONE for no parent. unit_index and
// unit_index_of_kind return UNITS on failure
#define UNIT_NONE 0xff
#define UNIT_PARTS 32 // maximum per unit
#define UNIT_WHOLE UNIT_PARTS // in place of a part index
// the first three matrices track the unit's rotation
#define UNIT_OWN_MATRICES 3
#define UNIT_MATRICES (UNIT_OWN_MATRICES + UNIT_PARTS)

// in start_move, this flag makes the low byte an index into the character's
// UNIT_SLOT_MOVES table
#define UNIT_START_SLOT 0x8000

// Unit.motion_state
#define UNIT_MOTION_PLAYING 0
#define UNIT_MOTION_ENDED 1
#define UNIT_MOTION_HELD 2 // held by a motion command

// Unit.motion_mark is 0 unless the motion started or reached a mark this step
#define MOTION_MARK_STARTED 1
#define MOTION_MARK_REACHED 2 // MOTION_COMMAND_MARK

// Unit.move_due flags
#define UNIT_MOVE_DUE_ACTION 0x1
#define UNIT_MOVE_DUE_CLASS 0x2

// entries in Unit.file. objects use entries 1, 4 and 5 for other data
// (object/bursts.cpp)
//
// contact lists (contact/mark.h). the first short holds the unit's weight
#define UNIT_OWN_FILE_CONTACTS 0
#define UNIT_OWN_FILE_TURN_LIMITS 1 // array of TurnLimit
#define UNIT_OWN_FILE_LOOK_LIMITS 2 // LookLimits
#define UNIT_OWN_FILE_CAMERA 3 // ModelCameraSection
#define UNIT_OWN_FILE_DATA_FILE 4 // a character's UnitFile

// Unit.record indexes a separate table for each family
enum UnitFamily {
    UNIT_CHARACTER,
    UNIT_OBJECT,
    UNIT_ITEM,
    UNIT_NO_FAMILY = 0xff // the unit is free
};

// an item needs a nonzero subclass to strike. STRIKES_AGAIN bypasses the
// hit remembered for this move, but contact must still break for a step
#define ITEM_SUBCLASS_NO_STRIKE 0
#define ITEM_SUBCLASS_STRIKES_AGAIN 2

// part positions one and two steps ago
typedef struct PointHistory PointHistory;
struct PointHistory {
    Vector before;
    Vector before_last;
};

// character lights follow the position and rotation of their attachment part.
// other lights use local coordinates. direction uses tilt and (turn -
// ANGLE_HALF_TURN). a bug rotates spotlights and directional lights another
// quarter turn about world y
typedef struct UnitLight UnitLight;
struct UnitLight {
    float offset[4];
    int tilt; // in 65536ths of a turn
    int turn;
    float range;
    // linear attenuation is 3 * (falloff + 0.01) / range, or 1 at zero range
    float falloff;
    float color[3];
    char pad_2c[4];
    int on;
    int kind; // NodeLight kind
    int part; // attachment point for characters
    char pad_3c[4];
};

// called with the unit's index before its nodes are placed
typedef void (*UnitPlaceHook)(int index);

// the _by_age arrays hold the current step at index 0, the previous step at 1
// (_before) and two steps ago at 2 (_before_last). histories_shift advances
// them unless world_paused is set
typedef struct Unit Unit;
struct Unit {
    // the first three matrices track rotation by age. part i's matrix in unit
    // space follows at UNIT_OWN_MATRICES + i
    Matrix matrices[UNIT_MATRICES];
    // translation for matrices[0]
    union {
        struct {
            float position[3];
            char pad_8cc[4];
            float position_before[3];
            char pad_8dc[4];
        };
        Vector positions[3]; // by age
    };
    // displacement per step
    union {
        struct {
            float velocity[3];
            float velocity_w;
            float velocity_before[4];
        };
        Vector velocities[3]; // by age
    };
    Vector direction; // character's forward unit vector
    // displacement from the last contact pass
    Vector contact_travel;
    union {
        struct {
            // root motion in unit space
            float root_offset[3];
            char pad_94c[4];
            // character points use world space. object points start each step
            // in local space until a motion transforms them into world space.
            // points 0 and 1 are blade tips
            Vector points[UNIT_PARTS];
            PointHistory point_history[UNIT_PARTS];
        };
        // root_offset, all part points, then the history of each part
        Vector vectors[1 + UNIT_PARTS * 3];
    };
    // contacts by age
    UnitContacts contacts[3];
    UnitLight light;
    ModelFile *motion_file;
    SoundBank *sound_bank;
    ModelFile *file; // see UNIT_OWN_FILE_ for the entries
    Model *model;
    Model *second_model; // or null
    UnitPlaceHook place_hook; // or null
    // one node per part up to part_count
    ModelNode *part_nodes[UNIT_PARTS];
    // scales the nodes and the offsets of characters riding this unit
    float scale;
    // scales playback speed and a character's forward speed and turn rate
    float motion_rate;
    // resets to 1 each step before fades apply. range 0 to 1
    float alpha;
    union {
        struct {
            // CHAR_, SOBJ_ or ITEM_, depending on family
            unsigned short kind;
            unsigned short kind_before;
            unsigned short kind_before_last;
        };
        unsigned short kind_by_age[3];
    };
    short coloring; // model color variant
    union {
        struct {
            unsigned short move; // MOVE_NONE for none
            unsigned short move_before;
            unsigned short move_before_last;
        };
        unsigned short move_by_age[3];
    };
    // initial move, MOVE_NONE or a character slot flagged with UNIT_START_SLOT
    unsigned short start_move;
    unsigned short bound_stage; // stage used for file lookup
    unsigned short stage; // current stage or STAGE_ID_NONE
    union {
        struct {
            unsigned short motion; // current move's motion
            unsigned short motion_before;
            unsigned short motion_before_last;
        };
        unsigned short motion_by_age[3];
    };
    union {
        struct {
            unsigned char family; // a UnitFamily
            unsigned char family_before;
            char family_before_last;
        };
        unsigned char family_by_age[3];
    };
    union {
        struct {
            // distinguishes units of the same family and kind
            unsigned char number;
            unsigned char number_before;
            char number_before_last;
        };
        unsigned char number_by_age[3];
    };
    // identifier for map and decision scripts
    unsigned char tag;
    unsigned char fresh; // 1 on the first step
    // 0 hides the unit. attached items and children inherit shown and
    // sounds_and_effects_off from the topmost carrier each step
    unsigned char shown;
    char casts_shadow; // initially 0 for objects
    // 1 suppresses new sounds and effects. effect_start still allows
    // EFFECT_KAGE_GLOW and EFFECT_BOKU
    unsigned char sounds_and_effects_off;
    union {
        struct {
            unsigned char move_class;
            unsigned char move_class_before;
            unsigned char move_class_before_last;
        };
        unsigned char move_class_by_age[3];
    };
    union {
        struct {
            unsigned char move_subclass; // MOVE_SUBCLASS_ or ITEM_SUBCLASS_
            unsigned char move_subclass_before;
            unsigned char move_subclass_before_last;
        };
        unsigned char move_subclass_by_age[3];
    };
    // parent set by unit_children_make or, for objects, unit_hang_in_place.
    // UNIT_NONE if unattached
    unsigned char hung_on;
    union {
        struct {
            // carrier index or UNIT_NONE. detaching via unit_hang_from leaves
            // carrier and carrier_part unchanged
            unsigned char carrier;
            unsigned char carrier_before;
            unsigned char carrier_before_last;
        };
        unsigned char carrier_by_age[3];
    };
    union {
        struct {
            // attachment point on the carrier. UNIT_WHOLE attaches to the whole
            // unit. an item with no attachment point uses
            // ITEM_CARRIER_PART_NONE
            unsigned char carrier_part;
            char carrier_part_before;
            char carrier_part_before_last;
        };
        unsigned char carrier_part_by_age[3];
    };
    unsigned char unk_27a6; // unit_children_make sets it. nothing reads it
    unsigned char volume; // map volume or VOLUME_NONE
    unsigned char room; // map room or ROOM_NONE
    char unk_27a9; // KIND_SCRIPT_UNK_27A9 sets it. nothing reads it
    // MOTION_REQUEST_ from character/move.h for this step
    unsigned char motion_request;
    // zero unless the motion started or reached a mark this step
    unsigned char motion_mark;
    unsigned char motion_state; // a UNIT_MOTION_ state
    unsigned char held_end_state; // MOTION_HELD_END_ in motion/motion.h
    // UNIT_MOVE_DUE_ flags apply only this step and only if motion_request is 0
    char move_due;
    // total model parts. unit_part_count counts active parts
    unsigned char part_count;
    char part_used[UNIT_PARTS]; // 0 for a part that isn't drawn
    unsigned char part_entries[UNIT_PARTS]; // in the model's part tree
    unsigned char record; // the unit's index in its family's tables
    char pad_27f1[15];
};

// automatic numbering starts here
#define UNIT_FREE_NUMBER_FIRST 0x80
// request the first free number
#define UNIT_NUMBER_FREE 0xff

#ifdef __cplusplus
extern Unit units[UNITS]; // [0] is the player. unit/units.asm defines them
#define PLAYER_BODY 0
#define PLAYER_HAND_FIRST 5
#define PLAYER_HAND_SECOND 11

// @hack spelling: pass the index through a byte parameter instead of taking
// &units[index] directly
inline Unit *unit_by_byte_index(unsigned char index)
{
    return &units[index];
}
inline bool unit_begins_move(Unit *unit, unsigned short move)
{
    return unit->move == move && unit->move_before != move;
}

// first unused number at or above UNIT_FREE_NUMBER_FIRST for this family and
// kind. only the unsigned short specialization exists
//
// @hack link: using a template instead of a plain function keeps left_item_make
// from holding values in registers across this call
template <class Kind>
unsigned char unit_free_number(unsigned char family, Kind kind);
#endif

#endif
