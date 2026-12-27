#ifndef CHARACTER_BLOW_H
#define CHARACTER_BLOW_H

#include "character/move.h"
#include "math/vector.h"

struct Reaction;
struct Unit;

enum ContactKind {
    CONTACT_NONE,
    CONTACT_SELF, // the character struck itself
    // a strike against the character or a linked unit, or a paired item from
    // item_unit_pair_partner
    CONTACT_STRUCK,
    CONTACT_HIT // unit from hit_by
};

struct Contact {
    unsigned char kind; // a ContactKind
    // struck part encoded with LINKED_PART, or UNIT_WHOLE
    unsigned char part;
    // RULE_KIND_PART_HEALTH maps the part to a reaction key and a health word.
    // both default to zero. an invalid word spares the struck part.
    // the loss share rule can still damage another part or unit
    unsigned char part_key;
    unsigned char word;
    unsigned short index; // unit index or UNITS
    char pad_6[2];
    Unit *unit;
};

// reaction tables test the resulting stance. CHAIN_OPEN and CHAIN_CONTINUE
// take their names from STANCE_RULE_FIRST_THEN_CHAIN. other rules can
// select either stance directly
#define BLOW_STANCE_NONE 0
#define BLOW_STANCE_DEFAULT 1
#define BLOW_STANCE_NO_HEALTH 2
#define BLOW_STANCE_TENFOLD 3 // ten times normal damage
#define BLOW_STANCE_FIVEFOLD 4 // five times normal damage, never set
#define BLOW_STANCE_GUARD 5
#define BLOW_STANCE_BEFORE_CHAIN 6
#define BLOW_STANCE_CHAIN_OPEN 7
#define BLOW_STANCE_CHAIN_CONTINUE 8
// rule 7 always selects this. rule 12 uses it when guard fails. rule 10
// uses it before and during the chain, then only for a missed guard within
// the post-chain window
#define BLOW_STANCE_GUARD_FALLBACK 9
#define BLOW_STANCE_11 11 // only rule 1 selects this reaction key
#define BLOW_STANCE_HOLD 12
// Ryu's reaction groups for this stance test the equipped item component
#define BLOW_STANCE_BY_COMPONENT 13

// Blow.hit_level. the reaction table tests the low bits separately. the
// other two flags can force the defender back to the default stance
#define HIT_LEVEL_REACTION_2 0x02
#define HIT_LEVEL_REACTION_4 0x04
#define HIT_LEVEL_BREAKS_GUARD 0x08
#define HIT_LEVEL_BREAKS_CHAIN_CONTINUE 0x10

// four 90-degree sectors in the defender's body space. the x labels describe
// travel, so a hit from positive x travels toward BLOW_SIDE_MINUS_X
#define BLOW_SIDE_AHEAD 1
#define BLOW_SIDE_BEHIND 2
#define BLOW_SIDE_MINUS_X 3
#define BLOW_SIDE_PLUS_X 4

// both grounded classes require a supporting surface tilted at most 60 degrees
#define BLOW_CLASS_OTHER 1
#define BLOW_CLASS_GROUNDED 2 // on the ground
#define BLOW_CLASS_GROUNDED_AT_REST 3 // in MOVE_CLASS_KEPT_ON_REST
#define BLOW_CLASS_AFLOAT 4
#define BLOW_CLASS_UNDERWATER 5
#define BLOW_CLASS_HOLD_TARGET 6

// wall in the path of the blow
#define BLOW_WALL_NEAR 1 // closer than 1.5 world units
#define BLOW_WALL_FAR 2

__declspec(align(16)) struct Blow {
    unsigned char pending; // awaiting the action step
    unsigned char taken; // 1 until the step after pending clears
    unsigned char kind; // the kind of strike, or STRIKE_KIND_NONE
    unsigned char part; // copied from Contact along with part_key
    unsigned char part_key;
    unsigned char side; // a BLOW_SIDE_
    unsigned char face; // x direction even for a front or rear hit
    // reaction tables test the defender's stance. holds, health, rules and
    // input determine it unless a keyed record from the owner or the hit level
    // overrides the result
    unsigned char stance;
    unsigned char unit_class; // defender's BLOW_CLASS_
    // BLOW_WALL_ if the wall probe found a wall, otherwise zero
    unsigned char wall;
    // last step the defender was within 1.5 units of the contact's carrier or,
    // without a carrier, the contact itself
    unsigned char near;
    // hit by the defender's own item. a character contact can also set this by
    // mistake
    unsigned char own;
    // any set bit allows damage on parry, except for ACTION_SILENT_PARRY
    unsigned char hit_level;
    unsigned char attacker_family; // a UnitFamily
    // recent presses by a character attacker
    unsigned char jump_recent;
    unsigned char special_attack_recent;
    unsigned char slot_0_recent;
    // a reaction tested a recent press. clear the attacker's input queue
    unsigned char queue_restart;
    // delay before the action step handles this hit. a pending hit with less
    // time left takes priority
    unsigned char wait_steps;
    // slow steps left after a hit launches the defender
    unsigned char slowed_steps;
    unsigned char hit_cooldown; // steps before another hit can land
    // reaction move's action or the fallback from reaction.h
    unsigned char action;
    unsigned short hitter; // unit index from the contact
    unsigned short attacker; // result of current_attacker_index
    // item's first owner or the attacker. UNITS for none
    unsigned short owner;
    // the attacker's move_before or the item's character_move
    unsigned short move;
    // class_id of the attacking item or the character's first slot
    unsigned short item_class;
    // damage multiplier for parries with hit_level set and reactions with a
    // REACTION_FINAL_LEVEL_ test
    float scale;
    char pad_24[0xc];
    Vector direction; // unit vector along the blow
    Unit *attacker_unit;
    Unit *owner_unit; // null for a non-character owner
    Reaction *reaction; // selected reaction or null
    MoveItems items; // move_items at impact
    char pad_66[0xa];
};

// resolve contact, apply damage and credit the attacker. return 1 for a
// reaction move. only immediate reactions write *next.
//
// a reaction with ACTION_TAKE_HOLD returns early with 0 before damage. damage
// can change the reaction. if the new lookup fails, keep the damage but discard
// the hit and skip attacker credit
int current_blow_resolve(unsigned short *next);

// classify the current defender for the reaction table
unsigned char current_blow_class(void);
// return the attacker's hang root or UNIT_NONE. use the item's carrier if it is
// a character, except for ITEM_D_WAVE. ignore CONTACT_HIT during a pending hit.
// also ignore another hit from the same unit during MOVE_SUBCLASS_STRUCK unless
// the action is ACTION_HOLD_HIT_OWNER
int current_attacker_index(void);
// write a unit vector along the blow using kind, attacker and attacker_unit.
// default to a hit from directly ahead
void blow_direction(Vector *to, Blow *blow);

// test for a reaction to this character's attacks since the move started.
// ACTION_SILENT_PARRY never counts. null returns 0
int unit_dealt_blow(Unit *unit);
// return 1 for contact and copy its unit index if requested. return 0 without
// writing otherwise. either argument may be null
int unit_contact_index_get(unsigned short *index, Unit *unit);
// test whether the pending attacker or, failing that, the CONTACT_STRUCK unit
// lacks a character carrier. return 0 if neither exists. unit must be a
// character
int unit_striker_carrier_gone(Unit *unit);

// add the hit on the current unit to the attacking character's streak. restart
// its timer and record the hit in the defender's decision block. a qualifying
// move consumes Ryu's streak_bonus
void unit_blow_streak_add(Unit *unit);
// end the streak at timeout, after taking a hit or after an untallied parry.
// while the last target is still active, pause the timer during its non-parry
// hit reaction or the attacker's ACTION_ALIGN_SURFACE on the ground
void current_streak_step(void);

#endif
