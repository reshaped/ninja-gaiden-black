#ifndef MAP_END_H
#define MAP_END_H

// kinds 1 and 4 each have their own end music. both stop the camera during
// pad-controlled movement. the other kinds share the default music
#define PLAY_OVER_KIND_DEFAULT 0
#define PLAY_OVER_KIND_1 1
// stop immediately without saving the player and events or offering easier play
#define PLAY_OVER_KIND_UNSAVED 3
#define PLAY_OVER_KIND_4 4

// play_over_prompt's answers
#define PLAY_OVER_QUIT 0
#define PLAY_OVER_CONTINUE 1 // resume from the save slot
#define PLAY_OVER_EASIER_PLAY 2 // accepted and saved the lower difficulty
#define PLAY_OVER_RETRY 3 // retry without a save slot

extern unsigned char play_over_kind; // a PLAY_OVER_KIND_
// play_over_prompt selects the continue reward. the player receives it
// after the save loads
extern int reward_item;

// stop play, start the ending music and wait for a response on the current
// task. write play time to the system save. PLAY_OVER_KIND_UNSAVED skips
// saving the player and events. all other kinds reset to PLAY_OVER_KIND_DEFAULT
unsigned char play_over_prompt(void);
// show chapter or mission results, write rewards to the system save and
// set play_end to PLAY_END_CLEARED. call from a task
void map_clear_run(void);
// reward the first continue and multiples of three (1, 3, 6, 9, ...).
// the caller restricts rewards to difficulty 0
int reward_count_due(int count);

#endif
