// blend the last displayed frame over the live frame until alpha reaches its
// target
#ifndef SCREEN_DISSOLVE_H
#define SCREEN_DISSOLVE_H

struct ScreenDissolve {
    int steps_left; // it counts down after the frame is captured
    int steps;
    int unk_8; // set to 0. nothing reads it
    float from;
    float target;
    float alpha; // from 0 to 1
    // set to have screen buffer 0's next capture take the last frame shown.
    // that capture clears it. the fill sets it too
    unsigned short capture;
    unsigned short counted; // 1 once steps_left has moved. nothing reads it
    unsigned char held; // set to stay at the target once the steps run out
    int order; // the order of its draw in DRAW_LAST
};
extern ScreenDissolve screen_dissolve;

#define SCREEN_DISSOLVE_ORDER 500 // the order a start gives it

// fade the previous frame over the live image from alpha 1 to target.
// nonpositive durations default to 30 steps. ignore starts while
// SCREEN_CAPTURED is set
//
// starting ends the overlay and fill and resets held and order. set both after
// starting
void screen_dissolve_start(int time, float target);
// queue the dissolve. it blends only if the draw before it left blending on
void screen_dissolve_queue(void);
// fade a held dissolve from its target to zero, then release it
inline void screen_dissolve_return(int steps)
{
    screen_dissolve.from = screen_dissolve.target;
    screen_dissolve.steps = steps;
    screen_dissolve.steps_left = steps;
    screen_dissolve.held = 0;
    screen_dissolve.target = 0.0F;
}

#endif
