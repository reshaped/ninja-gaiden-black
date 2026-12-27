// the loading mark: four images, one turning and one pulsing, and
// LOADING_TEXT_ID beside them. the HUD's mark slides in and out while play
// loads. the chapter screen and the install screen draw one with
// loading_mark_draw_at
#ifndef UI_LOADING_MARK_H
#define UI_LOADING_MARK_H

#include "math/angle.h"

enum LoadingMarkState {
    LOADING_MARK_OFF,
    LOADING_MARK_SLIDING_IN, // it comes from the upper right
    LOADING_MARK_SHOWN,
    LOADING_MARK_SLIDING_OUT // it goes to the lower left
};
#define LOADING_MARK_SLIDE_STEPS 10
// how far a slide goes across, and down, in pixels. the text stays in place
#define LOADING_MARK_SLIDE_DISTANCE 304

#define LOADING_MARK_X 631 // where the first two images stand, in pixels
#define LOADING_MARK_Y 352
#define LOADING_MARK_SCALE 0.65F
// offsets left and down from the first two images, in pixels before
// LOADING_MARK_SCALE
#define LOADING_MARK_THIRD_LEFT 45.0F
#define LOADING_MARK_THIRD_DOWN 43.0F
#define LOADING_MARK_FOURTH_LEFT 32.0F
#define LOADING_MARK_FOURTH_DOWN 31.0F
#define LOADING_MARK_TEXT_LEFT 80.0F
#define LOADING_MARK_TEXT_DOWN 105.0F
// how far the second image turns a step, in radians
#define LOADING_MARK_TURN (TURN_RADIANS / 240)
// the fourth image and text pulse between zero and LOADING_MARK_PULSE_LEVEL on
// a 0 to 255 alpha scale. each direction takes LOADING_MARK_PULSE_STEPS. the
// HUD starts at zero. loading_mark_draw_at starts at peak alpha
#define LOADING_MARK_PULSE_STEPS 60
#define LOADING_MARK_PULSE_LEVEL 128
#define LOADING_TEXT_ID 0x61

// the HUD's mark. to start a slide, clear loading_mark_slide and set the state
// to LOADING_MARK_SLIDING_IN or LOADING_MARK_SLIDING_OUT
extern unsigned short loading_mark_state; // a LoadingMarkState
extern int loading_mark_slide; // the steps that the slide has run
extern int loading_mark_steps; // the steps that the mark has shown

// draw the chapter screen mark at alpha. x and y offset its images from the HUD
// positions in pixels, but not its text. steps controls rotation and pulsing.
// first load CHAPTER_SCREEN_BANK (ui/chapter_screen.h) or
// CHAPTER_SCREEN_BANK_MISSION in MODE_MISSION_PLAY
void loading_mark_draw_at(float alpha, int x, int y, unsigned int steps);
// draw the HUD's mark, and take it a step on. it always returns 0
int loading_mark_draw(void);

#endif
