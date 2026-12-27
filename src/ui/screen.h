// the results, chapter and startup screens share these variables with the menu
// fades. only one runs at a time and each initializes them on entry
#ifndef UI_SCREEN_H
#define UI_SCREEN_H

extern float screen_level; // how far the screen has come in, 0 to 1
// a count of steps, by which the screen's pulses and scrolls run
extern unsigned int screen_steps;
extern unsigned int screen_steps_left; // of the screen's present state
// FONT_FULL_WIDTH in Japanese, else FONT_OTHER (text/font.h). the startup
// screen chooses it by the console's region instead
extern int screen_font;

#endif
