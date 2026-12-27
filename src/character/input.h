// a character reads a controller or a PadStandIn filled by its decision program
#ifndef CHARACTER_INPUT_H
#define CHARACTER_INPUT_H

#include "math/vector.h"

struct Unit;

// PlayPad.swing and PlayPad.push
#define GESTURE_SWING 1
#define GESTURE_PUSH 2

// stick deflection thresholds from game/pads.h
#define STICK_REST 0x1 // below PAD_STICK_TILTED
#define STICK_TILTED 0x2 // below PAD_STICK_PUSHED
#define STICK_PUSHED 0x4
#define STICK_OFF_REST (STICK_TILTED | STICK_PUSHED)

// stick direction relative to the character's heading
#define STICK_QUARTER_REST 0
#define STICK_QUARTER_BEHIND 1
#define STICK_QUARTER_AHEAD 2
#define STICK_QUARTER_SIDE 3 // left or right

// default age limit for a key press, in steps
#define INPUT_RECENT_STEPS 12

// capacity of each PadStandIn list
#define STAND_IN_LIST 3

// slot queries compare the key with the item, its class_id or its component
enum SlotMatch { SLOT_MATCH_ITEM, SLOT_MATCH_CLASS, SLOT_MATCH_COMPONENT };

struct StickView {
    int heading; // in the state's heading space
    // push direction in body space. defaults to heading for stand-ins and when
    // the pad reports no push
    int push_heading;
    unsigned short length; // 0 to PAD_STICK_FULL
    unsigned char band; // one STICK_ bit, or a stand-in's stick_bands
    char pad_b;
};

// input for one step. a stand-in can set multiple stick bands at once
struct PadStandIn {
    Vector stick; // world direction, any length
    unsigned char stick_bands; // STICK_ mask
    unsigned char gesture_count;
    unsigned char press_count;
    unsigned char slot_press_count;
    unsigned char hold_count;
    unsigned char slot_hold_count;
    unsigned char gestures[STAND_IN_LIST]; // GESTURE_ values
    unsigned char presses[STAND_IN_LIST]; // PAD_KEY_ values
    // item IDs for newly pressed slots
    unsigned short slot_presses[STAND_IN_LIST];
    unsigned char holds[STAND_IN_LIST]; // PAD_KEY_ values
    char pad_25;
    // item IDs for held slots
    unsigned short slot_holds[STAND_IN_LIST];
};

struct InputQuery {
    // PAD_KEY_ or the item, class or component to find in a slot
    int key;
    // if set, the stick at the time of the press must match both masks
    int stick_test;
    unsigned char bands; // STICK_ bits
    char pad_9;
    unsigned short sectors; // a mask for angle_in_sectors
    // accept presses aged skip through limit steps. skip == 0 restricts the
    // search to the newest group. transition_search_forward checks the oldest
    // group and ignores both bounds. see input/pad_queue.h
    int limit;
    int skip;
};

// transition_choose sets current_pad before testing input. a clear input_on
// disables all press, hold and gesture tests. stand-in events have no age, so
// they ignore steps, limit and skip

// test for a stick gesture. current_has_gesture_within also limits the age of
// its start, in steps
int current_has_gesture(int gesture);
int current_has_gesture_within(int gesture, unsigned short steps);

// test for a recent press. current_pressed_in overrides the age bounds.
// current_pressed_toward also checks stick deflection and direction
int current_pressed(int key);
int current_pressed_in(int key, int limit, int skip);
int current_pressed_toward(int key, unsigned char bands,
                           unsigned short sectors);
int current_query_pressed(InputQuery *query);
// search slot keys using the given SlotMatch. return the first matching item or
// ITEM_NONE
int current_slot_pressed(int match, int key);
int current_slot_pressed_in(int match, int key, int limit, int skip);
int current_slot_pressed_toward(int match, int key, unsigned char bands,
                                unsigned short sectors);

// test whether the hold count has reached steps
int current_held(int key, unsigned short steps);
// return the first held item meeting the duration and SlotMatch tests, or
// ITEM_NONE
int current_slot_held(int match, unsigned short steps, int key);

// check the item ID range. only the player also checks item_unavailable
int current_item_usable(int item);
// append the next copy of item and its unit number to move_items. return 1 if
// any slot on this unit or its linked units holds item, even if all copies are
// taken or move_items is full. return 0 if absent
int move_item_take(int item);
// return the slot's item or ITEM_NONE. for a controller, slot 0 corresponds to
// PAD_KEYS_LOW and pad_actions maps each key to a slot
int current_slot_item(int slot);

// test the newest group of presses for any character, regardless of
// transition_search_forward
int unit_pressed(Unit *unit, int key);
int unit_slot_pressed(Unit *unit, int slot);
// test hold duration in steps for a key or slot
int unit_held(Unit *unit, int key, unsigned short steps);
int unit_slot_held(Unit *unit, int slot, unsigned short steps);

// append input for the current step. ignore full lists, gestures above
// GESTURE_PUSH and keys at or above PAD_KEYS_LOW. slot calls append the first
// item of the requested class or component, if present
void current_stand_in_gesture(unsigned char gesture);
void current_stand_in_press(unsigned char key);
void current_stand_in_slot_press_class(int item_class);
void current_stand_in_slot_press_component(int component);
void current_stand_in_hold(unsigned char key);
void current_stand_in_slot_hold_class(int item_class);
void current_stand_in_slot_hold_component(int component);

// update stick direction and deflection for view_mode. disabling input centers
// the stick
void current_stick_view_update(void);
// clear the unit's pad queue at the end of the step, if it has a pad
void unit_pad_queue_restart(Unit *unit);
// convert the pad's mash gauge to a STICK_ band using the player's MashRate for
// this difficulty. return STICK_REST without a pad, health or rate table
unsigned char unit_mash_band(Unit *unit);

#endif
