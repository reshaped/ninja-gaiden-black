// the dock draws the captured frame on a moving grid when the camera goes
// underwater
#ifndef SCREEN_GRID_H
#define SCREEN_GRID_H

struct D3DTexture;

extern int screen_grid_ticks; // the frames run, or SCREEN_CLOCK_STOPPED
// the next tick includes steps accumulated while stopped. starting the clock
// keeps that count
extern int screen_grid_steps_unqueued;
extern D3DTexture *screen_grid_capture_texture; // screen buffer 0's
extern D3DTexture *screen_grid_feedback_texture; // screen buffer 1's
extern float screen_grid_time; // the steps ticks have added since a start
// set before starting and keep set until the clock stops for underwater waves.
// the unused zero mode sways, sets SCREEN_CAPTURED and dims into a trail
extern int screen_grid_underwater;

void screen_grid_start(void);
void screen_grid_stop(void);
// call it each step. while the clock runs, a frame's last call queues a tick
// for all of the frame's steps
void screen_grid_queue(void);

// put the corners back at rest
void screen_grid_reset(void);

// each tick calls these in order. SCREEN_DISSOLVING and SCREEN_FILLED suppress
// drawing

// copy the frame into screen_grid_capture_texture, which must not be null
void screen_grid_capture(void);
// wave the corners by the time, and draw the copy through them
void screen_grid_draw(void);

#endif
