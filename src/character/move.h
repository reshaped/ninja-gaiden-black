// moves and action lists in the character file
#ifndef CHARACTER_MOVE_H
#define CHARACTER_MOVE_H

#include "character/file.h"

struct Unit;

#define MOVE_NONE 0xffff

// Ryu's move lists in the character file
#define RYU_UNCOUNTED_PAD_DROP_MOVES 0x44
// TRAIT_WAIT_FOR_HIT delays defeat during these hits, then skips the normal
// wait. Ryu's item gets STRIKE_KIND_RYU_OVERRIDE against the target's root
#define RYU_DELAYED_DEFEAT_MOVES 0x47
#define RYU_RESTART_COUNTDOWN_MOVES 0x48
#define RYU_SKIP_NEAREST_LOOK_MOVES 0x65

#define MOVE_CLASS_GROUND 0 // rests on a surface
#define MOVE_CLASS_ALOFT 1 // velocity set by the action
// attached to a pole, wire or ledge that carries the character
#define MOVE_CLASS_HOLD_TARGET 2
// snap back to the supporting surface if a step leaves it
#define MOVE_CLASS_KEPT_ON_REST 3
#define MOVE_CLASS_AFLOAT 4 // stay at the water surface
// underwater velocity comes from the action
#define MOVE_CLASS_UNDERWATER 5
// the sentinel's MoveClass.first stores the total move count
#define MOVE_CLASS_END 6

#define MOVE_SUBCLASS_DEFAULT 0
#define MOVE_SUBCLASS_STRIKE 1 // aimed by contact
#define MOVE_SUBCLASS_STRUCK 2 // hit reaction
#define MOVE_SUBCLASS_NO_MOVE 3 // set by unit_move_clear
// inherit the host's move, look and response to items
#define MOVE_SUBCLASS_HUNG 4

#define MOVE_EVENT_NONE 0xff
// maximum items per move
#define MOVE_ITEMS 8
// same convention as HAND_NUMBER_ANY in item/hand.h
#define MOVE_ITEM_ANY_NUMBER 0xff
#define MOVE_PART_NONE 0xff
#define MOVE_PARTNER_NONE 0xffff

// start from the first frame or blend from the previous motion
#define MOTION_REQUEST_START 1
#define MOTION_REQUEST_BLEND 2

// UNIT_MOVES is indexed by move number
struct Move {
    unsigned short next; // successor when the motion ends
    unsigned short motion;
    unsigned short partner; // partner's unit kind
    unsigned char action;
    // part that drives movement, or MOVE_PART_NONE. RULE_KIND_MOVE_PART
    // overrides this field
    unsigned char part;
    float speed; // forward distance per step
};

// each entry in UNIT_MOVE_CLASSES covers moves from first up to but excluding
// the next class boundary
struct MoveClass {
    unsigned char number; // a MOVE_CLASS_ value
    unsigned char subclass; // a MOVE_SUBCLASS_ value
    unsigned short first;
};

// an action in a list of UNIT_ACTION_LISTS, which ends with ACTION_NONE
struct ListedAction {
    unsigned char action;
    unsigned char steps; // minimum class_steps
};

// the action step can trigger events for both a move and a hit
struct MoveEvent {
    int effect; // effect kind or MOVE_EVENT_NONE
    int unit; // item unit index for EFFECT_UFO
    // other effects target this unit or a linked unit encoded in part with
    // LINKED_PART
    int part;
    int rumble; // rumble ID for the player's pad or RUMBLE_NONE
};

// items to equip for this move
struct MoveItems {
    unsigned char count;
    char pad_1;
    unsigned short items[MOVE_ITEMS];
    // item unit number, or MOVE_ITEM_ANY_NUMBER
    unsigned char numbers[MOVE_ITEMS];
};

// transition_choose clears these fields before each program
extern MoveEvent move_event;
extern MoveItems move_items;
// a hit can trigger a second, distinct effect in the same step. action.cpp
// reads these three ints as the first fields of MoveEvent, in order
extern int move_event_pending; // the effect, or MOVE_EVENT_NONE
extern int move_event_pending_unit;
extern int move_event_pending_part;
extern int move_event_rumble; // hit rumble or RUMBLE_NONE
// rumble for the reaction move or RUMBLE_NONE
extern int reaction_rumble;

// test membership in the specified move list. MOVE_NONE never qualifies
int unit_move_listed(Unit *unit, unsigned short move, int list);
// test action list membership and the entry's minimum class_steps
int unit_action_listed(Unit *unit, int list, unsigned char action);

// save action, action_next and class_steps in the two-entry snapshot history
void current_actions_keep(void);
// initialize the move and renew any hold. ACTION_REVIVE_LINKS restores
// links before refilling health
void current_move_begin(void);
// start a move on the current unit, restore its body matrix and apply the
// move's shift and turn rules. current_move_start_next blends into the
// successor using MOVE_RULES_BEFORE
void current_move_start(unsigned short move);
void current_move_start_next(void);

// start the motion and run the first update. ignore non-character indices.
// unit_move_start_next blends into the successor
void unit_move_start(unsigned short index, unsigned short move);
void unit_move_start_next(unsigned short index);
// set move, class, subclass and action. leave the unit unchanged if the move
// has no class
void unit_move_set(Unit *unit, unsigned short move);
// return 1 and fill either non-null output. return 0 without writing if no
// class contains move
int unit_move_class_find(Unit *unit, unsigned short move, unsigned char *number,
                         unsigned char *subclass);
// switch to move_class and clear the character's move and action
void unit_move_clear(unsigned short index, unsigned char move_class);
// start or blend the motion according to request. reset move and chain counters
void unit_motion_start(Unit *unit, unsigned char request);
// motion events and rules can advance the class and action_next independently
// before the next move starts. advancing the class ends holds and releases the
// unit from a hang. refresh the blow stance rule, position mode and kotei
void unit_move_update(Unit *unit);

// successor or MOVE_NONE for an invalid move
unsigned short unit_move_next(Unit *unit, unsigned short move);
// action or ACTION_NONE for an invalid move
unsigned char unit_move_action(Unit *unit, unsigned short move);
// return null for a missing table or an out-of-range move
Move *unit_move(Unit *unit, unsigned short move);
// return the move for slot, or 0 for slot 0 or a missing table
unsigned short unit_move_for_slot(Unit *unit, unsigned char slot);
inline unsigned short unit_move_for_slot_inline(Unit *unit, unsigned char slot)
{
    if (!slot) {
        return 0;
    }
    unsigned short *moves =
        (unsigned short *)unit_section(unit, UNIT_SLOT_MOVES);
    if (!moves) {
        return 0;
    }
    return moves[slot];
}

#endif
