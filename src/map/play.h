#ifndef MAP_PLAY_H
#define MAP_PLAY_H
#include "character/state.h"
#include "unit/unit.h"

struct MapMarkBoxList;

extern char player_control; // whether the player can be steered
// countdown to the revive screen, then to health restoration. zero when idle
extern int player_revive_steps;
// clear pending slots and wait for player_slots_check next step. never set
extern unsigned char player_slots_check_due;
// player set to load next step, or PLAYER_SET_NONE
extern unsigned char player_files_pending;
extern unsigned int defeat_count; // nothing reads it
// the index in MAP_SECTION_MARK_BOXES of the list mark_box_update reads
extern unsigned char mark_box_list;

inline void player_control_set(char on)
{
    if (units[0].family == UNIT_CHARACTER && units[0].record < CHARACTERS) {
        character_states[units[0].record].enabled = on;
    }
    player_control = on;
}

// update item timers and revival before moving units. recover a falling player
// outside all rooms at the last standing position. remove spent characters, and
// any character but the player that falls into a void. attached items and
// listed children inherit visibility
//
// run on a task. skip while play tasks are held or the menu is open
void units_play_step(void);
// on death, a held player or no_revive triggers game over. otherwise disable
// control. with air left and ITEM_RE_MAX in inventory, the revive screen
// restores health, points and air. returns true while out of health or waiting
// for the screen. requires a task
bool player_revive_step(void);
// the chosen player set overrides the request. skip PLAYER_SET_NONE and the
// current set. call from a task with play paused during loading
void player_files_change(unsigned char set);
// track the player's stage while loaded
void player_stage_note(void);
// overlapping boxes favour the current box. set mark_box_current to
// MARK_BOX_NONE outside all boxes. lists may be null
void mark_box_update(MapMarkBoxList *lists, unsigned char index);
// update play holds, collect active rooms, clear menu_done and scene_skipped
// and advance play and chapter timers
void map_step_end(void);

#endif
