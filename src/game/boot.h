#ifndef GAME_BOOT_H
#define GAME_BOOT_H

// both restarts return to MODE_ATTRACT
#define RESTART_FROM_NONE 1 // restart the full attract sequence
// preserve game_mode_before so a restart from MODE_PLAY_END skips to the title
#define RESTART_KEEP_BEFORE 3

// a launch request from another title encodes slot n as LAUNCH_REQUEST_SLOT + n
#define LAUNCH_REQUEST_NONE 0
#define LAUNCH_REQUEST_NO_SLOT 1
#define LAUNCH_REQUEST_SLOT 2

// RESTART_ request for the next step, or 0
extern unsigned char restart_request;
extern unsigned char game_restarting;
// consecutive steps holding Start and Back together
extern int restart_hold_steps;
extern unsigned char startup_screen_loaded;
// an unreadable system save at startup disables system_save_write
extern unsigned char system_save_unread;
// set once play_time_base includes the system save's play time
extern unsigned char time_played_loaded;
// entries per localized string table
#define LANGUAGES 6
// index into localized string tables
extern unsigned int language;
#define LANGUAGE_JAPANESE 0
#define LANGUAGE_ENGLISH 1

// call once before starting tasks, after creating the Direct3D device and
// allocating system_state.blocks. the directory buffer can overrun blocks[1] if
// allocation fell short of the requested size
void game_systems_init(void);
// on task 0, read the system save and start the loader, screen and draw tasks.
// startup_run selects the initial mode
void game_boot(void);

// reset the world, sound, menus and screens. unload shared files and all files
// from LOADED_PLAY_FILES onward, including those marked to keep.
// call from a task since this waits for the load queue
void game_reset_for_start(void);
// remove every unit, stage and model, and reset saved_game
void world_clear(void);

// load resident files behind the startup screen. hold Start or A on any pad to
// skip the fade. apply the launch request to game_mode. if the requested save
// fails to load, leave game_mode alone and request RESTART_KEEP_BEFORE
void startup_run(void);
// show the Japanese region notice unless another title launched the game
void japan_notice_show(void);
// load the startup images, start the fade and select screen_font by region.
// skip all three when launched by another title
void startup_screen_load(void);
// call once per step to process restart_request. holding Start and Back for
// over 30 steps overrides it with RESTART_FROM_NONE. return true on restart
bool restart_on_request(void);
// allow the disconnected pad notice outside MODE_ATTRACT and MODE_NONE.
// during play or a mission, require MAP_STATE_CLEARED, MAP_STATE_OVER or
// pad_notice_allowed_in_play
bool pad_notice_allowed(void);
// leave all state unchanged and return LAUNCH_REQUEST_NONE if the launch data
// doesn't apply. otherwise copy the language and pad port without validation
// and update pad_missing. return LAUNCH_REQUEST_SLOT plus the slot, or
// LAUNCH_REQUEST_NO_SLOT if the slot is out of range
unsigned char launch_hand_over_apply(void);

#endif
