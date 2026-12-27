#ifndef GAME_REQUESTS_H
#define GAME_REQUESTS_H
#include "character/info.h"

struct Unit;

#define PENDING_ITEMS_WAITING 0 // items not yet equipped
#define PENDING_ITEMS_LOADING 1 // items equipped, files loading
#define PENDING_ITEMS_DONE 2

// stop any existing cover before starting a new one
#define LOAD_COVER_REQUEST_COVER 0
#define LOAD_COVER_REQUEST_STOP 1
#define LOAD_COVER_REQUEST_NONE 2
#define LOAD_COVER_NONE 0
#define LOAD_COVER_STARTING 1
#define LOAD_COVER_COVERING 2
#define LOAD_COVER_STOPPING 3

#define SCREEN_SPIN_REQUEST_END 0
#define SCREEN_SPIN_REQUEST_RESTART 1 // stop the current spin first
// leave this request pending if no spin is active
#define SCREEN_SPIN_REQUEST_END_RUNNING 2
#define SCREEN_SPIN_REQUEST_NONE 3
// both ending states release the same two holds
#define SCREEN_SPIN_NONE 0
#define SCREEN_SPIN_ENDING 1
#define SCREEN_SPIN_STARTING 2
#define SCREEN_SPIN_RUNNING 3
#define SCREEN_SPIN_ENDING_BEGUN 4

// fade duration in frames. starting a new track takes three times as long
#define EVENT_MUSIC_FADE_FRAMES 30

// item ID per player slot, or ITEM_NONE
extern unsigned short player_items_pending[CHARACTER_SLOTS];
extern unsigned char player_items_pending_state; // PENDING_ITEMS_ code
extern unsigned char load_cover_request; // LOAD_COVER_REQUEST_ code
extern unsigned char load_cover_state; // LOAD_COVER_ code
extern unsigned char screen_spin_request; // SCREEN_SPIN_REQUEST_ code
extern unsigned char screen_spin_state; // SCREEN_SPIN_ code
// these flags let time and ticks advance past SCREEN_SPIN_HOLD_TIME and
// SCREEN_SPIN_HOLD_TICKS respectively. screen_spin_start clears both
extern char screen_spin_time_released;
extern char screen_spin_ticks_released;
// track selected by an event or scene. MUSIC_NONE leaves the current track
// playing. event_music_held suppresses the map music
extern int event_music;
// replacement track or MUSIC_NONE
extern int music_override;
// while a replacement or scene track plays, music events update event_music
// without changing the audible track
extern unsigned char music_overriding;

// map_task processes these three requests once per step

// equip pending items and load their files
void player_items_pending_give(void);
// an active load cover counts as an open menu in menus_out
void load_cover_step(void);
// apply the pending spin request
void screen_spin_step(void);

// fade in a replacement track. MUSIC_NONE raises the current track to 100%
void music_override_start(int music);
// end an active override. if event_music_held is set, restore event_music or
// bring the current track back to full volume for MUSIC_NONE. otherwise fade
// out if music_up is clear
void music_override_end(void);
// units outside the array or with inactive character info count as down. a
// fallen player consumes ITEM_RE_MAX if available. return false on revival.
// player_revive_step restores control after the revive screen
bool unit_down_unless_revived(Unit *unit);
// save the player and map, then return the result of save_screen_run.
// install_list selects extra archives to install on resume, or
// INSTALL_LIST_NONE
unsigned int save_point_run(unsigned short install_list);
// call from a task. suspend play for the save menu and resume on exit.
// return the chosen slot or SAVE_SLOTS if no save was made
int save_screen_run(void);

#endif
