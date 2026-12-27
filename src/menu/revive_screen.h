// the revive screen: a banner that spins in over the play, and breaks apart
#ifndef MENU_REVIVE_SCREEN_H
#define MENU_REVIVE_SCREEN_H

#define REVIVE_OFF 0
#define REVIVE_LOADING 1 // until the load queue is empty
#define REVIVE_SHOWING 2
#define REVIVE_SHOWING_STEPS 180
extern unsigned short revive_state;
extern unsigned short revive_timer; // steps left of REVIVE_SHOWING

// close the texts and message windows over the play, and load the banner into
// an item slot. the screen shows once the load is done
void revive_screen_start(void);
// take a step of the screen, without a draw
void revive_screen_step(void);
// step the screen, and draw it while it shows. it returns revive_state
unsigned short revive_screen_run(void);
// draw the screen as it stands, and start the sound due at this step, if any. a
// second call in the same step starts the sound again
void revive_screen_draw(void);

#endif
