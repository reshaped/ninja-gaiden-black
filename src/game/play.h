#ifndef GAME_PLAY_H
#define GAME_PLAY_H
#include "item/inventory.h"
#include "system/task.h"

// shared by map_task and map_pending_task
#define MAP_TASK 1

// timers count down in steps during play
#define COUNTDOWNS 5
extern unsigned short countdowns[COUNTDOWNS];

// tasks suspended while menus are open
extern struct TaskListEntry hold_tasks[7];
// number of open menus
extern char menus_out;
// menus_out on the previous call to play_hold_update
extern unsigned char play_hold_before;
// set when a menu, movie or load pauses play
extern "C" unsigned char world_paused;
// value of world_paused when task_yield last resumed
extern unsigned char world_paused_before;
// set while TASK_MENUS runs the pause menu or map
extern unsigned char play_menu_out;
#define MARK_BOX_NONE 0xffff
// current mark box ID or MARK_BOX_NONE. item_with_word maps this ID to the
// player's map item
extern "C" unsigned short mark_box_current;

// initial inventory, terminated by ITEM_NONE
extern struct InventoryEntry inventory_first_amounts[4];
// set while map_start loads the map, until player placement
extern unsigned char map_starting;
// index of the player's stage or STAGE_NONE
extern unsigned char player_stage_index;
extern unsigned char pickup_notice_shown; // unused
extern "C" {
// total health from the player's setup script
extern unsigned short player_script_total;
extern unsigned short unread_d52b38;
extern unsigned short unread_d52b3a;
}
// set if map_task ran gameplay on the last step
extern unsigned char play_step_ran;
// clear to prevent Ryu from requesting camera scripts
extern unsigned char ryu_request_script_allowed;

// process input and update all units once per step. never returns
void play_task(void);
// return 1 if all five timers are nonzero
int countdowns_all_running(void);
// reset the shortest timer to 900 steps. ties go to the first index
void countdown_restart_least(void);
// return 1 for a GESTURE_ supplied by the current unit's simulated pad.
// return 0 if input is disabled
int current_stand_in_has_gesture(int gesture);
// reset controller input, camera controls, timers, character state and AI
void play_systems_reset(void);

// call once per step to close an open menu or process new menu requests.
// Start or a disconnected pad opens the pause menu. outside missions,
// PAD_ACTION_MAP opens the local map or explains why it is unavailable.
// the player must be alive, in control and outside a cutscene
void play_menu_toggle(void);
// the highest active hold level takes precedence
#define PLAY_HOLD_LEVEL_NONE 0
#define PLAY_HOLD_LEVEL_MENU 1 // menus_out > 0
#define PLAY_HOLD_LEVEL_PAUSE 2 // play_menu_out == 1
#define PLAY_HOLD_LEVEL_TASKS 3 // play tasks suspended
unsigned char play_hold_level(void);
// call from a task. wait for player slot files, then call map_resume(fade_in)
void map_resume_when_free(int fade_in);
// call once per step. opening the first menu pauses the world and suspends
// hold_tasks. closing the last menu reverses both changes. transitions directly
// between zero and two open menus have no effect
void play_hold_update(void);

// call from a task. reset the world, wait for old files to unload and start
// play_tasks. resume a saved player unless a reset flag is set. a fresh start
// preserves difficulty, chapter, chapter_row, play_mode, online_map and
// player_set_chosen. missions begin at the first chapter map. a new online game
// copies 64 bytes from address 0 into summary_title, which faults if the first
// page is unmapped
void play_begin(void);
// build mission links for saved_game.chapter. the MAP_LIVE_STORY_01 chapter
// keeps its existing links
void chapter_links_set(void);
// clear the chapter, map, units, stages, map frames and play_end
void play_new_reset(void);
// clear event requests, level state, music, camera areas, pending items and
// drops. enable player control and select the online map or MAP_YASIKI_00
void play_state_reset(void);
// refill air and select the player set. pass MAP_SECTION_START commands or
// null. use inventory_first_amounts if no command adds an item. preserve the
// ITEM_CLLCT count, or the entire inventory if player_kept is set
void inventory_start(const unsigned int *commands);
// save the active player and map memory, then clear map entities, effects,
// music state and groups. abort the load queue
void play_reset(void);
// reset lighting, audio filtering, water fog, trails, cloth and effects.
// if restore is set, recover reverb, lighting, fog and shade from saved_game
void play_looks_reset(bool restore);
void events_reset(void);
// release models and reset all units and stages
void units_and_stages_reset(void);
// sum the health words from the player's KIND_SCRIPT_SETUP into
// player_script_total
void player_script_setup_read(void);
// nonzero while a request is queued or a map is starting
unsigned char loading_busy(void);
// stop sound, reset the world and suspend play_tasks. leave loads running and
// skip the player save
void play_end_reset(void);
void map_pending_task_start(void); // uses the MAP_TASK slot
// save the first file block for each pending player item and clear its request
void player_slot_blocks_set(void);

#endif
