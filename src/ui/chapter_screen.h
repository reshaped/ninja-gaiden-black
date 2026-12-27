// the chapter screen, shown as a chapter begins: the chapter's number and name
// over a scrolling backdrop. to show it, set chapter_shown (ui/results.h) and
// start CHAPTER_SCREEN_LOADING. it waits for a press, fades out and ends idle.
// play_hold (map/map.h) holds play's tasks until the screen is idle, and
// menus_out (game/play.h) counts it until its fade ends.
//
// map_change shows it with the _CHANGE_ states, which leave play_hold and
// menus_out alone. map_change itself loads the screen's images and waits for
// the press
#ifndef UI_CHAPTER_SCREEN_H
#define UI_CHAPTER_SCREEN_H

// the file of the screen's images, and their bank. MODE_MISSION_PLAY takes the
// _MISSION file and bank. the file loads in place of PLAY_IMAGES_FILE
// (ui/image_bank.h)
#define CHAPTER_SCREEN_FILE 0x64e
#define CHAPTER_SCREEN_BANK 10
#define CHAPTER_SCREEN_FILE_MISSION 0xcf3
#define CHAPTER_SCREEN_BANK_MISSION 0x265

#define CHAPTER_SCREEN_LOADING_STEPS 20 // the least that loading takes
// the steps after which loading stops waiting for CHAPTER_SCREEN_KEY and for
// the file. CHAPTER_SCREEN_LOADING still waits until the load queue is idle
#define CHAPTER_SCREEN_WAIT_MOST 300
#define CHAPTER_SCREEN_SHOWING_STEPS 200
#define CHAPTER_SCREEN_FADE_STEPS 20

enum ChapterScreenState {
    CHAPTER_SCREEN_IDLE,
    CHAPTER_SCREEN_LOADING, // its images load, and CHAPTER_SCREEN_KEY
    CHAPTER_SCREEN_SHOWING, // its parts come in
    // it waits for a press of A, X or start. a screen that map_change shows
    // waits until map_change starts its fade
    CHAPTER_SCREEN_WAITING,
    // fade to black. starting here skips the hold on play and the increment of
    // menus_out. finishing still decrements menus_out and resumes play
    CHAPTER_SCREEN_FADING,
    CHAPTER_SCREEN_RELOADING, // PLAY_IMAGES_FILE loads back
    CHAPTER_SCREEN_CHANGE_LOADING, // CHAPTER_SCREEN_KEY loads
    CHAPTER_SCREEN_CHANGE_FADING,
    CHAPTER_SCREEN_STATES
};

extern unsigned int chapter_screen_state; // a ChapterScreenState
extern unsigned int chapter_screen_wait; // the steps that loading has taken
extern int chapter_screen_unattended; // 1 while map_change shows it
// the value of screen_steps (ui/screen.h) when the prompt to go on began to
// fade in, or 0 before. the prompt waits for install_waiting (map/map.h) to
// clear
extern int chapter_screen_prompt_step;
// the scrolls of the backdrop's two layers, in pixels
extern short chapter_screen_scroll_near;
extern short chapter_screen_scroll_far;

// make the screen idle, whatever it was doing. it loads nothing back, and
// leaves play_hold and menus_out as they are. it clears screen_steps,
// screen_steps_left and screen_level (ui/screen.h), which other screens share,
// and mission_title_steps (menu/mission_end.h). it sets chapter_banner_shown
// (ui/results.h)
void chapter_screen_clear(void);
// enter the requested state and run its setup. loading resets results to
// RESULTS_IDLE, hides the HUD and closes the caption, prompt and main box
// (ui/text_box.h)
void chapter_screen_state_set(unsigned int state);
// run the screen for a step
void chapter_screen_step(void);
// draw the screen. call it after each chapter_screen_step that leaves the
// screen showing, waiting or fading: in any other state it reads unset values.
// it plays the title's sound as the title appears, except in
// MODE_MISSION_PLAY
void chapter_screen_draw(void);

#endif
