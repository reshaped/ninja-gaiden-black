// the step of the map's events

#include "event/actions.h"
#include "event/conditions.h"
#include "event/event.h"
#include "game/play.h"
#include "input/pad.h"
#include "map/link.h"
#include "map/map.h"
#include "save/saved_game.h"
#include "unit/unit.h"

// the answer so far before any group's. it is nonzero, so the first group of
// conditions takes the ones before it as held
#define ANSWER_NONE 0xff
// how the next group of conditions' answer joins the answer so far
#define JOIN_NONE 0xff
#define JOIN_AND 0
#define JOIN_OR 1

unsigned char play_hold;

FollowedLink followed_link;

unsigned char map_updating;

void events_run(void)
{
    if (play_hold == PLAY_TASKS_HELD || play_hold == PLAY_TASKS_3 ||
        play_menu_out == 1) {
        return;
    }
    map_updating = 1;
    for (int i = 0; i < EVENTS; i++) {
        Event *event = &events[i];
        if (!event->offset) {
            continue;
        }
        bool every_stage = true;
        bool on_stage = false;
        unsigned short stage = units[0].stage;
        for (int j = 0; j < EVENT_STAGES; j++) {
            if (event->stages[j] != EVENT_STAGE_NONE) {
                every_stage = false;
            }
            if (stage == event->stages[j]) {
                on_stage = true;
            }
        }
        if (!on_stage && !every_stage) {
            continue;
        }
        if (event->spent_steps != EVENT_STEPS_NONE && world_paused != 1) {
            event->spent_steps++;
            if (event->state != EVENT_SPENT) {
                event->spent_steps = EVENT_STEPS_NONE;
            }
        }
        if (event->state == EVENT_IDLE) {
            event->runs_done = 0;
        }
        unsigned int *words;
        if (event->state == EVENT_TESTING) {
            words = event->conditions;
            unsigned char held = ANSWER_NONE;
            unsigned char join = JOIN_NONE;
            event_pad_pressed = 0;
            for (;;) {
                bool passed = event_conditions_run(held, event, words, &words);
                if (join == JOIN_NONE) {
                    held = passed;
                } else if (join == JOIN_AND) {
                    held &= passed;
                } else if (join == JOIN_OR) {
                    held |= passed;
                }
                if (*words == EVENT_AND) {
                    join = JOIN_AND;
                    words++;
                } else if (*words == EVENT_OR) {
                    join = JOIN_OR;
                    words++;
                } else if (*words == EVENT_ACTIONS) {
                    break;
                }
            }
            if (held) {
                // @hack redundant: conditions leave event->state at
                // EVENT_TESTING
                if (event->state == EVENT_TESTING) {
                    event_actions_reset(event);
                }
                event->state = EVENT_RUNNING;
                event->action_steps = 0;
                if (event_pad_pressed) {
                    pads[player_pads[0]].press.clear = 1;
                }
            }
        }
        if (event->state == EVENT_RUNNING) {
            words = event->actions;
            unsigned char done = ANSWER_NONE;
            for (;;) {
                bool finished = event_actions_run(event, i, words, &words);
                if (done == ANSWER_NONE) {
                    done = finished;
                }
                if (*words == EVENT_ACTIONS) {
                    done &= finished;
                    words++;
                } else if (*words == EVENT_END) {
                    done &= finished;
                    break;
                }
            }
            // @hack redundant: the first group already replaced ANSWER_NONE
            if (done && done != ANSWER_NONE) {
                bool again = true;
                if (event->runs == EVENT_RUNS_ENDLESS) {
                    // @bug arithmetic: runs_done wraps from 127 to -128. a
                    // scaled deadline can then go negative. action_mode_set
                    // compares it as unsigned, delaying the next action by
                    // billions of steps
                    event->runs_done++;
                } else if (++event->runs_done >= event->runs) {
                    event->runs_done = 0;
                    event->state = EVENT_SPENT;
                    event->spent_steps = 0;
                    event->held_steps = 0;
                    again = false;
                }
                if (again) {
                    event->state = EVENT_TESTING;
                    event_actions_reset(event);
                }
            }
            if (event->action_steps != EVENT_STEPS_NONE && world_paused != 1) {
                event->action_steps++;
                if (event->state != EVENT_RUNNING) {
                    event->action_steps = EVENT_STEPS_NONE;
                }
            }
        }
        if (followed_link.active) {
            break;
        }
    }
    if (saved_game.shop_changed == 1) {
        saved_game.shop_changed = 0;
    }
    map_updating = 0;
}
