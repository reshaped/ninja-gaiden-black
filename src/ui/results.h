// the results screen, shown as a chapter ends: its counts, the bonuses they add
// to the score, and then the rank
#ifndef UI_RESULTS_H
#define UI_RESULTS_H

// screen_steps_left (ui/screen.h) as each timed state starts
#define RESULTS_LOADING_STEPS 20 // the state also waits for the load queue
#define RESULTS_TALLY_STEPS 535
#define RESULTS_RANK_STEPS 220
#define RESULTS_TALLY_FADE_STEPS 20
#define RESULTS_RANK_FADE_STEPS 30

// set RESULTS_LOADING to show the screen. results_step then takes it from state
// to state, and back to RESULTS_IDLE. each waiting state waits for a press of
// A, X or start. set RESULTS_TALLY_FADING to show only the fade out. 7 is no
// state
enum ResultsState {
    RESULTS_IDLE,
    RESULTS_LOADING, // load the images and take the counts
    RESULTS_TALLY, // count the bonuses up into the total
    RESULTS_RANK, // runs as RESULTS_RANK_AFTER_TALLY does. nothing sets it
    RESULTS_TALLY_WAITING,
    RESULTS_TALLY_FADING,
    // load play's images again. an unnumbered chapter's screen skips this
    RESULTS_TALLY_RELEASING,
    RESULTS_RANK_AFTER_TALLY = 8, // bring the rank in
    RESULTS_RANK_WAITING,
    RESULTS_RANK_FADING,
    RESULTS_RANK_RELEASING, // as RESULTS_TALLY_RELEASING
    RESULTS_STATES
};

#define RANK_LOWEST 4 // the worst results_rank. 0 is the best
// the step at which the rank's name replaces the tally's banner
#define RANK_NAMES_STEP 80

// an emblem shrinks into place and then swells away. the rank, the mission
// title and the mission's end screen (menu/mission_end.h) time it alike
#define EMBLEM_IN_STEP 100 // the emblem begins to come in
#define EMBLEM_LANDS_STEP 140 // it is in place, with its sound and rumble
#define EMBLEM_GONE_STEP 160 // it has swelled away
#define EMBLEM_LANDS_SOUND 0x9c
#define EMBLEM_LANDS_RUMBLE 0x1d8

// values of chapter_shown that are no chapter
#define CHAPTER_SHOWN_MISSION 0x40 // a map of MODE_MISSION_PLAY
// any other map, while saved_game.tournament is above 2
#define CHAPTER_SHOWN_TOURNAMENT 0x80
// the end of play, whose results show the whole game's counts
#define CHAPTER_END 0xfe
// end of play on an online map with saved_game.tournament above 1
#define CHAPTER_END_QUALIFIED 0x81

extern int results_state; // a ResultsState
// the chapter the results and the chapter screen show, from 0. set it before
// either starts. CHAPTER_NONE (game/chapter.h) stands for chapter_current. as
// it ends, a screen sets this to CHAPTER_NONE
extern unsigned char chapter_shown;
extern unsigned char results_rank; // 0 to RANK_LOWEST
extern int chapter_banner_shown; // nonzero to draw the banner with the tally
// the x offsets of the rank's two layers of bands, in pixels
extern short results_band_scroll_left; // 0 or less
extern unsigned short results_band_scroll_right;
extern int unread_8db024; // cleared with the scrolls

// return whether chapter is an end of play or CHAPTER_NONE
int chapter_is_unnumbered(unsigned char chapter);
// put the screen in state. it does nothing for a state of RESULTS_STATES or
// more.
//
// RESULTS_LOADING takes the screen over from play. it holds play's tasks and
// adds 1 to menus_out (game/play.h). it hides the HUD, closes play's texts,
// stops every sound and unloads PLAY_IMAGES_BANK (ui/image_bank.h).
//
// the press that ends the rank takes 1 from menus_out. the screen's end lets
// play's tasks run, even for a screen set to RESULTS_TALLY_FADING, which held
// nothing
void results_state_set(unsigned int state);
// step the screen. call it once a step
void results_step(void);
// draw the tally. call it once a step, and only in RESULTS_TALLY,
// RESULTS_TALLY_WAITING, RESULTS_TALLY_FADING, RESULTS_RANK or
// RESULTS_RANK_AFTER_TALLY. in RESULTS_TALLY it also plays the tally's sounds
// and counts up the bonuses, which the score gains as that state ends
void results_draw(void);
// draw the rank, over the tally while the rank comes in. call it once a step,
// and only in RESULTS_RANK, RESULTS_RANK_AFTER_TALLY, RESULTS_RANK_WAITING or
// RESULTS_RANK_FADING. it also starts the rank's sounds and rumble
void results_rank_draw(void);

#endif
