// the screen shown while the game installs to the utility drive. once
// install_waiting (map/map.h) clears, it asks for a press and closes on it.
//
// to run it, set INSTALL_SCREEN_LOADING and wait for INSTALL_SCREEN_OFF. it
// draws with the chapter screen's images (ui/chapter_screen.h)
#ifndef MENU_INSTALL_SCREEN_H
#define MENU_INSTALL_SCREEN_H

#define INSTALL_SCREEN_OFF 0
#define INSTALL_SCREEN_LOADING 1 // loads its images and draws nothing
#define INSTALL_SCREEN_OPENING 2
#define INSTALL_SCREEN_PROMPT 3 // waits for the install, then for a press
#define INSTALL_SCREEN_CLOSING 4
#define INSTALL_SCREEN_DONE 5 // waits until nothing loads
#define INSTALL_SCREEN_STATES 6
extern unsigned int install_screen_state;

// set the screen's state and start it. a state past the last does nothing.
//
// INSTALL_SCREEN_LOADING hides the hud, closes the text boxes and releases the
// play's images. for LANGUAGE_JAPANESE it also frees every key slot but the
// map's, and takes two keys of its own. INSTALL_SCREEN_OPENING stops screen
// tint 0. INSTALL_SCREEN_CLOSING fades that tint to black and leaves it held.
// the screen undoes none of these
void install_screen_set(unsigned int state);
// take a step of the state
void install_screen_step(void);
// draw the screen and scroll its text. call it from INSTALL_SCREEN_OPENING to
// INSTALL_SCREEN_CLOSING only, as other states leave its alphas unset. the
// prompt takes no press until this has drawn it with install_waiting clear
// (map/map.h)
void install_screen_draw(void);

#endif
