// up to three full-screen colors, each with its own duration and alpha fade
#ifndef SCREEN_TINT_H
#define SCREEN_TINT_H
#include "render/vertex.h"

#define SCREEN_TINTS 3

// a tint's colour
enum ScreenTintMode {
    SCREEN_TINT_BLACK,
    SCREEN_TINT_WHITE,
    SCREEN_TINT_RED,
    SCREEN_TINT_GREY, // always blended as BLEND_MODE_INVERT blends
    SCREEN_TINT_KEPT // the colour the tint had before
};

#define SCREEN_TINT_HELD (-1) // a time that lasts until screen_tint_stop

struct ScreenTint {
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char alpha;
    unsigned int from_color; // a crossfade's colours. nothing starts one
    unsigned int to_color;
    int mode; // a ScreenTintMode
    char crossfade_next; // nothing sets it
    char crossfading;
    char unk_12; // 4 until a grey tint starts, then 0. nothing reads it
    char eased; // set to fade slowly at first, by the cube of the time
    unsigned char unk_14; // from screen_tint_start. nothing reads it
    int fade_from; // the alphas a fade runs between
    int fade_to;
    int steps_left; // 0 while it is off, and below 0 while it is held
    int fade_step;
    int fade_steps; // 0 while it doesn't fade
    // steps to wait before the fade and timer advance. set this after
    // screen_tint_start, which clears the delay
    int delay;
    int skip_next; // set to have the next screen_tint_start do nothing
};
extern ScreenTint screen_tints[SCREEN_TINTS];
// the BlendModeIndex of every tint but a grey one. each screen_tint_stop sets
// it to BLEND_MODE_ALPHA. so does the end of a fade, unless its tint is held
extern int screen_tints_blend_mode;
extern ScreenColorVertex screen_tint_quad[4]; // over the whole screen

// turn the tints off
void screen_tints_reset(void);
// advance durations and fades. a completed fade disables an unheld tint. if no
// tint is fading or held, the remaining timed tints disappear until another
// starts
void screen_tints_step(void);
// queue the tints' draw
void screen_tints_queue(void);
// tint with mode's colour and alpha from 0 to 255. time counts steps. zero
// means 240 and SCREEN_TINT_HELD holds indefinitely. eased controls the next
// fade. unk_14 is unused.
//
// ignore calls during SCREEN_CAPTURED. if skip_next is set, clear it and skip
// this tint
void __stdcall screen_tint_start(int index, int mode, int time, int alpha,
                                 int unk_14, int eased);
// return 1 for a previously active tint. its fade continues invisibly and
// selects BLEND_MODE_ALPHA when done. if no tint was held or fading at the
// call, this one included, the other timed tints are hidden too
int screen_tint_stop(int index);
// fade an active tint toward target. zero duration defaults to 240 steps
void __stdcall screen_tint_fade_to(int index, int time, int target);

#endif
