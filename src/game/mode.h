#ifndef GAME_MODE_H
#define GAME_MODE_H
#include "file/address.h"
#include "map/ids.h"
#include "map/map.h"
#include "menu/level.h"
#include "menu/request.h"
#include "system/task.h"

// menu tasks select next_mode unless a fixed destination is listed
enum GameMode {
    MODE_ATTRACT, // cycles through movies, the title screen and demos
    MODE_MAIN_MENU, // MENU_TASK_MAIN_MENU
    MODE_NEW_GAME, // enters MODE_PLAY
    // MENU_TASK_LOAD_GAME resumes MODE_MISSION_PLAY for a save with a chapter,
    // MODE_PLAY otherwise. online saves return to the load menu
    MODE_LOAD_GAME,
    // MENU_REQUEST_OPTIONS returns to the main menu. from MODE_ONLINE,
    // MENU_REQUEST_OPTIONS_EMBLEM returns to the online screen
    MODE_OPTIONS,
    MODE_PLAY,
    // online_choice selects options or the main menu
    MODE_ONLINE,
    MODE_VIEWER, // MENU_REQUEST_VIEWER, then MODE_MAIN_MENU
    MODE_LAUNCH_MENU, // MENU_REQUEST_LAUNCH, then MODE_MAIN_MENU
    MODE_PLAY_END, // dispatches play_end
    MODE_10, // unused, no handler
    // use as game_mode_before to force initialization on the next step
    MODE_NONE = 11,
    MODE_MISSION_PLAY, // play only SavedGame.chapter
    MODE_MISSION_SELECT, // MENU_TASK_MISSION_SELECT
    MODE_PLAYER_SET_SELECT, // MENU_TASK_PLAYER_SET_SELECT
    MODE_DIFFICULTY_SELECT, // MENU_TASK_DIFFICULTY_SELECT
    MODE_CHAPTER_ROW_RETURN, // null menu task, calls address 0
    // leave the title screen for the main menu or fade back to MODE_ATTRACT
    MODE_MENU_FADE,
    MODE_TITLE_LAUNCH, // MENU_TASK_TITLE_LAUNCH
    MODE_FINISH, // MENU_TASK_FINISH returns immediately
    MODE_20 // null menu task, calls address 0
};

// clearing or quitting a mission returns to MODE_MISSION_SELECT, except in
// PLAY_MODE_CHAPTER_ROW, which enters MODE_CHAPTER_ROW_RETURN. restarts reset
// saved_game and request RESTART_KEEP_BEFORE

// outside missions, clearing an online level returns to MODE_ONLINE.
// clearing any other level restarts the game
#define PLAY_END_CLEARED 1

// PLAY_END_QUIT through PLAY_END_RETRY are the play_over_prompt results plus 2.
// a failed load restarts the game

#define PLAY_END_QUIT 2 // restart outside mission mode
// reload the save slot. outside mission mode this adds one continue
#define PLAY_END_CONTINUE 3
// reload the easier game saved by the prompt
#define PLAY_END_EASIER_PLAY 4
#define PLAY_END_RETRY 5 // retry with the same selections

extern unsigned char game_mode;
// handlers initialize on entry when game_mode_before differs from game_mode
extern unsigned char game_mode_before;
// outside a handler, read this for the active mode. the handler may already
// have set game_mode to its next destination
extern unsigned char game_mode_running;
// mode left at the last transition
extern unsigned char mode_left;
// menu selection. load_game_task can return a slot number with
// NEXT_MODE_SAVE_SLOT set instead of a mode
extern int next_mode;
#define NEXT_MODE_SAVE_SLOT 0x80000000
extern int menu_done; // set when the menu task finishes
extern unsigned char play_end; // PLAY_END_ code, 0 during play
extern TaskListEntry game_tasks[13];
// set to return to the online screen after options. MODE_OPTIONS copies this
// flag to options_from_online_kept on entry
extern unsigned char options_from_online;
extern unsigned char options_from_online_kept;
// ONLINE_EXIT_ code, or 0 while the screen is open. exits other than
// ONLINE_EXIT_OPTIONS launch the selected level or return to the main menu
extern unsigned char online_choice;
// level numbers start at 1. both 0 and ONLINE_LEVEL_NONE mean no selection.
// the menu never selects a level. launching one would trigger NOTICE_FATAL
// because the archive path is invalid
#define ONLINE_LEVEL_NONE 0xff
extern unsigned char online_level;
// movie_places_reserve allocates these buffers for MODE_VIEWER
extern FileAddress viewer_movie_buffer;
extern FileAddress viewer_movie_first_texture;
extern FileAddress viewer_movie_second_texture;
// a nonzero value extends the title screen for the voice clip. the flag clears
// when the wait ends
#define TITLE_VOICE_FROM_ATTRACT 1 // initial title sequence
#define TITLE_VOICE_FROM_MENU_FADE 2 // return from main menu
extern unsigned char attract_title_voice;
// play and demo steps save the player's alpha before restoring all active units
// to full opacity. paused steps keep the last saved alpha
extern float player_alpha_kept;
extern unsigned char movie_14_played; // set when an event requests movie 14
extern unsigned char unread_bbba38;
extern unsigned char play_retried; // set after PLAY_END_RETRY
// start address of files unloaded for online play, or 0. unused
extern FileAddress online_unload_start;
extern unsigned char unread_d52951;

// task 0 runs the active mode once per step after its files load
void game_main_loop(void);
#ifdef NGB_ARM64
// task boundary immediately after game_boot
void game_modes_run(void);
#endif

// MODE_PLAY, MODE_MISSION_PLAY and MODE_ONLINE request a restart if
// watched_totals_check detects a change without the corresponding flag
void mode_attract_step(void);
void mode_main_menu_step(void);
void mode_new_game_step(void);
void mode_options_step(void);
void mode_play_step(void);
void mode_online_step(void);
void mode_viewer_step(void);
void mode_launch_menu_step(void);
void mode_play_end_step(void);
void mode_mission_play_step(void);
void mode_mission_select_step(void);
void mode_difficulty_select_step(void);
void mode_chapter_row_return_step(void);
void mode_menu_fade_step(void);
void mode_finish_step(void);
void mode_20_step(void);

// @hack spelling: branch instead of returning the comparison directly
inline bool game_mode_running_is_mission_play(void)
{
    if (game_mode_running == MODE_MISSION_PLAY) {
        return true;
    }
    return false;
}

inline bool mission_play_outside_live_story(void)
{
    return game_mode_running == MODE_MISSION_PLAY &&
           (map_current < MAP_LIVE_STORY_00 || map_current > MAP_LIVE_STORY_03);
}

inline void mode_menu_task_step(int function)
{
    if (game_mode_before != game_mode) {
        menu_task_start(function, TASK_MENUS);
        return;
    }
    if (menu_done) {
        menu_levels.levels[0].restore_item = 1;
        game_mode = next_mode;
    }
}

#endif
