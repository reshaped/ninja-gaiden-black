// invalid characters return zero or null unless stated otherwise
#ifndef CHARACTER_QUERY_H
#define CHARACTER_QUERY_H

#include "math/vector.h"

struct Unit;

#define OTHERS_MARKS 128 // capacity of others_marks
// last set collected by unit_others_mark_within. w stores the radius
extern Vector others_marks[OTHERS_MARKS];
// exclusion radius for unit_open_pressed
#define OTHERS_MARK_RADIUS 3.0F

// ground actions require MOVE_CLASS_GROUND or MOVE_CLASS_KEPT_ON_REST. hanging,
// TRAIT_NO_REST, ACTION_INACTIVE, HOLD_BLOCK_GROUND_7, HOLD_BLOCK_GROUND_8 and
// HOLD_AT_PLACE block them. so do scenes without scene_as_in_play and
// POSITION_APPLY_OFFSETS during motions_task
int unit_can_act(Unit *unit);
// unit must be a character. the player also needs player_control
int unit_enabled(Unit *unit);
void unit_enabled_set(unsigned short index, char enabled);
bool unit_enabled_at(unsigned short index);
// idle actions count only in decision group 1. a controller, carrier or
// defeat rules out idle
int unit_program_idle(unsigned short index);
// check whether the action allows an X interaction or an event trigger. holds
// and pending hits block both. ground strikes without position offsets can
// qualify after the last chain ends or one step after a blend if the unit isn't
// charging
int unit_action_open(Unit *unit);
// test for a new X press with an interruptible action and no opposing marks
// within OTHERS_MARK_RADIUS
int unit_open_pressed(Unit *unit);
// movement check for player_may_open_menu. holds and pending hits block it.
// if the class has no allowed first move, the motion must come from the
// character, its partner or the common set
int unit_move_ready(Unit *unit);
int unit_is_charging(Unit *unit);
// both checks require a non-null unit. moves that skip area triggers also
// suppress camera recentering and the pad drop tally and change push weight
int ryu_skips_area_triggers(Unit *unit);
int ryu_skips_nearest_look(Unit *unit);
// require a character of the specified kind and a move in its list
int unit_of_kind_move_listed(Unit *unit, int kind, unsigned short move,
                             int list);

// first move in the default subclass of move_class, or MOVE_NONE
unsigned short unit_class_first_move(Unit *unit, int move_class);
// first move in the current class's default subclass, or MOVE_NONE. only
// ground, afloat and underwater qualify. exclude hit reactions,
// ACTION_COLUMN_ALONG_HEADING_UP actions and both reverse probes
unsigned short unit_class_first_move_allowed(Unit *unit);
// successor's move class or 0 if missing
int unit_move_next_class(Unit *unit, int move);
// rumble for the successor's class, or RUMBLE_NONE. MOVE_NONE, REACTION_STAY
// and REACTION_PARRY_IN_PLACE share a separate rumble
int unit_move_rumble(Unit *unit, int move);
// elapsed steps in the current move
int unit_move_steps_at(unsigned short index);

// return the stored partner index or find a unit of the kind specified by the
// move. return UNITS if neither exists
unsigned short unit_partner_index(unsigned short index);
// the unit that unit hangs from, or null
Unit *unit_hang_unit(Unit *unit);
// true for either side of a hold
int unit_in_hold(unsigned short index);
// test KEYED_THROUGH_HOLD for a hit from owner while unit is held in move
int unit_has_keyed_through_hold(unsigned short owner, Unit *unit, int move);

// return the item or ITEM_NONE. slots beyond the character's own continue
// through its linked units in order. if supplied, number receives the item unit
// number or HAND_NUMBER_ANY. an invalid character leaves it unwritten
int unit_slot_item(Unit *unit, int *number, unsigned short slot);
// only the player needs a key item in the inventory to grant this use
int unit_key_item_allows(Unit *unit, int use);

// item_target_answer selects a response to contact. attachment codes choose
// moves by item. their animations are unknown
enum ItemAnswer {
    ITEM_ANSWER_NONE = 0,
    ITEM_ANSWER_ATTACH_1 = 1,
    ITEM_ANSWER_ATTACH_2 = 2,
    ITEM_ANSWER_NOT_STRUCK = 3,
    ITEM_ANSWER_ATTACH_7 = 7
};

#define ITEM_ANSWER_ALLOWS_ATTACH(answer)                                      \
    ((answer) == ITEM_ANSWER_ATTACH_1 || (answer) == ITEM_ANSWER_ATTACH_2 ||   \
     (answer) == ITEM_ANSWER_ATTACH_7)

// response to an item without a character carrier. return
// ITEM_ANSWER_NOT_STRUCK, the item rule's value or 0 if absent.
// MOVE_SUBCLASS_HUNG uses the carrier's rules and state but retains its own
// invulnerability flag
int unit_item_answer(Unit *unit, Unit *other);

// whether unit took a blow in this step or the last
int unit_blow_just_taken(Unit *unit);
// return the striking item and its owner through the two outputs. a direct hit
// has no item. owner may also be null. return 0 without writing if no attacker
// is recorded
int unit_blow_striker_and_owner(Unit *unit, Unit **striker, Unit **owner);
// test the carrier's strike from the previous step against
// TRANSITION_HIT_STRIKE (object/command.h). index may refer to any unit family
int unit_carrier_strike_before_listed(unsigned short index);

// unit must be a valid character. find an opposing mark within radius,
// measuring to its edge with vertical separation doubled. zero radius disables
// the distance limit. ignore neutral, defeated and inactive characters and the
// unit's hold partner. may change matrix_current
int unit_others_mark_within(Unit *unit, float radius);
// return stick deflection up to PAD_STICK_FULL and write its world direction to
// *way. return 0 at rest and leave *way alone
int unit_stick_direction(Vector *way, Unit *unit);
// copy three floats per non-null output. ground is the last support normal
// while able to act, rest the last support normal regardless. always returns 0
int unit_ground_normals_get(float *ground, float *rest, unsigned short index);
// test for support under the unit or its carrier. on success write the surface
// word if face is non-null
int unit_rest_face_get(unsigned short *face, Unit *unit);

// apply part 0's horizontal motion, then snap to reachable ground above or
// below. accepts any unit family
void unit_step_to_ground(Unit *unit);
// minimum fall speed per step outside all rooms
#define DROP_SPEED 0.45F
#define DROP_RESTED 1 // support found
#define DROP_UNRESTED 2 // no surface below
// if the character falls faster than DROP_SPEED outside every room, return it
// to its last standing point in move 0 and report DROP_RESTED or DROP_UNRESTED.
// return 0 otherwise
int unit_drop_to_rest(int index);

#endif
