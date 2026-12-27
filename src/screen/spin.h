// rotate and enlarge a captured frame. screen buffer 1 feeds the trail back
// into the next frame. the spin pauses halfway until both
// screen_spin_ticks_released and screen_spin_time_released are set
#ifndef SCREEN_SPIN_H
#define SCREEN_SPIN_H

struct D3DTexture;

// screen_spin_ticks counts a tick a frame. it holds at SCREEN_SPIN_HOLD_TICKS
// until screen_spin_ticks_released is set. the spin ends at
// SCREEN_SPIN_END_TICKS
#define SCREEN_SPIN_HOLD_TICKS 90
#define SCREEN_SPIN_END_TICKS 180
// screen_spin_time holds once it reaches this, until screen_spin_time_released
// is set. from here on the captured frame isn't drawn, and the trail fades
#define SCREEN_SPIN_HOLD_TIME 90

extern int screen_spin_ticks; // or SCREEN_CLOCK_STOPPED
extern int screen_spin_steps_unqueued; // counted for the next tick to add
extern D3DTexture *screen_spin_capture_texture; // screen buffer 0's
extern D3DTexture *screen_spin_feedback_texture; // screen buffer 1's
extern int screen_spin_angle; // the turn, below ANGLE_TURN
extern float screen_spin_time; // the steps drawn since a start

// start the spin, and set SCREEN_CAPTURED until it ends. this clears both
// releases, so set them after it
void screen_spin_start(void);
// call it each step. while the clock runs, a frame's last call queues a tick
// for all of the frame's steps
void screen_spin_queue(void);

// the first tick calls screen_spin_capture. each later one but the last calls
// screen_spin_alias_set and then screen_spin_draw

// copy the frame into screen_spin_capture_texture, which must not be null
void screen_spin_capture(void);
// set up the texture that screen_spin_draw copies the screen from
void screen_spin_alias_set(void);
// draw the captured frame and the trail, then copy the screen into
// screen_spin_feedback_texture. neither texture may be null
void screen_spin_draw(void);

#endif
