// decision and staged programs supply simulated input for one step

#include "character/current.h"
#include "character/hand.h"
#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"
#include "item/table.h"

#define GESTURE_END (GESTURE_PUSH + 1)

void current_stand_in_gesture(unsigned char gesture)
{
    if (gesture < GESTURE_END &&
        current_state->stand_in.gesture_count < STAND_IN_LIST) {
        current_state->stand_in
            .gestures[current_state->stand_in.gesture_count++] = gesture;
    }
}

void current_stand_in_press(unsigned char key)
{
    if (key < PAD_KEYS_LOW &&
        current_state->stand_in.press_count < STAND_IN_LIST) {
        current_state->stand_in.presses[current_state->stand_in.press_count++] =
            key;
    }
}

void current_stand_in_slot_press_class(int item_class)
{
    int item = unit_slot_item_with_class(current_unit, item_class);
    // @hack redundant: item >= 0, true for every slot item
    if (item >= 0 && item < ITEM_NONE &&
        current_state->stand_in.slot_press_count < STAND_IN_LIST) {
        current_state->stand_in
            .slot_presses[current_state->stand_in.slot_press_count++] = item;
    }
}

void current_stand_in_slot_press_component(int component)
{
    int item = unit_slot_item_with_component(current_unit, component);
    // @hack redundant: item >= 0, true for every slot item
    if (item >= 0 && item < ITEM_NONE &&
        current_state->stand_in.slot_press_count < STAND_IN_LIST) {
        current_state->stand_in
            .slot_presses[current_state->stand_in.slot_press_count++] = item;
    }
}

void current_stand_in_hold(unsigned char key)
{
    if (key < PAD_KEYS_LOW &&
        current_state->stand_in.hold_count < STAND_IN_LIST) {
        current_state->stand_in.holds[current_state->stand_in.hold_count++] =
            key;
    }
}

void current_stand_in_slot_hold_class(int item_class)
{
    int item = unit_slot_item_with_class(current_unit, item_class);
    // @hack redundant: item >= 0, true for every slot item
    if (item >= 0 && item < ITEM_NONE &&
        current_state->stand_in.slot_hold_count < STAND_IN_LIST) {
        current_state->stand_in
            .slot_holds[current_state->stand_in.slot_hold_count++] = item;
    }
}

void current_stand_in_slot_hold_component(int component)
{
    int item = unit_slot_item_with_component(current_unit, component);
    // @hack redundant: item >= 0, true for every slot item
    if (item >= 0 && item < ITEM_NONE &&
        current_state->stand_in.slot_hold_count < STAND_IN_LIST) {
        current_state->stand_in
            .slot_holds[current_state->stand_in.slot_hold_count++] = item;
    }
}
