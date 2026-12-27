// menu requests and tasks shared by the front end and gameplay
#ifndef MENU_REQUEST_H
#define MENU_REQUEST_H

struct MenuPage;

// the requests, each the index of its pages in menu_request_pages
#define MENU_REQUEST_CHOICES 0 // unused
#define MENU_REQUEST_INVENTORY 1 // opens at the tab and list last left
#define MENU_REQUEST_LOAD 2 // unused
#define MENU_REQUEST_OPTIONS 3
#define MENU_REQUEST_INVENTORY_CARDS 4 // unused
#define MENU_REQUEST_SAVE 5 // unused
#define MENU_REQUEST_LAUNCH 6 // the code menu. its choice launches a title
#define MENU_REQUEST_SHOP 7
#define MENU_REQUEST_VIEWER 8
#define MENU_REQUEST_DESCRIBED_ITEM 9 // the inventory, opened at one item
#define MENU_REQUEST_MAP_ITEM 10 // the inventory, opened at one map
#define MENU_REQUEST_OPTIONS_EMBLEM 11 // the options, opened at EMBLEM_ROW
#define MENU_REQUESTS 12

extern MenuPage *menu_request_pages[MENU_REQUESTS];

// menu_task_start checks these task IDs first. other MENU_REQUEST_ values start
// the matching request
#define MENU_TASK_MAIN_MENU 0
#define MENU_TASK_LOAD_GAME 2
#define MENU_TASK_SAVE_GAME 5
#define MENU_TASK_MISSION_SELECT 12
#define MENU_TASK_PLAYER_SET_SELECT 13
#define MENU_TASK_DIFFICULTY_SELECT 14
#define MENU_TASK_TITLE_LAUNCH 16
#define MENU_TASK_FINISH 17 // ends at once
#define MENU_TASKS 19

// start function, a MENU_TASK_ or a MENU_REQUEST_, on task. menu_done (game/
// mode.h) becomes 0, and 1 once the function has finished. task is an index of
// tasks, and mustn't be the current one
void menu_task_start(int function, int task);
// the function menu_task_start last started, or the request menu_run runs. it
// is -1 after menu_levels_reset, and once a request finishes
extern int menu_task_request;
// set menu_done and end the current task. it never returns
void menu_task_finish(void);

// run request to its end, a step of its pages at a time. next_mode (game/
// mode.h) becomes the choice it ends on, and menu_done 1. call it on a task
void menu_run(int request);
// put every level back on page 0, and forget the tabs, lists, rows and items
// that requests keep for the next. menu_task_request becomes -1
void menu_levels_reset(void);

// suspend play (map/suspend.h) and open the inventory on the calling
// task. fade back in once the player's slots have loaded.
//
// a word identifies the map containing that mark box (game/play.h)
void stage_inventory_task(void);
void stage_described_item_run(int id); // opens at item id
void stage_map_item_run(int word); // opens at the map that holds word
void stage_map_item_task(void); // opens at mark_box_current's map
// start the title launch screen on TASK_MENUS. suspend play first. the screen
// doesn't read value
void stage_launch_start(int value);
// suspend play and its sounds, run the shop on TASK_MENUS, and resume play as
// the shop's last frame dissolves. list is the one to sell from, as
// menu_request_value takes it. call it on a task other than TASK_MENUS. a
// stream sound that was playing doesn't resume, since the shop ends it
void stage_shop_run(int list);

// set the value before starting the request.
//
// MENU_REQUEST_DESCRIBED_ITEM takes an item ID. MENU_REQUEST_MAP_ITEM
// takes the ID of a word on the map.
//
// MENU_REQUEST_LAUNCH offers unlocked games. a zero value also admits
// games whose items the player owns and passes last_saved_slot to the
// next title. other values pass no slot. if no games qualify, the menu
// still offers the first game.
//
// MENU_REQUEST_SHOP uses the first list for this difficulty at zero and
// the second otherwise. on MAP_LIVE_STORY_00 through MAP_LIVE_STORY_03
// the value indexes the data file's live story lists
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned short menu_request_value;
#ifdef __cplusplus
}
#endif

// while it is set, an inventory request doesn't keep its tab and list for the
// next to open at. a change of tab clears it, and so does the end of any
// request
extern unsigned char menu_levels_not_kept;
// 1 for MENU_REQUEST_DESCRIBED_ITEM and MENU_REQUEST_MAP_ITEM, and 0 for the
// others. a map request clears it where there are maps but none holds the
// word
extern int menu_from_stage;
// the list of tab 0, the equipment, as it was last left
extern unsigned char kept_equip_list;

#endif
