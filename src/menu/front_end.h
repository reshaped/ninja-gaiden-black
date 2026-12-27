// the front end's screens, each a task that its mode starts (game/mode.h). a
// task runs its screen until it closes, chooses next_mode, sets menu_done
// and ends
#ifndef MENU_FRONT_END_H
#define MENU_FRONT_END_H

#include "menu/tween.h"

struct DifficultySelect;

#define PLAYER_SETS 5

#define FRONT_END_MUSIC 0x5c
#define TITLE_LAUNCH_MUSIC 0x5b // for the screen that launches a title
#define TITLE_MUSIC 0x5a // the title screen's

void main_menu_task(void);
// save the difficulty choice and continue to MODE_PLAYER_SET_SELECT, or cancel
// to MODE_MAIN_MENU.
//
// when only one difficulty is available the screen stays hidden. entry from
// MODE_MAIN_MENU selects difficulty 1 and continues. other callers return to
// the main menu
void difficulty_select_task(void);
// on selection, write player_set_select.chosen and set picked. cancel returns
// to mode_left with picked clear. check picked because PLAYER_SET_NONE is also
// a valid choice.
//
// from MODE_MAIN_MENU or MODE_DIFFICULTY_SELECT, selection prepares a fresh
// story and enters MODE_NEW_GAME. other callers regain control. from
// MODE_DIFFICULTY_SELECT with only one set unlocked, skip the screen and use
// PLAYER_SET_NONE
void player_set_select_task(void);
void mission_select_task(void);
void title_launch_task(void); // launches another title
// read a save and go on to it by NEXT_MODE_SAVE_SLOT, or go back to
// MODE_MAIN_MENU. PAD_Y goes on to MODE_PLAYER_SET_SELECT instead
void load_game_task(void);
void save_game_task(void);

extern DifficultySelect difficulty_select;
// read which difficulties are unlocked and which are new, and put the cursor
// on difficulty 1. difficulty_select_task shows them as this leaves them, so
// call this first
void difficulty_select_refresh(DifficultySelect *select);

#define SAVE_SLOT_NONE 0xffffffff
// last save slot passed to the next launch. starts at 0. the load and save
// lists and the save screen reset it to SAVE_SLOT_NONE on opening
extern unsigned int last_saved_slot;

#endif
