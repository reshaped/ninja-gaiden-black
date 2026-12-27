// the end-of-play freeze tints and enlarges the captured frame. the fade to
// black starts after 60 steps
#ifndef SCREEN_FREEZE_H
#define SCREEN_FREEZE_H

#define SCREEN_FREEZE_STEPS 180 // the freeze's length

extern int screen_freeze_steps; // the steps run, or SCREEN_CLOCK_STOPPED
extern int screen_freeze_steps_unqueued; // counted for the next tick to add
// advance the clock without capturing a frame
extern int screen_freeze_capture_off;
extern float screen_freeze_time; // the steps the held frame has shown
extern unsigned int screen_freeze_tint; // a D3DCOLOR
#define SCREEN_FREEZE_TINT_RGB 0xffffff // a start clears the tint's alpha
// crop this many texels per edge on each capture to zoom in
extern float screen_freeze_inset_u;
extern float screen_freeze_inset_v;
// initial vertical inset. the horizontal inset scales with the aspect ratio
#define SCREEN_FREEZE_START_INSET 5.0F

// reset the clock and disable capture
void screen_freeze_start(void);
// the last step of each frame queues one tick for the whole frame. the final
// tick stops the clock and fades in the next music track
//
// landing exactly on step 60 stops sound effects and sets
// sounds_and_effects_off on every unit. a frame that skips step 60 misses both
void screen_freeze_queue(void);
// draw the previous capture, if any, before taking the next one. advance by
// steps_unqueued + 1, set SCREEN_CAPTURED and wait two vertical blanks. past
// SCREEN_FREEZE_STEPS the black overlay wraps to nearly transparent
void screen_freeze_advance(int capture, int steps_unqueued);

#endif
