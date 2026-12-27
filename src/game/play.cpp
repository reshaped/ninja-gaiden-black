#include <string.h>
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "ai/decision.h"
#include "ai/group.h"
#include "character/current.h"
#include "character/facing.h"
#include "character/heading.h"
#include "character/input.h"
#include "character/move.h"
#include "character/passes.h"
#include "character/reset.h"
#include "character/state.h"
#include "character/transition.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/play.h"
#include "input/rumble.h"
#include "math/vector.h"
#include "system/task.h"
#include "unit/unit.h"

unsigned char player_stage_index;

int sequence_started;

unsigned short countdowns[COUNTDOWNS];

unsigned char unread_dba5e8[8];

int countdowns_all_running(void)
{
    int result = 1;
    for (int i = 0; i < COUNTDOWNS; i++) {
        if (!countdowns[i]) {
            result = 0;
            break;
        }
    }
    return result;
}

#define COUNTDOWN_RESTART_STEPS 900

void countdown_restart_least(void)
{
    int found = 0;
    int least = 0;
    int at = 0;
    for (int i = 0; i < COUNTDOWNS; i++) {
        if (!found || least > countdowns[i]) {
            least = countdowns[i];
            at = i;
            found = 1;
            if (least == 0) {
                break;
            }
        }
    }
    // @hack redundant: the first iteration always sets found
    if (found) {
        countdowns[at] = COUNTDOWN_RESTART_STEPS;
    }
}

int current_stand_in_has_gesture(int gesture)
{
    int result = 0;
    if (!current_state->input_on) {
        return 0;
    }
    // @hack redundant: the loop already handles a zero gesture count
    if (current_state->stand_in.gesture_count) {
        for (int i = 0; i < current_state->stand_in.gesture_count; i++) {
            if (gesture == current_state->stand_in.gestures[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

void play_task(void)
{
    play_systems_reset();
    for (;;) {
        task_leave(1);
        play_pads_read();
        play_pads_keep_history();
        play_pads_queue_keys();
        pad_control_step();
#ifdef NGB_ARM64
        // the port's flash step
        if (ngb::flash_step) {
            ngb::flash_step->turn();
        }
#endif
        for (int i = 0; i < UNITS; i++) {
            unit_sense(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_item_clash_settle(i);
        }
        groups_update();
        for (int i = 0; i < UNITS; i++) {
            unit_act(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_released_rule_apply(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_fresh_hold_mirror(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_hung_rule_apply(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_counts_step(i);
        }
        for (int i = 0; i < UNITS; i++) {
            unit_look_target_choose(i);
        }
        player_pad_control_drop();
        play_pads_queue_requests();
    }
}

void play_systems_reset(void)
{
    play_pads_init();
    memset(unread_dba5e8, 16, sizeof(unread_dba5e8));
    pad_control_reset();
    memset(countdowns, 0, sizeof(countdowns));
    sequence_started = 0;
    move_event_pending = MOVE_EVENT_NONE;
    move_event_pending_unit = UNITS;
    move_event_pending_part = 0;
    reaction_rumble = RUMBLE_NONE;
    move_event_rumble = RUMBLE_NONE;
    vector_set(&world_up, 0.0F, 1.0F, 0.0F, 0.0F);
    for (int i = 0; i < CHARACTERS; i++) {
        character_state_reset(i);
    }
    transition_state_reset();
    decision_reset();
    for (int i = 0; i < GROUPS; i++) {
        group_reset(&groups[i]);
    }
    group_setup_missed = 0;
    members_unread_clear();
    held_point.on = 0;
    held_point.left = 0;
    vector_set(&held_point.point, 0.0F, 0.0F, 0.0F, 0.0F);
}
