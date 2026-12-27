// the end of a mission, which shows an emblem and the score until a press, and
// the title the chapter screen shows as a mission starts
#ifndef MENU_MISSION_END_H
#define MENU_MISSION_END_H

// the states of the end
#define MISSION_END_DONE 0
#define MISSION_END_SHOWING 1

struct MissionEndPhase {
    int state;
    // the state the fade to black leads to. outside the fade it equals state
    int next;
    int steps; // since mission_end_start
    int leave_elapsed; // the steps of the fade to black so far
};

// call once to settle the score and close play text and message windows.
// outside live story, add mission bonuses before scaling by difficulty or zero
// the score at the time limit. live story only scales the score
void mission_end_start(MissionEndPhase *phase);
// take a step of phase. after a while PAD_START, PAD_A or PAD_X fades the
// screen to black, and then state is MISSION_END_DONE. screen tint 0 holds the
// black until it is stopped (screen/tint.h)
void mission_end_step(MissionEndPhase *phase);
// draw phase, unless it is done. call it once after each mission_end_step: it
// starts the sounds, the end music and the rumble by phase->steps
void mission_end_draw(MissionEndPhase *phase);

// take a step of the mission's title and draw it, with its sounds and rumble.
// the name is saved_game.chapter's, but the row and the number are those of
// mission_select's cursor (menu/mission_select.h). put the cursor on the
// mission first
void mission_title_step_draw(void);
extern int mission_title_steps; // 0 starts the title over

#endif
