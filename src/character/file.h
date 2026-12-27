// sections and record layouts in the character file
#ifndef CHARACTER_FILE_H
#define CHARACTER_FILE_H

struct HoldRule;
struct KeyedRecord;
struct ListedAction;
struct Move;
struct MoveClass;
struct Reaction;
struct Strike;
struct Unit;
struct UnitRule;
struct UnitRuleRange;

enum UnitSection {
    UNIT_MOVES,
    UNIT_MOVE_CLASSES,
    UNIT_SLOT_MOVES,
    UNIT_RULES,
    UNIT_RULE_RANGES,
    UNIT_TRAITS,
    UNIT_TRANSITIONS,
    UNIT_MOVE_LISTS,
    UNIT_ACTION_LISTS,
    UNIT_STRIKES,
    UNIT_REACTION_GROUPS,
    UNIT_HITS,
    UNIT_HOLD_RULES,
    UNIT_STATE_SCALES,
    UNIT_KEYED_RECORDS,
    UNIT_TABLES,
    UNIT_DECISIONS,
    UNIT_SECTIONS
};

// the first list applies to all moves. the next six correspond to move classes
// 0 through 5
#define UNIT_TRANSITION_LISTS 7
#define UNIT_FILE_TABLES 5

#define REACTION_PART_KEY_ANY 0xff // match any part

// match the first four fields against the incoming blow and test the defender's
// condition. a null reactions pointer ends the section
struct ReactionGroup {
    // REACTION_PART_KEY_ANY matches any part. zero is the wildcard for side,
    // stance and unit_class
    unsigned char part_key;
    unsigned char side;
    unsigned char stance;
    unsigned char unit_class;
    unsigned short condition; // primary UnitCondition only
    unsigned short value;
    Reaction *reactions;
};

// relocation and validation start at the first reactions pointer. each step
// skips the next group's eight-byte header
struct GroupReactions {
    union {
        Reaction *reactions;
        int reactions_offset; // until unit_file_relocate
    };
    char next_group[8];
};

struct GroupReactionsTable {
    char first_group[8];
    GroupReactions groups[1];
};

// active hit for a character state. UNIT_CONDITION_END terminates the table
struct UnitHit {
    // UnitCondition plus an optional move_steps test or UNIT_TEST_UNCHAINED
    unsigned short condition;
    unsigned short value;
    unsigned short steps;
    unsigned char strike_kind; // same IDs as Strike
    // skip difficulty scaling and swap player and foe sides for hit detection.
    // neutral stays neutral
    unsigned char unscaled;
    unsigned char target_mode; // a HIT_TARGET_
    char pad_9[3];
    float scale; // damage multiplier
};

// which contacts count as a hit in current_hit_by_find
#define HIT_TARGET_ALONE 0 // body only
#define HIT_TARGET_BY_ITEM 1 // carried item only
#define HIT_TARGET_EITHER 2 // item, or body during a chain

// hold damage multiplier for a character state. UNIT_CONDITION_END terminates
// the table
struct UnitStateScale {
    unsigned short condition; // a UnitCondition
    unsigned short value;
    float scale;
};

// the file stores section and list offsets relative to the file start. on first
// access, unit_section turns them into pointers. null means absent
struct UnitFile {
    Move *moves; // indexed by move number
    // the MOVE_CLASS_END sentinel stores the total move count in first
    MoveClass *move_classes;
    unsigned short *slot_moves; // the move for each slot
    UnitRule *rules; // any order, terminated by kind 0
    UnitRuleRange *rule_ranges; // indexed by rule kind
    unsigned char *traits; // zero-terminated
    union {
        // each list of transition programs ends with a null pointer
        unsigned char ***transitions;
        int **transition_offsets;
    };
    union { // null-terminated array of lists
        unsigned short **move_lists; // ends with MOVE_NONE
        int *move_list_offsets;
    };
    union { // null-terminated array of lists
        ListedAction **action_lists; // ends with ACTION_NONE
        int *action_list_offsets;
    };
    Strike *strikes; // terminated by move == MOVE_NONE
    union {
        ReactionGroup *reaction_groups;
        GroupReactionsTable *group_reactions;
    };
    UnitHit *hits;
    HoldRule *hold_rules;
    UnitStateScale *state_scales;
    KeyedRecord *keyed_records;
    union {
        void **tables; // UNIT_FILE_TABLES entries, player only
        int *table_offsets;
    };
    int *decisions; // zero-terminated decision programs
};

// relocate file offsets exactly once, on first access through unit_section
void unit_file_relocate(UnitFile *file);
// save the first and last rule of each kind. leave both null for absent kinds
void unit_rule_ranges_fill(UnitFile *file);

// return the section or null for a missing file, missing section or invalid
// character. first access relocates and validates the file and indexes the
// rules. files without moves repeat this on every access
void *unit_section(Unit *unit, unsigned char section);

#define HOLD_KINDS 12

// partner's hold kind. adjacent kinds pair up from 0/1 to 10/11
extern unsigned char hold_kind_partners[HOLD_KINDS];

// skip the chapter defeat tally without setting defeat_uncounted
#define TRAIT_DEFEAT_IGNORED 1
// skip support checks and disallow ground actions
#define TRAIT_NO_REST 2
// zero health doesn't trigger defeat. explicit defeat requests still work
#define TRAIT_NO_DEFEAT 3
// delay defeat during Ryu's listed hits (RYU_DELAYED_DEFEAT_MOVES). also
// required by the near-wall and zero-health strike tests
#define TRAIT_WAIT_FOR_HIT 4
#define TRAIT_HEADROOM 5 // probe overhead clearance
#define TRAIT_HEADROOM_SHORT 6 // only on the ground, up to 2 units
#define TRAIT_GROUND_PROBE 7 // probe below the character
#define TRAIT_AHEAD_PROBE 8 // probe in front of the character
// probe for support ahead at ledge height and track edges while afloat. raise
// the upper bound on ledge height from 1.1 to 2.1 units
#define TRAIT_LEDGES 9
// use the supporting face as ground. probe below steep faces except on the
// first step from level ground
#define TRAIT_GROUND_FROM_REST 0xa
// transition_choose checks the guard button for every action, a short list of
// action_next values or an extended list, respectively
#define TRAIT_GUARD_HELD 0xb
#define TRAIT_GUARD_HELD_SOME 0xc
#define TRAIT_GUARD_HELD_MORE 0xd
// align body_up with the supporting surface on the ground
#define TRAIT_BODY_UP_FROM_REST 0xe
#define TRAIT_STRUCK_SPRAY 0xf // spray on a fatal hit
// ignore item hits during a skinned pass unless an item response rule overrides
// it (effect/skinned.h)
#define TRAIT_SKINNED_UNSTRUCK 0x10
// omit from the chapter defeat tally like a hanging character. still allow
// drops unless defeat_uncounted was set separately
#define TRAIT_DEFEAT_UNCOUNTED 0x11
#define TRAIT_TOUCH_COSTLIER 0x12 // raise targeting cost
#define TRAIT_WATER_PROBE 0x13 // check water depth
#define TRAIT_BLOW_WALL 0x14 // check for a wall behind the defender
#define TRAIT_DEFEAT_COUNTED 0x15 // override hanging and TRAIT_DEFEAT_UNCOUNTED
#define TRAIT_NOT_STRUCK_AHEAD 0x17 // suppress struck_ahead
// in mission play, set defeat_uncounted on victims of this character
#define TRAIT_VICTIMS_UNCOUNTED 0x18

int unit_has_trait(Unit *unit, int trait);

// a hit pending in the snapshot suppresses STATE_BEFORE lookups below
#define STATE_NOW 0
#define STATE_BEFORE 1 // previous step

// first matching hit on the root of the character's hang chain, or null
UnitHit *unit_hit(unsigned short index, int previous);
// last step's strike kind, or STRIKE_KIND_NONE
int unit_hit_kind(unsigned short index);
// current hit damage multiplier or 0 without a hit. difficulty affects only
// non-player hits with unscaled clear
float unit_hit_scale(unsigned short index);

// hold damage uses the difficulty multiplier, or 1 for the player and unscaled
// hits. for CHAR_MIST and CHAR_MIMIC, also multiply by the combined number of
// active HOLD_AT_PLACE holders of those kinds if any
float unit_hold_scale(unsigned short index);
// among consecutive records matching the same condition and value, select by
// the snapshot's chain_contacts count (zero-based). if the count runs past the
// group, return null unless the table ends there. in that case repeat the last
// record
UnitStateScale *unit_state_scale(unsigned short index, int previous);

// defeat sound by character kind, or -1 if absent
int unit_defeat_sound(unsigned short index);

#endif
