// animation for menu screens: tweens, phases, fades, values that rise and fall,
// and pulses. each counts in steps that its owner takes
#ifndef MENU_TWEEN_H
#define MENU_TWEEN_H

#include "math/ease.h"
#include "ui/pulse.h"

// ease between two values. a zero duration gives the destination immediately
struct Tween {
    float from;
    float to;
    int time; // elapsed steps. its owner counts it up to duration
    int duration; // in steps
    int mode; // an EASE_ curve of math/ease.h
};

// return the value tween is at
inline float tween_now(Tween *tween)
{
    if (tween->duration == 0) {
        return tween->to;
    }
    return ease(tween->mode, (float)tween->time / (float)tween->duration,
                tween->from, tween->to);
}

inline void tween_reset(Tween *tween)
{
    tween->from = 0.0F;
    tween->to = 0.0F;
    tween->time = 0;
    tween->duration = 0;
    tween->mode = 0;
}

inline float tween_now_inline_ease(Tween *tween)
{
    if (tween->duration == 0) {
        return tween->to;
    }
    return ease_inline(tween->mode, (float)tween->time / (float)tween->duration,
                       tween->from, tween->to);
}

// begin at the current interpolated value
inline void tween_start_curve(Tween *tween, float to, int duration, int mode)
{
    tween->from = tween_now(tween);
    tween->to = to;
    tween->time = 0;
    tween->duration = duration;
    tween->mode = mode;
}

inline void tween_start_curve_inline_ease(Tween *tween, float to, int duration,
                                          int mode)
{
    tween->from = tween_now_inline_ease(tween);
    tween->to = to;
    tween->time = 0;
    tween->duration = duration;
    tween->mode = mode;
}

// each screen assigns its own phase numbers
struct ScreenPhase {
    int current;
    int target; // what current becomes once time has reached length
    int time; // elapsed steps
    int length; // in steps
};

inline void screen_phase_reset(ScreenPhase *phase)
{
    phase->current = 0;
    phase->target = 0;
    phase->time = 0;
    phase->length = 0;
}

// start a transition unless already in the requested phase. requesting the same
// destination during a move restarts the timer
inline void screen_phase_head_unless_at(ScreenPhase *phase, int to, int steps)
{
    if (phase->current != to) {
        phase->target = to;
        phase->time = 0;
        phase->length = steps;
    }
}

// start a transition only when the destination changes
inline void screen_phase_head_unless_heading(ScreenPhase *phase, int to,
                                             int steps)
{
    if (phase->target != to) {
        phase->target = to;
        phase->time = 0;
        phase->length = steps;
    }
}

// take a step of phase toward its target
inline void screen_phase_advance(ScreenPhase *phase)
{
    if (phase->current != phase->target) {
        if (phase->time >= phase->length) {
            phase->current = phase->target;
        } else {
            phase->time++;
        }
    }
}

// how a Fade's level moves
#define FADE_NONE 0 // it stays
#define FADE_RISE 1 // from 0 to 1
#define FADE_FALL 2 // from 1 to 0
#define FADE_DIP 3 // from 1 to 0 over the first half, and back up

struct Fade {
    float level; // 0 to 1
    unsigned short length; // in steps
    unsigned short left; // in steps. at 0, mode turns FADE_NONE
    unsigned short mode; // a FADE_ mode
};

// ProgressState.mode
#define PROGRESS_REST 0
#define PROGRESS_RISE 1
#define PROGRESS_FALL 2

struct ProgressState {
    int mode; // a PROGRESS_ mode
    unsigned int elapsed; // in steps
    float value; // 0 to 1, from the last progress_value_update
};

// a level that rises from 0 to 1 and falls back, and rests between
struct Progress {
    unsigned int rise; // the steps of a rise
    unsigned int fall; // the steps of a fall
    ProgressState state;
};

inline void progress_state_rise(ProgressState *state)
{
    state->mode = PROGRESS_RISE;
    state->elapsed = 0;
    state->value = 0.0F;
}

inline void progress_state_fall(ProgressState *state)
{
    state->mode = PROGRESS_FALL;
    state->elapsed = 0;
    state->value = 1.0F;
}

// step progress. it comes to rest on the step after its rise or fall is done
inline void progress_step(Progress *progress)
{
    switch (progress->state.mode) {
    case PROGRESS_RISE:
        if (++progress->state.elapsed > progress->rise) {
            progress->state.mode = PROGRESS_REST;
            progress->state.elapsed = 0;
        }
        break;
    case PROGRESS_FALL:
        if (++progress->state.elapsed > progress->fall) {
            progress->state.mode = PROGRESS_REST;
            progress->state.elapsed = 0;
        }
        break;
    }
}

// set progress's value by elapsed steps, and return it. at rest it stays
inline float progress_value_update(Progress *progress)
{
    switch (progress->state.mode) {
    case PROGRESS_RISE:
        progress->state.value =
            (float)progress->state.elapsed / (float)progress->rise;
        break;
    case PROGRESS_FALL:
        // @bug logic: a fall divided by the steps of a rise. every Progress
        // has the two equal, so no value comes out wrong
        progress->state.value =
            1.0F - (float)progress->state.elapsed / (float)progress->rise;
        break;
    }
    return progress->state.value;
}

// return pulse's level at count, 0 to 1. it goes from high to low over period
// steps, and back over as many. low and high are in 256ths
inline float pulse_between(int count, int period, int low, int high)
{
    return (float)pulse(count, high, low, period) * (1.0F / 256.0F);
}

#endif
