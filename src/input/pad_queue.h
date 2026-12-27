// each port has a queue of presses from play_pads_queue_keys. searches
// on invalid ports return zero and leave *out unchanged
#ifndef INPUT_PAD_QUEUE_H
#define INPUT_PAD_QUEUE_H

// stick position at the instant of a key press
struct PadEvent {
    unsigned short key; // PAD_KEY_ or 0 at the tail
    // steps since the previous press, or since reset for the first press. the
    // open event keeps counting until 0xffff
    unsigned short steps;
    unsigned short stick_length;
    char pad_6[2];
    int stick_angle;
};

#define PAD_QUEUE_EVENTS 16

// head points to the oldest press. tail reserves a slot for the next one,
// leaving room for 15 presses. a full queue drops the oldest press. head ==
// tail means empty
struct PadQueue {
    unsigned short head;
    unsigned short tail;
    struct PadEvent events[PAD_QUEUE_EVENTS];
};

// searches copy the matching event to *out unless out is null. both find
// functions return 1 on success and 0 on failure. age counts steps since the
// press, starting at zero

// search the newest press and any within one step of it, newest first. limit
// applies only to the newest press
int pad_queue_find_newest(PadEvent *out, int pad, int key, int limit);

// forward searches and pad_queue_steps_to check priority for Ryu unless
// he's in MOVE_CLASS_HOLD_TARGET. Ninpo wins if pad_queue_find_newest
// finds it with limit INPUT_RECENT_STEPS. otherwise guard wins if
// pad_queue_steps_to returns a positive count for it. either check can
// overwrite *out even when the original search succeeds

// with forward set, search the oldest press and any within one step of it,
// oldest first. ignore limit and skip.
//
// otherwise a zero skip selects pad_queue_find_newest. a nonzero skip searches
// ages from skip through limit inclusive, newest first
int pad_queue_find(PadEvent *out, int limit, int pad, int key, int skip,
                   int forward);
// sum PadEvent.steps from the head through the first press of key. if older is
// nonzero, every preceding press must match older. zero can mean either failure
// or a genuine sum of zero
int pad_queue_steps_to(PadEvent *out, int pad, int older, int key);

// drop the oldest press and all others within limit steps of it
void pad_queue_drop(int pad, int limit);
// pad_queue_drop with limit 1
void pad_queue_drop_step(int pad);

// true once key has been held for steps. play_pads_read sets pair bits
// only in pressed, so two-button presses never add to the hold count
int pad_key_held(int pad, int key, unsigned short steps);

#endif
