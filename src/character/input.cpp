#include "character/current.h"
#include "character/heading.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "character/transition.h"
#include "game/pads.h"
#include "input/pad_queue.h"
#include "item/inventory.h"
#include "item/table.h"
#include "math/angle.h"
#include "unit/unit.h"

int current_query_slot_pressed(int match, InputQuery *query);
int pad_event_toward(PadEvent *event, unsigned char bands,
                     unsigned short sectors);
int item_matches(int key, int match, int item);

int current_slot_pressed(int match, int key)
{
    InputQuery query;
    query.stick_test = 0;
    query.bands = 0;
    query.sectors = 0;
    query.limit = INPUT_RECENT_STEPS;
    query.skip = 0;
    query.key = key;
    return current_query_slot_pressed(match, &query);
}

int current_slot_pressed_in(int match, int key, int limit, int skip)
{
    InputQuery query;
    query.stick_test = 0;
    query.bands = 0;
    query.sectors = 0;
    query.key = key;
    query.limit = limit;
    query.skip = skip;
    return current_query_slot_pressed(match, &query);
}

int current_pressed_toward(int key, unsigned char bands, unsigned short sectors)
{
    InputQuery query;
    query.limit = INPUT_RECENT_STEPS;
    query.skip = 0;
    query.key = key;
    query.stick_test = 1;
    query.bands = bands;
    query.sectors = sectors;
    return current_query_pressed(&query);
}

int current_slot_pressed_toward(int match, int key, unsigned char bands,
                                unsigned short sectors)
{
    InputQuery query;
    query.limit = INPUT_RECENT_STEPS;
    query.skip = 0;
    query.key = key;
    query.stick_test = 1;
    query.bands = bands;
    query.sectors = sectors;
    return current_query_slot_pressed(match, &query);
}

int current_query_pressed(InputQuery *query)
{
    int found = 0;
    if (!current_state->input_on) {
        return 0;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        PadEvent event;
        PadEvent *out = 0;
        if (query->stick_test) {
            out = &event;
        }
        found = pad_queue_find(out, query->limit, current_pad, query->key,
                               query->skip, transition_search_forward);
        if (query->stick_test && found) {
            found = pad_event_toward(out, query->bands, query->sectors);
        }
    } else {
        // @hack redundant: the count tested before the loop that tests it
        if (current_state->stand_in.press_count) {
            for (int i = 0; i < current_state->stand_in.press_count; i++) {
                if (query->key == current_state->stand_in.presses[i]) {
                    found = 1;
                    break;
                }
            }
        }
        if (query->stick_test && found &&
            (!(query->bands & current_state->stand_in.stick_bands) ||
             !angle_in_sectors(current_state->stick.heading, query->sectors))) {
            found = 0;
        }
    }
    return found;
}

int current_query_slot_pressed(int match, InputQuery *query)
{
    int result = ITEM_NONE;
    if (!current_state->input_on) {
        return ITEM_NONE;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        PadEvent event;
        PadEvent *out = 0;
        if (query->stick_test) {
            out = &event;
        }
        for (int i = 0; i < PAD_KEYS_HIGH; i++) {
            // @hack spelling: copy skip and limit to locals instead of passing
            // the fields directly
            int skip = query->skip;
            int limit = query->limit;
            if (pad_queue_find(out, limit, current_pad, PAD_KEYS_LOW + i, skip,
                               transition_search_forward)) {
                int item = current_slot_item(i);
                if (item_matches(query->key, match, item)) {
                    result = item;
                    break;
                }
            }
        }
        // a failed stick test rejects the first match, and no other is tried
        if (query->stick_test && result >= 0 && result < ITEM_NONE &&
            !pad_event_toward(out, query->bands, query->sectors)) {
            result = ITEM_NONE;
        }
    } else {
        // @hack redundant: the count tested before the loop that tests it
        if (current_state->stand_in.slot_press_count) {
            for (int i = 0; i < current_state->stand_in.slot_press_count; i++) {
                if (item_matches(query->key, match,
                                 current_state->stand_in.slot_presses[i])) {
                    result = current_state->stand_in.slot_presses[i];
                    break;
                }
            }
        }
        if (query->stick_test && result >= 0 && result < ITEM_NONE &&
            (!(query->bands & current_state->stand_in.stick_bands) ||
             !angle_in_sectors(current_state->stick.heading, query->sectors))) {
            result = ITEM_NONE;
        }
    }
    return result;
}

// test stick deflection at the press against bands and direction against
// sectors in the current view
int pad_event_toward(PadEvent *event, unsigned char bands,
                     unsigned short sectors)
{
    int result = 0;
    if (!event) {
        return 0;
    }
    if (bands & stick_band(event->stick_length)) {
        int view_heading = matrix_view_heading(&current_state->heading_space,
                                               current_state->view_mode);
        result = angle_in_sectors(event->stick_angle + view_heading, sectors);
    }
    return result;
}

int current_held(int key, unsigned short steps)
{
    int result = 0;
    if (!current_state->input_on) {
        return 0;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        return pad_key_held(current_pad, key, steps);
    }
    // @hack redundant: the count tested before the loop that tests it
    if (current_state->stand_in.hold_count) {
        for (int i = 0; i < current_state->stand_in.hold_count; i++) {
            if (key == current_state->stand_in.holds[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int current_slot_held(int match, unsigned short steps, int key)
{
    int result = ITEM_NONE;
    if (!current_state->input_on) {
        return ITEM_NONE;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        for (int i = 0; i < PAD_KEYS_HIGH; i++) {
            // @hack redundant: current_pad read and tested again each pass
            int pad = current_pad;
            if (pad >= 0 && pad < PAD_PORTS &&
                steps <= play_pads[pad].held_steps_high[i]) {
                int item =
                    unit_slot_item(current_unit, 0, pad_actions[pad].slots[i]);
                if (item_matches(key, match, item)) {
                    result = item;
                    break;
                }
            }
        }
    }
    // @hack redundant: the count tested before the loop that tests it
    else if (current_state->stand_in.slot_hold_count) {
        for (int i = 0; i < current_state->stand_in.slot_hold_count; i++) {
            if (item_matches(key, match,
                             current_state->stand_in.slot_holds[i])) {
                result = current_state->stand_in.slot_holds[i];
                break;
            }
        }
    }
    return result;
}

int item_matches(int key, int match, int item)
{
    int result = 0;
    switch (match) {
    case SLOT_MATCH_ITEM:
        if (key == item) {
            result = 1;
        }
        break;
    case SLOT_MATCH_CLASS:
        if (key == item_class_id_inline(item)) {
            result = 1;
        }
        break;
    case SLOT_MATCH_COMPONENT:
        if (key == item_component_inline(item)) {
            result = 1;
        }
        break;
    }
    return result;
}

int current_item_usable(int item)
{
    int result = 0;
    if (item >= 0 && item < ITEM_NONE) {
        if (current_index != 0 || !item_unavailable(item)) {
            result = 1;
        }
    }
    return result;
}

int move_item_take(int item)
{
    int found = 0;
    int taken = 0;
    for (int i = 0; i < move_items.count; i++) {
        if (item == move_items.items[i]) {
            taken++;
        }
    }
    int slots = (current_state->linked.count + 1) * CHARACTER_SLOTS;
    for (int i = 0; i < slots; i++) {
        int number = MOVE_ITEM_ANY_NUMBER;
        if (item == unit_slot_item(current_unit, &number, i)) {
            found = 1;
            if (taken == 0) {
                if (move_items.count < MOVE_ITEMS) {
                    move_items.items[move_items.count] = item;
                    move_items.numbers[move_items.count] = number;
                    move_items.count++;
                }
                break;
            }
            taken--;
        }
    }
    return found;
}

int current_slot_item(int slot)
{
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        return unit_slot_item(current_unit, 0,
                              pad_actions[current_pad].slots[slot]);
    }
    return unit_slot_item(current_unit, 0, slot);
}

int unit_pressed(Unit *unit, int key)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (!state->input_on) {
        return 0;
    }
    if (state->pad < PAD_PORTS) {
        // @hack spelling: pass a local copy instead of state->pad
        int pad = state->pad;
        result = pad_queue_find_newest(0, pad, key, INPUT_RECENT_STEPS);
    }
    // @hack redundant: the count tested before the loop that tests it
    else if (state->stand_in.press_count) {
        for (int i = 0; i < state->stand_in.press_count; i++) {
            if (key == state->stand_in.presses[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int unit_slot_pressed(Unit *unit, int slot)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (!state->input_on) {
        return 0;
    }
    if (state->pad < PAD_PORTS) {
        result = pad_queue_find_newest(
            0, state->pad, PAD_KEYS_LOW + pad_actions[state->pad].slots[slot],
            INPUT_RECENT_STEPS);
    }
    // @hack redundant: the count tested before the loop that tests it
    else if (state->stand_in.slot_press_count) {
        int item = unit_slot_item(unit, 0, slot);
        for (int i = 0; i < state->stand_in.slot_press_count; i++) {
            if (item == state->stand_in.slot_presses[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int unit_held(Unit *unit, int key, unsigned short steps)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (!state->input_on) {
        return 0;
    }
    // @hack link: pad is unsigned. the redundant lower bound keeps pad_key_held
    // out of line here and preserves unit_state_meets
    if (state->pad >= 0 && state->pad < PAD_PORTS) {
        return pad_key_held(state->pad, key, steps);
    }
    // @hack redundant: the count tested before the loop that tests it
    if (state->stand_in.hold_count) {
        for (int i = 0; i < state->stand_in.hold_count; i++) {
            if (key == state->stand_in.holds[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int unit_slot_held(Unit *unit, int slot, unsigned short steps)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (!state->input_on) {
        return 0;
    }
    // @hack link: same redundant lower bound as in unit_held
    if (state->pad >= 0 && state->pad < PAD_PORTS) {
        result = pad_key_held(
            state->pad, PAD_KEYS_LOW + pad_actions[state->pad].slots[slot],
            steps);
    }
    // @hack redundant: the count tested before the loop that tests it
    else if (state->stand_in.slot_hold_count) {
        int item = unit_slot_item(unit, 0, slot);
        for (int i = 0; i < state->stand_in.slot_hold_count; i++) {
            if (item == state->stand_in.slot_holds[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}
