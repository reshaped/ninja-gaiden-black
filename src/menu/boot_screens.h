// the screens the game draws as it boots: the startup screen, an image over
// a text, and then on a Japanese console a notice.
//
// the two share screen_level, screen_steps and screen_steps_left
// (ui/screen.h). to start one, set its fade state below to BOOT_FADE_IN and
// screen_steps_left to the steps of its fade in. the startup screen draws its
// text in screen_font, so set that too
#ifndef MENU_BOOT_SCREENS_H
#define MENU_BOOT_SCREENS_H

// take a step of the screen and draw it. it returns 0, with nothing drawn,
// once the screen has faded out. the notice returns 0 at once on a console
// that isn't Japanese
int startup_screen_step_draw(void);
int region_notice_step_draw(void);

#define BOOT_FADE_REST 0 // out of sight
#define BOOT_FADE_IN 1
#define BOOT_FADE_SHOWN 2
#define BOOT_FADE_LEAVING 3
// on a Japanese console, take OPTIONS_KEY (ui/bank_slots.h) as the startup
// screen starts. its BOOT_FADE_IN waits until the key's bank has loaded
extern int startup_fade_state;
extern int region_notice_fade_state;

#define STARTUP_FADE_IN_STEPS 30
#define STARTUP_FADE_OUT_STEPS 20
#define REGION_NOTICE_FADE_STEPS 40 // of its fade in, and of its fade out

extern int startup_screen_steps; // the steps the startup screen has shown
// how far the startup screen's text has moved, in pixels, less than 0 for up.
// it stays at 0 on a Japanese console
extern short startup_text_scroll;

#endif
