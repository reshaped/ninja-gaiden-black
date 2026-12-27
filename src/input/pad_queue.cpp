#include "character/current.h"
#include "character/input.h"
#include "character/move.h"
#include "game/pads.h"
#include "input/pad.h"
#include "input/pad_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

int pad_queue_find_newest_between(PadEvent *out, int limit, int pad, int key,
                                  int skip);
int pad_queue_find_oldest(PadEvent *out, int pad, int key);
int pad_queue_preempted(PadEvent *out, int pad, int key);

#define PAD_QUEUE_AFTER(at) ((at) < PAD_QUEUE_EVENTS - 1 ? (at) + 1 : 0)
#define PAD_QUEUE_BEFORE(at) ((at) > 0 ? (at) - 1 : PAD_QUEUE_EVENTS - 1)

int pad_queue_find(PadEvent *out, int limit, int pad, int key, int skip,
                   int forward)
{
    if (forward) {
        return pad_queue_find_oldest(out, pad, key);
    }
    if (skip) {
        return pad_queue_find_newest_between(out, limit, pad, key, skip);
    }
    return pad_queue_find_newest(out, pad, key, limit);
}

int pad_queue_find_newest(PadEvent *out, int pad, int key, int limit)
{
    int found = 0;
    // steps before the newest press
    int gap = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return 0;
    }
    PadQueue *queue = &play_pads[pad].queue;
    int at = queue->tail;
    // the open event starts at one on the step of the newest press
    if (limit >= queue->events[at].steps - 1) {
        while (gap <= 1 && queue->head != at) {
            at = PAD_QUEUE_BEFORE(at);
            if (queue->events[at].key == key) {
                if (out) {
                    *out = queue->events[at];
                }
                found = 1;
                break;
            }
            gap += queue->events[at].steps;
        }
    }
    return found;
}

int pad_queue_find_newest_between(PadEvent *out, int limit, int pad, int key,
                                  int skip)
{
    int found = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return 0;
    }
    PadQueue *queue = &play_pads[pad].queue;
    int at = queue->tail;
    // age of the next press plus one
    int total = queue->events[at].steps;
    while (limit >= total - 1 && queue->head != at) {
        at = PAD_QUEUE_BEFORE(at);
        if (skip <= total - 1 && queue->events[at].key == key) {
            if (out) {
                *out = queue->events[at];
            }
            found = 1;
            break;
        }
        total += queue->events[at].steps;
    }
    return found;
}

int pad_queue_find_oldest(PadEvent *out, int pad, int key)
{
    int found = 0;
    // steps since the oldest press
    int gap = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return 0;
    }
    PadQueue *queue = &play_pads[pad].queue;
    int at = queue->head;
    while (gap <= 1 && queue->tail != at) {
        if (queue->events[at].key == key) {
            if (out) {
                *out = queue->events[at];
            }
            // @hack spelling: set found before checking priority instead of
            // assigning !pad_queue_preempted(out, pad, key)
            found = 1;
            if (pad_queue_preempted(out, pad, key)) {
                found = 0;
            }
            break;
        }
        at = PAD_QUEUE_AFTER(at);
        gap += queue->events[at].steps;
    }
    return found;
}

int pad_queue_steps_to(PadEvent *out, int pad, int older, int key)
{
    int steps = 0;
    int found = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return 0;
    }
    PadQueue *queue = &play_pads[pad].queue;
    int at = queue->head;
    while (queue->tail != at) {
        steps += queue->events[at].steps;
        if (queue->events[at].key == key) {
            if (out) {
                *out = queue->events[at];
            }
            found = 1;
            break;
        }
        if (older && queue->events[at].key != older) {
            break;
        }
        at = PAD_QUEUE_AFTER(at);
    }
    if (!found || pad_queue_preempted(out, pad, key)) {
        steps = 0;
    }
    return steps;
}

int pad_queue_preempted(PadEvent *out, int pad, int key)
{
    int preempted = 0;
    if (current_unit->kind == CHAR_RYU &&
        current_unit->move_class != MOVE_CLASS_HOLD_TARGET) {
        // @bug logic: both priority checks reuse out. even a successful search
        // can report the stick position of guard or a newer Ninpo press
        // @bug logic: the first presses after play_pad_reset can all have zero
        // steps. a zero sum makes a queued guard lose priority
        if (key != PAD_KEY_GUARD &&
            pad_queue_steps_to(out, pad, 0, PAD_KEY_GUARD)) {
            preempted = 1;
        }
        if (key != PAD_KEY_NINPO &&
            pad_queue_find_newest(out, pad, PAD_KEY_NINPO,
                                  INPUT_RECENT_STEPS)) {
            preempted = 1;
        }
    }
    return preempted;
}

void pad_queue_drop(int pad, int limit)
{
    // steps since the oldest press
    int gap = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    PadQueue *queue = &play_pads[pad].queue;
    int at = queue->head;
    while (limit >= gap && queue->tail != at) {
        at = PAD_QUEUE_AFTER(at);
        gap += queue->events[at].steps;
    }
    queue->head = at;
}

void pad_queue_drop_step(int pad)
{
    pad_queue_drop(pad, 1);
}

int pad_key_held(int pad, int key, unsigned short steps)
{
    // @hack spelling: set held conditionally instead of returning the
    // comparison
    int held = 0;
    if (pad < 0 || pad >= PAD_PORTS) {
        return 0;
    }
    if (steps <= play_pads[pad].key_held_steps[key]) {
        held = 1;
    }
    return held;
}
