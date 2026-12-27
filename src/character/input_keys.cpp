#include "character/current.h"
#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"

int current_has_gesture(int gesture)
{
    int result = 0;
    if (!current_state->input_on) {
        return 0;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        switch (gesture) {
        case GESTURE_SWING:
            if (play_pads[current_pad].swing) {
                result = 1;
            }
            break;
        case GESTURE_PUSH:
            if (play_pads[current_pad].push) {
                result = 1;
            }
            break;
        }
    }
    // @hack redundant: the count tested before the loop that tests it
    else if (current_state->stand_in.gesture_count) {
        for (int i = 0; i < current_state->stand_in.gesture_count; i++) {
            if (gesture == current_state->stand_in.gestures[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int current_has_gesture_within(int gesture, unsigned short steps)
{
    int result = 0;
    if (!current_has_gesture(gesture)) {
        return 0;
    }
    if (current_pad >= 0 && current_pad < PAD_PORTS) {
        switch (gesture) {
        case GESTURE_SWING:
            if (steps >= play_pads[current_pad].swing_at) {
                result = 1;
            }
            break;
        case GESTURE_PUSH:
            if (steps >= play_pads[current_pad].push_at) {
                result = 1;
            }
            break;
        }
    } else {
        result = 1;
    }
    return result;
}

int current_pressed(int key)
{
    InputQuery query;
    query.stick_test = 0;
    query.bands = 0;
    query.sectors = 0;
    query.limit = INPUT_RECENT_STEPS;
    query.skip = 0;
    query.key = key;
    return current_query_pressed(&query);
}

int current_pressed_in(int key, int limit, int skip)
{
    InputQuery query;
    query.stick_test = 0;
    query.bands = 0;
    query.sectors = 0;
    query.key = key;
    query.limit = limit;
    query.skip = skip;
    return current_query_pressed(&query);
}
