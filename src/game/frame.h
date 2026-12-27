#ifndef GAME_FRAME_H
#define GAME_FRAME_H

// outside movies, DISPLAY_MODE_60_OR_IMMEDIATE or DISPLAY_MODE_30_OR_IMMEDIATE
extern int display_mode;
// simulation steps per frame, 1 at 60 fps and 2 at 30 fps
extern int frame_steps;
extern unsigned char steps_per_second; // 60 after world_reset
// convert sixtieths of a second to the nearest whole step
#define SIXTIETHS_IN_STEPS(n) ((steps_per_second * (n) + 30) / 60)
// time increment in steps. fixed at 1 after world_reset
extern float frame_step;

// frame_steps changes at once. the display mode changes at frame end
void frame_rate_request_30(void);
void frame_rate_request_60(void);

#endif
