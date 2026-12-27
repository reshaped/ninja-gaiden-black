// the pages and the items of every menu request, and the task that runs one

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <xbox.h>
#include "game/boot.h"
#include "game/mode.h"
#include "game/world.h"
#include "input/pad.h"
#include "item/table.h"
#include "item/use.h"
#include "menu/choice.h"
#include "menu/code_menu.h"
#include "menu/front_end.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/launch.h"
#include "menu/level.h"
#include "menu/movie_viewer.h"
#include "menu/options.h"
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "menu/request.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/shop.h"
#include "menu/tabs.h"
#include "render/graphics.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/disc_error.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "menu/menu_request/text.inc"
#include "menu/menu_request/values.inc"

#define FADE_IN_STEPS 30
#define INVENTORY_SOUND 4

// the tabs with a page. MENU_TAB_PAGELESS comes after them
#define INVENTORY_TABS 5
#define CARDS_TITLE_LIST 2 // the list of MENU_TAB_CARDS that is the title

// menu_choices entries that start a request. a finished request leaves its
// entry's index among the choices on offer in back_item, for
// MENU_REQUEST_CHOICES. nothing starts that request
#define MENU_CHOICE_LOAD 1
#define MENU_CHOICE_VIEWER 2
#define MENU_CHOICE_LAUNCH 3
#define MENU_CHOICE_ONLINE 4 // opens MENU_REQUEST_OPTIONS_EMBLEM
#define MENU_CHOICE_OPTIONS 5

void menu_task(void);
void menu_request_start(int request);
void menu_choices_offer(void);
void save_list_open(int request);
void inventory_open(int request);
void shop_open(void);
void code_menu_open(void);
void options_edit_begin(void);
void menu_request_finish(int request, int choice);
void inventory_finish(void);
void options_edit_commit(int request);
void menu_launch_title(int choice);

TaskFunction menu_tasks[MENU_TASKS] = {
    main_menu_task,
    menu_task,
    load_game_task,
    menu_task,
    menu_task,
    save_game_task,
    menu_task,
    menu_task,
    menu_task,
    menu_task,
    menu_task,
    menu_task,
    mission_select_task,
    player_set_select_task,
    difficulty_select_task,
    NULL,
    title_launch_task,
    menu_task_finish,
    NULL,
};

unsigned char unread_4289dc[4] = {
#include "menu/menu_request/unread_4289dc.inc"
};

MenuItem choice_page_0_items[2] = {
    {CHOICE_PAGE_0_ITEMS_0_KEY,
     CHOICE_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {CHOICE_PAGE_0_ITEMS_0_INPUT_KIND,
      0,
      {0, 0},
      0,
      CHOICE_PAGE_0_ITEMS_0_INPUT_HIGH},
     choice_page_handler,
     {CHOICE_PAGE_0_ITEMS_0_UNK_18_0}},
    {CHOICE_PAGE_0_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem choice_page_1_items[2] = {
    {CHOICE_PAGE_1_ITEMS_0_KEY,
     CHOICE_PAGE_1_ITEMS_0_ACTION,
     0,
     0,
     {CHOICE_PAGE_1_ITEMS_0_INPUT_KIND,
      0,
      {0, 0},
      0,
      CHOICE_PAGE_1_ITEMS_0_INPUT_HIGH},
     choice_page_handler,
     {CHOICE_PAGE_1_ITEMS_0_UNK_18_0}},
    {CHOICE_PAGE_1_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage choice_pages[3] = {
#include "menu/menu_request/choice_pages.inc"
};

ChoiceOffer menu_choices[MENU_CHOICES] = {
#include "menu/menu_request/menu_choices.inc"
};

unsigned char unread_428ab0[4] = {
#include "menu/menu_request/unread_428ab0.inc"
};

MenuItem inventory_page_0_items[7] = {
    {0,
     INVENTORY_PAGE_0_ITEMS_0_ACTION,
     INVENTORY_PAGE_0_ITEMS_0_OPENS_PAGE,
     INVENTORY_PAGE_0_ITEMS_0_OPENS,
     {INVENTORY_PAGE_0_ITEMS_0_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_1_KEY,
     INVENTORY_PAGE_0_ITEMS_1_ACTION,
     INVENTORY_PAGE_0_ITEMS_1_OPENS_PAGE,
     INVENTORY_PAGE_0_ITEMS_1_OPENS,
     {INVENTORY_PAGE_0_ITEMS_1_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_1_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_2_KEY,
     INVENTORY_PAGE_0_ITEMS_2_ACTION,
     INVENTORY_PAGE_0_ITEMS_2_OPENS_PAGE,
     INVENTORY_PAGE_0_ITEMS_2_OPENS,
     {INVENTORY_PAGE_0_ITEMS_2_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_2_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_3_KEY,
     INVENTORY_PAGE_0_ITEMS_3_ACTION,
     INVENTORY_PAGE_0_ITEMS_3_OPENS_PAGE,
     INVENTORY_PAGE_0_ITEMS_3_OPENS,
     {INVENTORY_PAGE_0_ITEMS_3_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_3_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_4_KEY,
     INVENTORY_PAGE_0_ITEMS_4_ACTION,
     INVENTORY_PAGE_0_ITEMS_4_OPENS_PAGE,
     INVENTORY_PAGE_0_ITEMS_4_OPENS,
     {INVENTORY_PAGE_0_ITEMS_4_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_4_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_5_KEY,
     INVENTORY_PAGE_0_ITEMS_5_ACTION,
     0,
     0,
     {INVENTORY_PAGE_0_ITEMS_5_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_0_ITEMS_5_UNK_18_0}},
    {INVENTORY_PAGE_0_ITEMS_6_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_1_items[7] = {
    {0,
     INVENTORY_PAGE_1_ITEMS_0_ACTION,
     INVENTORY_PAGE_1_ITEMS_0_OPENS_PAGE,
     INVENTORY_PAGE_1_ITEMS_0_OPENS,
     {INVENTORY_PAGE_1_ITEMS_0_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_1_KEY,
     INVENTORY_PAGE_1_ITEMS_1_ACTION,
     INVENTORY_PAGE_1_ITEMS_1_OPENS_PAGE,
     INVENTORY_PAGE_1_ITEMS_1_OPENS,
     {INVENTORY_PAGE_1_ITEMS_1_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_1_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_2_KEY,
     INVENTORY_PAGE_1_ITEMS_2_ACTION,
     INVENTORY_PAGE_1_ITEMS_2_OPENS_PAGE,
     INVENTORY_PAGE_1_ITEMS_2_OPENS,
     {INVENTORY_PAGE_1_ITEMS_2_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_2_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_3_KEY,
     INVENTORY_PAGE_1_ITEMS_3_ACTION,
     INVENTORY_PAGE_1_ITEMS_3_OPENS_PAGE,
     INVENTORY_PAGE_1_ITEMS_3_OPENS,
     {INVENTORY_PAGE_1_ITEMS_3_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_3_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_4_KEY,
     INVENTORY_PAGE_1_ITEMS_4_ACTION,
     INVENTORY_PAGE_1_ITEMS_4_OPENS_PAGE,
     INVENTORY_PAGE_1_ITEMS_4_OPENS,
     {INVENTORY_PAGE_1_ITEMS_4_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_4_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_5_KEY,
     INVENTORY_PAGE_1_ITEMS_5_ACTION,
     0,
     0,
     {INVENTORY_PAGE_1_ITEMS_5_INPUT_KIND},
     inventory_tabs_handler,
     {INVENTORY_PAGE_1_ITEMS_5_UNK_18_0}},
    {INVENTORY_PAGE_1_ITEMS_6_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_2_items[4] = {
    {0,
     INVENTORY_PAGE_2_ITEMS_0_ACTION,
     0,
     0,
     {INVENTORY_PAGE_2_ITEMS_0_INPUT_KIND},
     inventory_equip_handler,
     {INVENTORY_PAGE_2_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_2_ITEMS_1_KEY,
     INVENTORY_PAGE_2_ITEMS_1_ACTION,
     0,
     0,
     {INVENTORY_PAGE_2_ITEMS_1_INPUT_KIND},
     inventory_equip_handler,
     {INVENTORY_PAGE_2_ITEMS_1_UNK_18_0}},
    {INVENTORY_PAGE_2_ITEMS_2_KEY,
     INVENTORY_PAGE_2_ITEMS_2_ACTION,
     0,
     0,
     {INVENTORY_PAGE_2_ITEMS_2_INPUT_KIND},
     inventory_equip_handler,
     {INVENTORY_PAGE_2_ITEMS_2_UNK_18_0}},
    {INVENTORY_PAGE_2_ITEMS_3_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_4_items[2] = {
    {0,
     INVENTORY_PAGE_4_ITEMS_0_ACTION,
     0,
     0,
     {INVENTORY_PAGE_4_ITEMS_0_INPUT_KIND},
     inventory_usable_handler,
     {INVENTORY_PAGE_4_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_4_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_3_items[2] = {
    {0,
     INVENTORY_PAGE_3_ITEMS_0_ACTION,
     0,
     0,
     {INVENTORY_PAGE_3_ITEMS_0_INPUT_KIND},
     inventory_ninpo_handler,
     {INVENTORY_PAGE_3_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_3_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_5_items[4] = {
    {0,
     INVENTORY_PAGE_5_ITEMS_0_ACTION,
     INVENTORY_PAGE_5_ITEMS_0_OPENS_PAGE,
     INVENTORY_PAGE_5_ITEMS_0_OPENS,
     {INVENTORY_PAGE_5_ITEMS_0_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_5_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_5_ITEMS_1_KEY,
     INVENTORY_PAGE_5_ITEMS_1_ACTION,
     INVENTORY_PAGE_5_ITEMS_1_OPENS_PAGE,
     INVENTORY_PAGE_5_ITEMS_1_OPENS,
     {INVENTORY_PAGE_5_ITEMS_1_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_5_ITEMS_1_UNK_18_0}},
    {INVENTORY_PAGE_5_ITEMS_2_KEY,
     INVENTORY_PAGE_5_ITEMS_2_ACTION,
     INVENTORY_PAGE_5_ITEMS_2_OPENS_PAGE,
     INVENTORY_PAGE_5_ITEMS_2_OPENS,
     {INVENTORY_PAGE_5_ITEMS_2_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_5_ITEMS_2_UNK_18_0}},
    {INVENTORY_PAGE_5_ITEMS_3_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_9_items[4] = {
    {0,
     INVENTORY_PAGE_9_ITEMS_0_ACTION,
     INVENTORY_PAGE_9_ITEMS_0_OPENS_PAGE,
     INVENTORY_PAGE_9_ITEMS_0_OPENS,
     {INVENTORY_PAGE_9_ITEMS_0_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_9_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_9_ITEMS_1_KEY,
     INVENTORY_PAGE_9_ITEMS_1_ACTION,
     INVENTORY_PAGE_9_ITEMS_1_OPENS_PAGE,
     INVENTORY_PAGE_9_ITEMS_1_OPENS,
     {INVENTORY_PAGE_9_ITEMS_1_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_9_ITEMS_1_UNK_18_0}},
    {INVENTORY_PAGE_9_ITEMS_2_KEY,
     INVENTORY_PAGE_9_ITEMS_2_ACTION,
     INVENTORY_PAGE_9_ITEMS_2_OPENS_PAGE,
     INVENTORY_PAGE_9_ITEMS_2_OPENS,
     {INVENTORY_PAGE_9_ITEMS_2_INPUT_KIND},
     inventory_cards_handler,
     {INVENTORY_PAGE_9_ITEMS_2_UNK_18_0}},
    {INVENTORY_PAGE_9_ITEMS_3_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_6_items[2] = {
    {0,
     INVENTORY_PAGE_6_ITEMS_0_ACTION,
     0,
     0,
     {INVENTORY_PAGE_6_ITEMS_0_INPUT_KIND},
     inventory_maps_handler,
     {INVENTORY_PAGE_6_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_6_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem inventory_page_7_items[2] = {
    {0,
     INVENTORY_PAGE_7_ITEMS_0_ACTION,
     0,
     0,
     {INVENTORY_PAGE_7_ITEMS_0_INPUT_KIND},
     inventory_empty_handler,
     {INVENTORY_PAGE_7_ITEMS_0_UNK_18_0}},
    {INVENTORY_PAGE_7_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage inventory_pages[12] = {
#include "menu/menu_request/inventory_pages.inc"
};

unsigned char unread_429128[4] = {
#include "menu/menu_request/unread_429128.inc"
};

MenuItem load_page_0_items[21] = {
    {0,
     LOAD_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_0_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_0_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_1_KEY,
     LOAD_PAGE_0_ITEMS_1_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_1_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_1_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_2_KEY,
     LOAD_PAGE_0_ITEMS_2_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_2_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_2_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_3_KEY,
     LOAD_PAGE_0_ITEMS_3_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_3_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_3_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_4_KEY,
     LOAD_PAGE_0_ITEMS_4_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_4_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_4_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_5_KEY,
     LOAD_PAGE_0_ITEMS_5_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_5_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_5_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_6_KEY,
     LOAD_PAGE_0_ITEMS_6_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_6_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_6_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_7_KEY,
     LOAD_PAGE_0_ITEMS_7_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_7_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_7_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_8_KEY,
     LOAD_PAGE_0_ITEMS_8_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_8_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_8_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_9_KEY,
     LOAD_PAGE_0_ITEMS_9_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_9_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_9_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_10_KEY,
     LOAD_PAGE_0_ITEMS_10_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_10_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_10_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_11_KEY,
     LOAD_PAGE_0_ITEMS_11_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_11_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_11_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_12_KEY,
     LOAD_PAGE_0_ITEMS_12_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_12_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_12_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_13_KEY,
     LOAD_PAGE_0_ITEMS_13_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_13_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_13_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_14_KEY,
     LOAD_PAGE_0_ITEMS_14_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_14_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_14_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_15_KEY,
     LOAD_PAGE_0_ITEMS_15_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_15_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_15_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_16_KEY,
     LOAD_PAGE_0_ITEMS_16_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_16_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_16_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_17_KEY,
     LOAD_PAGE_0_ITEMS_17_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_17_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_17_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_18_KEY,
     LOAD_PAGE_0_ITEMS_18_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_18_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_18_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_19_KEY,
     LOAD_PAGE_0_ITEMS_19_ACTION,
     0,
     0,
     {LOAD_PAGE_0_ITEMS_19_INPUT_KIND},
     load_list_handler,
     {LOAD_PAGE_0_ITEMS_19_UNK_18_0}},
    {LOAD_PAGE_0_ITEMS_20_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage load_pages[2] = {
#include "menu/menu_request/load_pages.inc"
};

unsigned char unread_4293ac[4] = {
#include "menu/menu_request/unread_4293ac.inc"
};

MenuItem save_page_0_items[21] = {
    {0,
     SAVE_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_0_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_0_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_1_KEY,
     SAVE_PAGE_0_ITEMS_1_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_1_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_1_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_2_KEY,
     SAVE_PAGE_0_ITEMS_2_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_2_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_2_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_3_KEY,
     SAVE_PAGE_0_ITEMS_3_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_3_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_3_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_4_KEY,
     SAVE_PAGE_0_ITEMS_4_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_4_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_4_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_5_KEY,
     SAVE_PAGE_0_ITEMS_5_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_5_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_5_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_6_KEY,
     SAVE_PAGE_0_ITEMS_6_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_6_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_6_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_7_KEY,
     SAVE_PAGE_0_ITEMS_7_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_7_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_7_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_8_KEY,
     SAVE_PAGE_0_ITEMS_8_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_8_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_8_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_9_KEY,
     SAVE_PAGE_0_ITEMS_9_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_9_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_9_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_10_KEY,
     SAVE_PAGE_0_ITEMS_10_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_10_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_10_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_11_KEY,
     SAVE_PAGE_0_ITEMS_11_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_11_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_11_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_12_KEY,
     SAVE_PAGE_0_ITEMS_12_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_12_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_12_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_13_KEY,
     SAVE_PAGE_0_ITEMS_13_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_13_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_13_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_14_KEY,
     SAVE_PAGE_0_ITEMS_14_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_14_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_14_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_15_KEY,
     SAVE_PAGE_0_ITEMS_15_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_15_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_15_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_16_KEY,
     SAVE_PAGE_0_ITEMS_16_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_16_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_16_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_17_KEY,
     SAVE_PAGE_0_ITEMS_17_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_17_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_17_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_18_KEY,
     SAVE_PAGE_0_ITEMS_18_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_18_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_18_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_19_KEY,
     SAVE_PAGE_0_ITEMS_19_ACTION,
     0,
     0,
     {SAVE_PAGE_0_ITEMS_19_INPUT_KIND},
     save_list_handler,
     {SAVE_PAGE_0_ITEMS_19_UNK_18_0}},
    {SAVE_PAGE_0_ITEMS_20_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage save_pages[2] = {
#include "menu/menu_request/save_pages.inc"
};

unsigned char unread_42962c[4] = {
#include "menu/menu_request/unread_42962c.inc"
};

MenuItem options_page_0_items[7] = {
    {0,
     OPTIONS_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_0_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_1_KEY,
     OPTIONS_PAGE_0_ITEMS_1_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_1_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_2_KEY,
     OPTIONS_PAGE_0_ITEMS_2_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_2_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_3_KEY,
     OPTIONS_PAGE_0_ITEMS_3_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_3_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_4_KEY,
     OPTIONS_PAGE_0_ITEMS_4_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_4_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_5_KEY,
     OPTIONS_PAGE_0_ITEMS_5_ACTION,
     0,
     0,
     {OPTIONS_PAGE_0_ITEMS_5_INPUT_KIND},
     options_top_handler,
     {OPTIONS_PAGE_0_ITEMS_5_UNK_18_0}},
    {OPTIONS_PAGE_0_ITEMS_6_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_1_items[8] = {
    {0,
     OPTIONS_PAGE_1_ITEMS_0_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_1_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_1_ITEMS_0_INPUT_HIGH,
      OPTIONS_PAGE_1_ITEMS_0_INPUT_WRAP},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_1_KEY,
     OPTIONS_PAGE_1_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_1_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_1_ITEMS_1_INPUT_HIGH,
      OPTIONS_PAGE_1_ITEMS_1_INPUT_WRAP},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_2_KEY,
     OPTIONS_PAGE_1_ITEMS_2_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_1_ITEMS_2_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_1_ITEMS_2_INPUT_HIGH,
      OPTIONS_PAGE_1_ITEMS_2_INPUT_WRAP},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_3_KEY,
     OPTIONS_PAGE_1_ITEMS_3_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_1_ITEMS_3_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_1_ITEMS_3_INPUT_HIGH,
      OPTIONS_PAGE_1_ITEMS_3_INPUT_WRAP},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_4_KEY,
     OPTIONS_PAGE_1_ITEMS_4_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_1_ITEMS_4_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_1_ITEMS_4_INPUT_HIGH,
      OPTIONS_PAGE_1_ITEMS_4_INPUT_WRAP},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_5_KEY,
     OPTIONS_PAGE_1_ITEMS_5_ACTION,
     0,
     0,
     {OPTIONS_PAGE_1_ITEMS_5_INPUT_KIND},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_5_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_6_KEY,
     OPTIONS_PAGE_1_ITEMS_6_ACTION,
     0,
     0,
     {OPTIONS_PAGE_1_ITEMS_6_INPUT_KIND},
     options_language_handler,
     {OPTIONS_PAGE_1_ITEMS_6_UNK_18_0}},
    {OPTIONS_PAGE_1_ITEMS_7_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_2_items[7] = {
    {0,
     OPTIONS_PAGE_2_ITEMS_0_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_2_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_2_ITEMS_0_INPUT_HIGH},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_1_KEY,
     OPTIONS_PAGE_2_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_2_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_2_ITEMS_1_INPUT_HIGH},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_2_KEY,
     OPTIONS_PAGE_2_ITEMS_2_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_2_ITEMS_2_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_2_ITEMS_2_INPUT_HIGH},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_3_KEY,
     OPTIONS_PAGE_2_ITEMS_3_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_2_ITEMS_3_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_2_ITEMS_3_INPUT_HIGH,
      OPTIONS_PAGE_2_ITEMS_3_INPUT_WRAP},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_4_KEY,
     OPTIONS_PAGE_2_ITEMS_4_ACTION,
     0,
     0,
     {OPTIONS_PAGE_2_ITEMS_4_INPUT_KIND},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_5_KEY,
     OPTIONS_PAGE_2_ITEMS_5_ACTION,
     0,
     0,
     {OPTIONS_PAGE_2_ITEMS_5_INPUT_KIND},
     options_sound_handler,
     {OPTIONS_PAGE_2_ITEMS_5_UNK_18_0}},
    {OPTIONS_PAGE_2_ITEMS_6_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_3_items[7] = {
    {0,
     OPTIONS_PAGE_3_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_3_ITEMS_0_INPUT_KIND,
      OPTIONS_PAGE_3_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_3_ITEMS_0_INPUT_HIGH,
      OPTIONS_PAGE_3_ITEMS_0_INPUT_WRAP},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_1_KEY,
     OPTIONS_PAGE_3_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_3_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_3_ITEMS_1_INPUT_HIGH,
      OPTIONS_PAGE_3_ITEMS_1_INPUT_WRAP},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_2_KEY,
     OPTIONS_PAGE_3_ITEMS_2_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_3_ITEMS_2_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_3_ITEMS_2_INPUT_HIGH,
      OPTIONS_PAGE_3_ITEMS_2_INPUT_WRAP},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_3_KEY,
     OPTIONS_PAGE_3_ITEMS_3_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_3_ITEMS_3_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_3_ITEMS_3_INPUT_HIGH,
      OPTIONS_PAGE_3_ITEMS_3_INPUT_WRAP},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_4_KEY,
     OPTIONS_PAGE_3_ITEMS_4_ACTION,
     0,
     0,
     {OPTIONS_PAGE_3_ITEMS_4_INPUT_KIND},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_5_KEY,
     OPTIONS_PAGE_3_ITEMS_5_ACTION,
     0,
     0,
     {OPTIONS_PAGE_3_ITEMS_5_INPUT_KIND},
     options_controls_handler,
     {OPTIONS_PAGE_3_ITEMS_5_UNK_18_0}},
    {OPTIONS_PAGE_3_ITEMS_6_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_4_items[5] = {
    {0,
     OPTIONS_PAGE_4_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_4_ITEMS_0_INPUT_KIND,
      OPTIONS_PAGE_4_ITEMS_0_INPUT_ALTERNATE},
     options_screen_page_handler,
     {OPTIONS_PAGE_4_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_4_ITEMS_1_KEY,
     OPTIONS_PAGE_4_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_4_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_4_ITEMS_1_INPUT_HIGH,
      OPTIONS_PAGE_4_ITEMS_1_INPUT_WRAP},
     options_screen_page_handler,
     {OPTIONS_PAGE_4_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_4_ITEMS_2_KEY,
     OPTIONS_PAGE_4_ITEMS_2_ACTION,
     0,
     0,
     {OPTIONS_PAGE_4_ITEMS_2_INPUT_KIND},
     options_screen_page_handler,
     {OPTIONS_PAGE_4_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_4_ITEMS_3_KEY,
     OPTIONS_PAGE_4_ITEMS_3_ACTION,
     0,
     0,
     {OPTIONS_PAGE_4_ITEMS_3_INPUT_KIND},
     options_screen_page_handler,
     {OPTIONS_PAGE_4_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_4_ITEMS_4_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_6_items[3] = {
    {0,
     OPTIONS_PAGE_6_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_6_ITEMS_0_INPUT_KIND,
      OPTIONS_PAGE_6_ITEMS_0_INPUT_ALTERNATE},
     options_screen_page_handler,
     {OPTIONS_PAGE_6_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_6_ITEMS_1_KEY,
     OPTIONS_PAGE_6_ITEMS_1_ACTION,
     0,
     0,
     {OPTIONS_PAGE_6_ITEMS_1_INPUT_KIND},
     options_screen_page_handler,
     {OPTIONS_PAGE_6_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_6_ITEMS_2_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_5_items[2] = {
    {OPTIONS_PAGE_5_ITEMS_0_KEY,
     OPTIONS_PAGE_5_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_5_ITEMS_0_INPUT_KIND},
     options_text_handler,
     {OPTIONS_PAGE_5_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_5_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_7_items[12] = {
    {0,
     OPTIONS_PAGE_7_ITEMS_0_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_0_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_0_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_1_KEY,
     OPTIONS_PAGE_7_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_1_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_1_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_2_KEY,
     OPTIONS_PAGE_7_ITEMS_2_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_2_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_2_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_2_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_3_KEY,
     OPTIONS_PAGE_7_ITEMS_3_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_3_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_3_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_3_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_4_KEY,
     OPTIONS_PAGE_7_ITEMS_4_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_4_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_4_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_4_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_5_KEY,
     OPTIONS_PAGE_7_ITEMS_5_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_5_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_5_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_5_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_5_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_6_KEY,
     OPTIONS_PAGE_7_ITEMS_6_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_6_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_6_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_6_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_6_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_7_KEY,
     OPTIONS_PAGE_7_ITEMS_7_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_7_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_7_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_7_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_7_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_8_KEY,
     OPTIONS_PAGE_7_ITEMS_8_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_8_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_8_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_8_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_8_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_9_KEY,
     OPTIONS_PAGE_7_ITEMS_9_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_7_ITEMS_9_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_7_ITEMS_9_INPUT_HIGH,
      OPTIONS_PAGE_7_ITEMS_9_INPUT_WRAP},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_9_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_10_KEY,
     OPTIONS_PAGE_7_ITEMS_10_ACTION,
     0,
     0,
     {OPTIONS_PAGE_7_ITEMS_10_INPUT_KIND},
     options_controller_handler,
     {OPTIONS_PAGE_7_ITEMS_10_UNK_18_0}},
    {OPTIONS_PAGE_7_ITEMS_11_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_8_items[2] = {
    {0,
     OPTIONS_PAGE_8_ITEMS_0_ACTION,
     0,
     0,
     {OPTIONS_PAGE_8_ITEMS_0_INPUT_KIND},
     options_banner_handler,
     {OPTIONS_PAGE_8_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_8_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem options_page_9_items[6] = {
    {0,
     OPTIONS_PAGE_9_ITEMS_0_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_9_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_9_ITEMS_0_INPUT_HIGH},
     options_gauges_handler,
     {OPTIONS_PAGE_9_ITEMS_0_UNK_18_0}},
    {OPTIONS_PAGE_9_ITEMS_1_KEY,
     OPTIONS_PAGE_9_ITEMS_1_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_9_ITEMS_1_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_9_ITEMS_1_INPUT_HIGH},
     options_gauges_handler,
     {OPTIONS_PAGE_9_ITEMS_1_UNK_18_0}},
    {OPTIONS_PAGE_9_ITEMS_2_KEY,
     OPTIONS_PAGE_9_ITEMS_2_ACTION,
     0,
     0,
     {0,
      OPTIONS_PAGE_9_ITEMS_2_INPUT_ALTERNATE,
      {0, 0},
      0,
      OPTIONS_PAGE_9_ITEMS_2_INPUT_HIGH},
     options_gauges_handler,
     {OPTIONS_PAGE_9_ITEMS_2_UNK_18_0}},
    {OPTIONS_PAGE_9_ITEMS_3_KEY,
     OPTIONS_PAGE_9_ITEMS_3_ACTION,
     0,
     0,
     {OPTIONS_PAGE_9_ITEMS_3_INPUT_KIND},
     options_gauges_handler,
     {OPTIONS_PAGE_9_ITEMS_3_UNK_18_0}},
    {OPTIONS_PAGE_9_ITEMS_4_KEY,
     OPTIONS_PAGE_9_ITEMS_4_ACTION,
     0,
     0,
     {OPTIONS_PAGE_9_ITEMS_4_INPUT_KIND},
     options_gauges_handler,
     {OPTIONS_PAGE_9_ITEMS_4_UNK_18_0}},
    {OPTIONS_PAGE_9_ITEMS_5_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage options_pages[11] = {
#include "menu/menu_request/options_pages.inc"
};

unsigned char unread_429df4[4] = {
#include "menu/menu_request/unread_429df4.inc"
};

MenuItem launch_page_0_items[2] = {
    {LAUNCH_PAGE_0_ITEMS_0_KEY,
     LAUNCH_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {LAUNCH_PAGE_0_ITEMS_0_INPUT_KIND,
      LAUNCH_PAGE_0_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      LAUNCH_PAGE_0_ITEMS_0_INPUT_HIGH},
     code_page_handler,
     {LAUNCH_PAGE_0_ITEMS_0_UNK_18_0}},
    {LAUNCH_PAGE_0_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage launch_pages[2] = {
#include "menu/menu_request/launch_pages.inc"
};

unsigned char unread_429e60[4] = {
#include "menu/menu_request/unread_429e60.inc"
};

MenuItem shop_page_0_items[4] = {
    {0,
     SHOP_PAGE_0_ITEMS_0_ACTION,
     SHOP_PAGE_0_ITEMS_0_OPENS_PAGE,
     SHOP_PAGE_0_ITEMS_0_OPENS,
     {SHOP_PAGE_0_ITEMS_0_INPUT_KIND},
     shop_tabs_handler,
     {SHOP_PAGE_0_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_0_ITEMS_1_KEY,
     SHOP_PAGE_0_ITEMS_1_ACTION,
     SHOP_PAGE_0_ITEMS_1_OPENS_PAGE,
     SHOP_PAGE_0_ITEMS_1_OPENS,
     {SHOP_PAGE_0_ITEMS_1_INPUT_KIND},
     shop_tabs_handler,
     {SHOP_PAGE_0_ITEMS_1_UNK_18_0}},
    {SHOP_PAGE_0_ITEMS_2_KEY,
     SHOP_PAGE_0_ITEMS_2_ACTION,
     SHOP_PAGE_0_ITEMS_2_OPENS_PAGE,
     SHOP_PAGE_0_ITEMS_2_OPENS,
     {SHOP_PAGE_0_ITEMS_2_INPUT_KIND},
     shop_tabs_handler,
     {SHOP_PAGE_0_ITEMS_2_UNK_18_0}},
    {SHOP_PAGE_0_ITEMS_3_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem shop_page_2_items[4] = {
    {0,
     SHOP_PAGE_2_ITEMS_0_ACTION,
     SHOP_PAGE_2_ITEMS_0_OPENS_PAGE,
     SHOP_PAGE_2_ITEMS_0_OPENS,
     {SHOP_PAGE_2_ITEMS_0_INPUT_KIND, 0, {SHOP_PAGE_2_ITEMS_0_INPUT_UNK_2_0}},
     shop_tabs_handler,
     {SHOP_PAGE_2_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_2_ITEMS_1_KEY,
     SHOP_PAGE_2_ITEMS_1_ACTION,
     SHOP_PAGE_2_ITEMS_1_OPENS_PAGE,
     SHOP_PAGE_2_ITEMS_1_OPENS,
     {SHOP_PAGE_2_ITEMS_1_INPUT_KIND},
     shop_tabs_handler,
     {SHOP_PAGE_2_ITEMS_1_UNK_18_0}},
    {SHOP_PAGE_2_ITEMS_2_KEY,
     SHOP_PAGE_2_ITEMS_2_ACTION,
     SHOP_PAGE_2_ITEMS_2_OPENS_PAGE,
     SHOP_PAGE_2_ITEMS_2_OPENS,
     {SHOP_PAGE_2_ITEMS_2_INPUT_KIND},
     shop_tabs_handler,
     {SHOP_PAGE_2_ITEMS_2_UNK_18_0}},
    {SHOP_PAGE_2_ITEMS_3_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem shop_page_5_items[2] = {
    {SHOP_PAGE_5_ITEMS_0_KEY,
     SHOP_PAGE_5_ITEMS_0_ACTION,
     0,
     0,
     {0,
      SHOP_PAGE_5_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      SHOP_PAGE_5_ITEMS_0_INPUT_HIGH},
     shop_buy_handler,
     {SHOP_PAGE_5_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_5_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem shop_page_6_items[2] = {
    {SHOP_PAGE_6_ITEMS_0_KEY,
     SHOP_PAGE_6_ITEMS_0_ACTION,
     0,
     0,
     {0,
      SHOP_PAGE_6_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      SHOP_PAGE_6_ITEMS_0_INPUT_HIGH},
     shop_upgrade_handler,
     {SHOP_PAGE_6_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_6_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem shop_page_7_items[2] = {
    {0,
     SHOP_PAGE_7_ITEMS_0_ACTION,
     0,
     0,
     {SHOP_PAGE_7_ITEMS_0_INPUT_KIND},
     shop_prompt_handler,
     {SHOP_PAGE_7_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_7_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuItem shop_page_4_items[2] = {
    {SHOP_PAGE_4_ITEMS_0_KEY,
     SHOP_PAGE_4_ITEMS_0_ACTION,
     0,
     0,
     {SHOP_PAGE_4_ITEMS_0_INPUT_KIND},
     shop_rewards_handler,
     {SHOP_PAGE_4_ITEMS_0_UNK_18_0}},
    {SHOP_PAGE_4_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage shop_pages[9] = {
#include "menu/menu_request/shop_pages.inc"
};

ShopRemark shop_remarks_initial[SHOP_REMARKS] = {
#include "menu/menu_request/shop_remarks_initial.inc"
};

unsigned char unread_42a150[4] = {
#include "menu/menu_request/unread_42a150.inc"
};

MenuItem viewer_page_0_items[2] = {
    {VIEWER_PAGE_0_ITEMS_0_KEY,
     VIEWER_PAGE_0_ITEMS_0_ACTION,
     0,
     0,
     {0,
      VIEWER_PAGE_0_ITEMS_0_INPUT_ALTERNATE,
      {0, 0},
      0,
      VIEWER_PAGE_0_ITEMS_0_INPUT_HIGH},
     viewer_page_handler,
     {VIEWER_PAGE_0_ITEMS_0_UNK_18_0}},
    {VIEWER_PAGE_0_ITEMS_1_KEY, 0, 0, 0, {0}, 0, {0}},
};

MenuPage viewer_pages[2] = {
#include "menu/menu_request/viewer_pages.inc"
};

MenuPage *menu_request_pages[MENU_REQUESTS] = {
    choice_pages,    inventory_pages, load_pages,      options_pages,
    inventory_pages, save_pages,      launch_pages,    shop_pages,
    viewer_pages,    inventory_pages, inventory_pages, options_pages,
};

// four bytes for each request
unsigned char *unread_42a2b0[MENU_REQUESTS] = {
    unread_4289dc, unread_428ab0, unread_429128, unread_42962c,
    unread_428ab0, unread_4293ac, unread_429df4, unread_429e60,
    unread_42a150, unread_428ab0, unread_428ab0, unread_42962c,
};

// PLAY_IMAGES_FILE and PLAY_IMAGES_BANK (ui/image_bank.h). neither is read
unsigned short unread_play_images[2] = {
#include "menu/menu_request/unread_play_images.inc"
};

// initial tab and list for MENU_REQUEST_INVENTORY
unsigned char kept_tab = MENU_TAB_EQUIP;
unsigned char kept_tab_list = 0;

unsigned char kept_equip_list = EQUIP_WEAPONS;

int code_menu_drawn = 0;

unsigned short unread_bcdf64 = 0;
unsigned short unread_bcdf68 = 0;

unsigned char unread_da2a60;

unsigned short inventory_usable_kept_id;
unsigned char inventory_usable_kept_row;
unsigned char choice_offer_modes[MENU_CHOICES];
unsigned char shop_tokens_rewarded;
unsigned short code_menu_request_value;
LaunchData launch_data_sent;
unsigned char choice_second_opening;

unsigned char cllct_count_limit; // ITEM_CLLCT's. nothing reads it

unsigned char choice_second_rows[3];
unsigned short inventory_described_kept_id;
int menu_task_request;
unsigned char inventory_cards_kept_list;
unsigned char inventory_described_kept_row;

unsigned short unread_da3ee8;

unsigned char shop_cllct_taken;
unsigned char code_menu_mode;

// the unk_1 of each choice on offer
unsigned char unread_da4768[MENU_CHOICES];

unsigned char code_menu_games_offered[CODE_MENU_GAMES];
unsigned char unread_da4800[MENU_CHOICES];
int options_transition_ask;
unsigned char item_uses_unfinished;
int menu_from_stage;
unsigned char choice_second_opening_before;
unsigned char shop_tokens_rewarded_seen;

void menu_levels_reset(void)
{
    menu_levels.current = 0;
    menu_levels.stepping = 0;
    menu_levels.phase = 0;
    for (int i = 0; i < MENU_LEVELS; i++) {
        menu_levels.levels[i].page = 0;
        menu_levels.levels[i].item = 0;
        menu_levels.levels[i].item_before = 0;
        menu_levels.levels[i].row = 0;
        menu_levels.levels[i].row_before = 0;
        menu_levels.levels[i].page_value = 0;
        menu_levels.levels[i].page_value_before = 0;
        menu_levels.levels[i].first_row = 0;
        menu_levels.levels[i].back_item = 0;
        menu_levels.levels[i].restore_item = 0;
        menu_levels.levels[i].wait = 0;
        menu_levels.levels[i].flags = 0;
        menu_levels.levels[i].confirm_pending = 0;
        menu_levels.levels[i].back = 0;
        menu_levels.levels[i].description_scroll = 0.0F;
        menu_levels.levels[i].description_scroll_before = 0.0F;
    }
    inventory_usable_kept_id = ITEM_NONE;
    inventory_described_kept_id = ITEM_NONE;
    unread_da3ee8 = 0xffff;
    kept_tab = MENU_TAB_EQUIP;
    kept_tab_list = 0;
    kept_equip_list = EQUIP_WEAPONS;
    inventory_usable_kept_row = 0;
    inventory_cards_kept_list = CARDS_ITEMS;
    inventory_described_kept_row = 0;
    unread_da2a60 = 0;
    menu_task_request = -1;
    menu_levels_not_kept = 0;
    cllct_count_limit = item_count_limit(ITEM_CLLCT);
}

void menu_task_start(int function, int task)
{
    menu_task_request = function;
    menu_done = 0;
    task_start(task, menu_tasks[function]);
}

// run the request whose index this task's entry has in menu_tasks
void menu_task(void)
{
    menu_run(menu_task_request);
    task_end_current_inline();
}

void menu_run(int request)
{
    menu_task_request = request;
    menu_from_stage = 0;
    if (request == MENU_REQUEST_MAP_ITEM ||
        request == MENU_REQUEST_DESCRIBED_ITEM) {
        menu_from_stage = 1;
    }
    menu_request_start(request);
    MenuPage *pages = menu_request_pages[request];
    int running = 1;
    int choice; // unset where the first page or item isn't found
    do {
        task_leave(1);
        for (int i = 0; menu_levels.current >= i; i++) {
            MenuLevel *level = &menu_levels.levels[i];
            menu_levels.stepping = i;
            MenuPage *page = menu_page_find(level->page, pages);
            if (!page) {
                running = 0;
                break;
            }
            level->page_entry = page;
            menu_cursor_step(level);
            MenuItem *item = menu_item_find(level->item, page->items);
            if (!item) {
                running = 0;
                break;
            }
            level->item_entry = item;
            menu_command_take(level);
            if (item->handler) {
                choice = item->handler(level);
                if (choice != MENU_NEXT_MODE_NONE) {
                    running = 0;
                    break;
                }
            }
        }
        if (menu_levels.phase == MENU_PHASE_ENTER ||
            menu_levels.phase == MENU_PHASE_LEAVE) {
            if ((request == MENU_REQUEST_INVENTORY ||
                 request == MENU_REQUEST_INVENTORY_CARDS ||
                 request == MENU_REQUEST_DESCRIBED_ITEM ||
                 request == MENU_REQUEST_MAP_ITEM) &&
                menu_levels.phase == MENU_PHASE_LEAVE) {
                bank_sound_start(INVENTORY_SOUND, SOUND_NO_UNIT);
            }
            menu_levels.phase = MENU_PHASE_RUN;
        }
    } while (running);
    menu_request_finish(request, choice);
}

void menu_request_start(int request)
{
    menu_done = 0;
    for (int i = 0; i < PADS; i++) {
        pads[i].repeat.delay = PAD_REPEAT_DELAY;
        pads[i].repeat.period = PAD_REPEAT_PERIOD;
    }
    menu_levels.current = 0;
    menu_levels.stepping = 0;
    menu_levels.list_last = 0;
    for (int i = 0; i < MENU_LEVELS; i++) {
        menu_levels.levels[i].page = 0;
        menu_levels.levels[i].item = 0;
        menu_levels.levels[i].item_before = 0;
        menu_levels.levels[i].row = 0;
        menu_levels.levels[i].row_before = 0;
        menu_levels.levels[i].page_value = 0;
        menu_levels.levels[i].page_value_before = 0;
        menu_levels.levels[i].state = 0;
        menu_levels.levels[i].state_before = 0;
        menu_levels.levels[i].first_row = 0;
        menu_levels.levels[i].flags = 0;
        menu_levels.levels[i].wait = 0;
        menu_levels.levels[i].next_mode = MENU_NEXT_MODE_NONE;
        menu_levels.levels[i].back = 0;
        menu_levels.levels[i].confirm_pending = 0;
        menu_levels.levels[i].opened = 0;
        menu_levels.levels[i].description_scroll = 0.0F;
        menu_levels.levels[i].description_scroll_before = 0.0F;
    }
    if (menu_levels.levels[0].restore_item) {
        menu_levels.levels[0].restore_item = 0;
        if (menu_task_request == MENU_REQUEST_CHOICES) {
            menu_levels.levels[0].item = menu_levels.levels[0].back_item;
        }
    }
    switch (request) {
    case MENU_REQUEST_CHOICES:
        menu_choices_offer();
        break;
    case MENU_REQUEST_LOAD:
    case MENU_REQUEST_SAVE:
        save_list_open(request);
        break;
    case MENU_REQUEST_OPTIONS:
        options_edit_begin();
        break;
    case MENU_REQUEST_OPTIONS_EMBLEM:
        options_edit_begin();
        menu_levels.levels[0].page = OPTIONS_PAGE_LANGUAGE;
        menu_levels.levels[0].item = EMBLEM_ROW;
        break;
    case MENU_REQUEST_INVENTORY:
    case MENU_REQUEST_INVENTORY_CARDS:
    case MENU_REQUEST_DESCRIBED_ITEM:
    case MENU_REQUEST_MAP_ITEM:
        inventory_open(request);
        break;
    case MENU_REQUEST_SHOP:
        shop_open();
        break;
    case MENU_REQUEST_LAUNCH:
        code_menu_open();
        break;
    case MENU_REQUEST_VIEWER:
        menu_levels.phase = MENU_PHASE_ENTER;
        menu_levels.levels[0].wait = 1;
        menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
        menu_levels.levels[0].opened = 1;
        menu_levels.levels[0].page = 0;
        viewer_grid_reset();
        break;
    }
}

void menu_choices_offer(void)
{
    choice_second_opening = 0;
    choice_second_opening_before = 0;
    int count = 0;
    for (int i = 0; i < MENU_CHOICES; i++) {
        int offered = 0;
        switch (menu_choices[i].kind) {
        case CHOICE_ALWAYS:
            offered = 1;
            break;
        case CHOICE_VIEWER_UNLOCKED:
            if (system_save.viewer_unlocked) {
                offered = 1;
            }
            break;
        case CHOICE_CODE_GAME_UNLOCKED:
            if (system_save.title_launch_unlocked ||
                system_save.code_game_1_unlocked ||
                system_save.code_game_2_offered) {
                offered = 1;
            }
            break;
        }
        if (offered) {
            choice_offer_modes[count] = menu_choices[i].mode;
            unread_da4768[count] = menu_choices[i].unk_1;
            unread_da4800[count] = menu_choices[i].unk_2;
            count++;
        }
    }
    choice_offer_count = count;
    menu_levels.list_last = choice_offer_count - 1;
    choice_second_count = 2;
    choice_second_rows[0] = 0;
    choice_second_rows[1] = 1;
    if (system_save.story_reached > 0 || system_save.difficulty_3_offered) {
        choice_second_rows[2] = 2;
        choice_second_count = 3;
    }
}

#define SAVE_KIND_FAILED 0xfd
#define SAVE_KIND_EMPTY 0xff

// read every slot into its summary, and start the cursor at the slot in play
// for a save, or at the first one in use for a load
void save_list_open(int request)
{
    screen_tint_start(0, SCREEN_TINT_BLACK, FADE_IN_STEPS, 255, 0, 0);
    screen_tint_fade_to(0, FADE_IN_STEPS, 0);
    screen_tints_blend_mode = BLEND_MODE_ALPHA;
    saves_made = 0;
    last_saved_slot = SAVE_SLOT_NONE;
    menu_levels.phase = MENU_PHASE_ENTER;
    menu_levels.levels[0].wait = 1;
    menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
    for (int i = 0; i < SAVE_SUMMARIES; i++) {
        SaveSummary *summary = &save_summaries[i];
        summary->play_time = 0;
        summary->money = 0;
        summary->health_max = 0;
        summary->health = 0;
        summary->points_max = 0;
        summary->points = 0;
        summary->kind = SAVE_KIND_EMPTY;
        summary->variant = 0xff;
        summary->story_chapter = 0;
        // @hack redundant: the next loop replaces this state before use
        summary->state = SAVE_SUMMARY_EMPTY;
        summary->slot_2_item = ITEM_NONE;
        summary->score = 0;
        summary->difficulty = 1;
        summary->tournament = 0;
        summary->whole_game_ranked = 0;
        summary->unk_20 = 0;
        summary->unk_21 = 1;
        memset(summary->name, 0, sizeof(summary->name));
        memset(summary->title, 0, sizeof(summary->title));
    }
    for (int i = 0; i < SAVE_SUMMARIES; i++) {
        // @hack redundant: a file name nothing reads
        char name[16];
        sprintf(name, OTHER_TITLE_SAVE_FILE_NAME_FORMAT_TEXT, i);
        // @hack link: __declspec(align(4)) on the int result keeps save_read's
        // arguments on the stack. an int needs no explicit alignment
        __declspec(align(4)) int result =
            save_read(SAVE_FILE_GAME, save_slots.entries[i].name,
                      &saved_game_copy, save_entry_size, 0, 0, 0);
        unsigned char state;
        if (result != SAVE_NOT_FOUND) {
            state = result == SAVE_OK ? SAVE_SUMMARY_USED : SAVE_SUMMARY_FAILED;
        } else {
            state = SAVE_SUMMARY_EMPTY;
        }
        save_summaries[i].state = state;
        if (state == SAVE_SUMMARY_USED) {
            save_summary_fill(&saved_game_copy, &save_summaries[i], i);
        } else if (state == SAVE_SUMMARY_FAILED) {
            save_summaries[i].kind = SAVE_KIND_FAILED;
        } else {
            // @hack redundant: the first loop already set SAVE_KIND_EMPTY
            save_summaries[i].kind = SAVE_KIND_EMPTY;
        }
    }
    save_summaries_mark();
    if (request == MENU_REQUEST_SAVE) {
        // the save page ends at item 19, so a slot from 20 to 29 would end the
        // request at its first step with choice unset. nothing runs this
        // request
        if (saved_game.save_slot < SAVE_SUMMARIES) {
            menu_levels.levels[0].item = saved_game.save_slot;
        }
    } else {
        for (int i = 0; i < SAVE_SUMMARIES; i++) {
            if (save_summaries[i].state == SAVE_SUMMARY_USED) {
                menu_levels.levels[0].item = i;
                break;
            }
        }
    }
}

// the pages that hold the cursor on MENU_TAB_CARDS and on one of its lists.
// each has the kind MENU_BINDING_NONE
#define INVENTORY_PAGE_TABS_HELD 0xe
#define INVENTORY_PAGE_CARDS_HELD 0xf // MENU_REQUEST_INVENTORY_CARDS's
#define INVENTORY_PAGE_DESCRIBED_HELD 0x10 // MENU_REQUEST_DESCRIBED_ITEM's

// @hack spelling: each arm orders its stores differently. one helper could
// replace the separate sequences
void inventory_open(int request)
{
    inventory_lists_clear();
    inventory_lists_build();
    inventory_nin_up_count = 0;
    item_uses_unfinished = 0;
    if (request == MENU_REQUEST_DESCRIBED_ITEM) {
        description_key_take();
        menu_levels.current = 0;
        menu_levels.levels[0].page = INVENTORY_PAGE_TABS;
        menu_levels.levels[0].item = MENU_TAB_CARDS;
        menu_levels.levels[0].item_before = MENU_TAB_CARDS;
        menu_levels.levels[0].row = 0;
        menu_levels.levels[0].row_before = 0;
        menu_levels.levels[0].page_value = 0;
        menu_levels.levels[0].page_value_before = 0;
        menu_levels.levels[0].wait = 1;
        menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
        menu_levels.levels[0].opened = 1;
        if (inventory_described_count) {
            menu_levels.current = 1;
            menu_levels.levels[0].page = INVENTORY_PAGE_TABS_HELD;
            unsigned char row = 0;
            int found = inventory_described_scroll_to_id(menu_request_value);
            if (found != -1) {
                row = found;
            }
            menu_levels.levels[1].page = INVENTORY_PAGE_DESCRIBED_HELD;
            menu_levels.levels[1].item = 0;
            menu_levels.levels[1].item_before = 0;
            menu_levels.levels[1].row = row;
            menu_levels.levels[1].row_before = row;
            menu_levels.levels[1].page_value = 0;
            menu_levels.levels[1].page_value_before = 0;
            menu_levels.levels[1].wait = 1;
            menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[1].opened = 1;
            menu_levels.levels[1].state = INVENTORY_DESCRIBED;
        }
    } else if (request == MENU_REQUEST_INVENTORY) {
        unsigned char page;
        unsigned char row;
        unsigned char page_opens = 1;
        if (kept_tab >= INVENTORY_TABS) {
            kept_tab = MENU_TAB_EQUIP;
            kept_tab_list = 0;
        }
        switch (kept_tab) {
        case MENU_TAB_EQUIP:
            page = INVENTORY_PAGE_EQUIP;
            row = inventory_equip_cursor_to_ready(kept_tab_list);
            break;
        case MENU_TAB_NINPO:
            page = INVENTORY_PAGE_NINPO;
            row = 0;
            if (!inventory_slot_2_count) {
                page_opens = 0;
            } else {
                row = inventory_ninpo_cursor_to_ready();
            }
            kept_tab_list = 0;
            break;
        case MENU_TAB_USABLE:
            page = INVENTORY_PAGE_USABLE;
            if (!inventory_usable_count) {
                page_opens = 0;
            }
            row = inventory_usable_cursor_restore();
            kept_tab_list = 0;
            break;
        case MENU_TAB_CARDS:
            page = INVENTORY_PAGE_CARDS;
            row = inventory_cards_cursor_restore(kept_tab_list);
            break;
        case MENU_TAB_MAPS: {
            page = INVENTORY_PAGE_MAPS;
            if (!inventory_map_count) {
                page_opens = 0;
            }
            row = 0;
            int found = inventory_maps_scroll_to_word(ITEM_WORD_NONE);
            if (found != -1) {
                row = found;
            }
            kept_tab_list = 0;
            break;
        }
        }
        if (!page_opens) {
            menu_levels.current = 0;
            menu_levels.levels[0].page = INVENTORY_PAGE_TABS;
            menu_levels.levels[0].item = kept_tab;
            menu_levels.levels[0].item_before = kept_tab;
            menu_levels.levels[0].row = 0;
            menu_levels.levels[0].row_before = 0;
            menu_levels.levels[0].page_value = 0;
            menu_levels.levels[0].page_value_before = 0;
            menu_levels.levels[0].wait = 1;
            menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[0].opened = 1;
        } else {
            menu_levels.current = 1;
            menu_levels.levels[0].item = kept_tab;
            menu_levels.levels[0].item_before = kept_tab;
            menu_levels.levels[0].page = INVENTORY_PAGE_TABS_OPEN;
            menu_levels.levels[0].row = 0;
            menu_levels.levels[0].row_before = 0;
            menu_levels.levels[0].page_value = 0;
            menu_levels.levels[0].page_value_before = 0;
            menu_levels.levels[0].wait = 1;
            menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[0].opened = 1;
            menu_levels.levels[1].item = kept_tab_list;
            menu_levels.levels[1].item_before = kept_tab_list;
            menu_levels.levels[1].page = page;
            menu_levels.levels[1].row = row;
            menu_levels.levels[1].row_before = row;
            menu_levels.levels[1].page_value = 0;
            menu_levels.levels[1].page_value_before = 0;
            menu_levels.levels[1].wait = 1;
            menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[1].opened = 1;
        }
    } else if (request == MENU_REQUEST_INVENTORY_CARDS) {
        menu_levels.levels[0].item = MENU_TAB_CARDS;
        menu_levels.levels[0].item_before = MENU_TAB_CARDS;
        menu_levels.levels[0].page = INVENTORY_PAGE_TABS_HELD;
        menu_levels.levels[1].page = INVENTORY_PAGE_CARDS_HELD;
        menu_levels.levels[1].item = CARDS_TITLE_LIST;
        menu_levels.levels[1].item_before = CARDS_TITLE_LIST;
        menu_levels.levels[1].row = 0;
        menu_levels.levels[1].row_before = 0;
        menu_levels.current = 1;
        menu_levels.levels[0].row = 0;
        menu_levels.levels[0].row_before = 0;
        menu_levels.levels[0].page_value = 0;
        menu_levels.levels[0].page_value_before = 0;
        menu_levels.levels[0].wait = 1;
        menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
        menu_levels.levels[0].opened = 1;
        menu_levels.levels[1].page_value = 0;
        menu_levels.levels[1].page_value_before = 0;
        menu_levels.levels[1].wait = 1;
        menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
        menu_levels.levels[1].opened = 1;
    } else if (request == MENU_REQUEST_MAP_ITEM) {
        menu_levels.levels[0].item = MENU_TAB_MAPS;
        menu_levels.levels[0].item_before = MENU_TAB_MAPS;
        menu_levels.current = 0;
        menu_levels.levels[0].page = INVENTORY_PAGE_TABS;
        menu_levels.levels[0].row = 0;
        menu_levels.levels[0].row_before = 0;
        menu_levels.levels[0].page_value = 0;
        menu_levels.levels[0].page_value_before = 0;
        menu_levels.levels[0].wait = 1;
        menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
        menu_levels.levels[0].opened = 1;
        if (inventory_map_count) {
            menu_levels.levels[0].page = INVENTORY_PAGE_TABS_OPEN;
            menu_levels.current = 1;
            unsigned char row = 0;
            int found = inventory_maps_scroll_to_word(menu_request_value);
            if (found != -1) {
                row = found;
            } else {
                menu_from_stage = 0;
            }
            menu_levels.levels[1].page = INVENTORY_PAGE_MAPS;
            menu_levels.levels[1].item = 0;
            menu_levels.levels[1].item_before = 0;
            menu_levels.levels[1].row = row;
            menu_levels.levels[1].row_before = row;
            menu_levels.levels[1].page_value = 0;
            menu_levels.levels[1].page_value_before = 0;
            menu_levels.levels[1].wait = 1;
            menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[1].opened = 1;
            if (found != -1) {
                inventory_maps_open_at_word(menu_request_value);
            }
        }
    }
    menu_levels.phase = MENU_PHASE_ENTER;
    bank_sound_start(INVENTORY_SOUND, SOUND_NO_UNIT);
}

void shop_open(void)
{
    menu_levels.levels[0].wait = 1;
    menu_levels.levels[0].opened = 1;
    menu_levels.levels[0].page = SHOP_PAGE_TABS;
    shop_paying = 0;
    shop_payment_total = 0;
    shop_payment_done = 0;
    shop_tokens_rewarded = saved_game.reward_tokens;
    shop_tokens_rewarded_seen = shop_tokens_rewarded;
    shop_cllct_taken = 0;
    shop_screen_reset();
    screen_tint_start(0, SCREEN_TINT_BLACK, FADE_IN_STEPS, 255, 0, 0);
    screen_tint_fade_to(0, FADE_IN_STEPS, 0);
    screen_tints_blend_mode = BLEND_MODE_ALPHA;
    shop_entries_unlock();
    shop_fill();
    for (int i = 0; i < SHOP_REMARKS; i++) {
        shop_remarks[i] = shop_remarks_initial[i];
    }
    inventory_lists_clear();
    inventory_lists_build();
}

void code_menu_open(void)
{
    code_menu_drawn = 0;
    code_menu_choice = 0;
    unread_bcdf64 = 0;
    unread_bcdf68 = 0;
    menu_levels.phase = MENU_PHASE_ENTER;
    menu_levels.levels[0].wait = 1;
    menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
    menu_levels.levels[0].opened = 1;
    menu_levels.levels[0].page = 0;
    code_menu_request_value = menu_request_value;
    memset(&code_menu_values, 0xff, sizeof(code_menu_values));
    code_menu_mode = CODE_MENU_PICKING;
    int first = -1;
    memset(code_menu_marks, CODE_GAME_NOT_OFFERED, sizeof(code_menu_marks));
    memset(code_menu_games_offered, 0, sizeof(code_menu_games_offered));
    for (int i = 0; i < CODE_BUTTONS; i++) {
        code_entered[i] = CODE_LETTER_FILL;
    }
    if (menu_request_value == 0) {
        if (inventory_has_use(ITEM_USE_CODE_GAME_0) ||
            system_save.title_launch_unlocked) {
            code_menu_games_offered[0] = 1;
            code_menu_marks[0] = CODE_GAME_OFFERED;
            first = 0;
        }
        if (inventory_has_use(ITEM_USE_CODE_GAME_1) ||
            system_save.code_game_1_unlocked) {
            code_menu_games_offered[1] = 1;
            code_menu_marks[1] = CODE_GAME_OFFERED;
            if (first == -1) {
                first = 1;
            }
        }
        if (inventory_has_use(ITEM_USE_CODE_GAME_2) ||
            system_save.code_game_2_offered) {
            code_menu_games_offered[2] = 1;
            code_menu_marks[2] = CODE_GAME_OFFERED;
            if (first == -1) {
                first = 2;
            }
        }
        menu_levels.levels[0].item_before = 0;
    } else {
        if (system_save.title_launch_unlocked) {
            code_menu_games_offered[0] = 1;
            code_menu_marks[0] = CODE_GAME_OFFERED;
            first = 0;
        }
        if (system_save.code_game_1_unlocked) {
            code_menu_games_offered[1] = 1;
            code_menu_marks[1] = CODE_GAME_OFFERED;
            if (first == -1) {
                first = 1;
            }
        }
        if (system_save.code_game_2_offered) {
            code_menu_games_offered[2] = 1;
            code_menu_marks[2] = CODE_GAME_OFFERED;
            if (first == -1) {
                first = 2;
            }
        }
    }
    // with none on offer, the first game is offered all the same
    if (first == -1) {
        code_menu_games_offered[0] = 1;
        code_menu_marks[0] = CODE_GAME_OFFERED;
        first = 0;
    }
    menu_levels.levels[0].item = first;
}

void options_edit_begin(void)
{
#ifdef NGB_ARM64
    // insert the toggle before Reset, using the same input as Subtitles
    static MenuItem general[LANGUAGE_PAGE_ROWS + 1];
    for (int i = 0; i < LANGUAGE_PAGE_ROWS; ++i) {
        int source =
            i == FLASH_STEP_ROW ? SUBTITLES_ROW : i - (i > FLASH_STEP_ROW);
        general[i] = options_page_1_items[source];
        general[i].key = i;
    }
    general[LANGUAGE_PAGE_ROWS] = options_page_1_items[LANGUAGE_PAGE_ROWS - 1];
    options_pages[OPTIONS_PAGE_LANGUAGE].items = general;
    options_pages[OPTIONS_PAGE_LANGUAGE].last = LANGUAGE_PAGE_ROWS - 1;
    ngb::flash_step_edited = ngb::flash_step_enabled;
#endif
    options_edited = system_save;
    options_language = language;
    options_transition_ask = 0;
    menu_levels.phase = MENU_PHASE_ENTER;
    menu_levels.levels[0].wait = 1;
    menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
    options_transitions_reset();
}

void menu_request_finish(int request, int choice)
{
    switch (request) {
    case MENU_REQUEST_CHOICES:
        menu_levels.levels[0].back_item = menu_levels.levels[0].item;
        system_save_write();
        break;
    case MENU_REQUEST_INVENTORY:
    case MENU_REQUEST_INVENTORY_CARDS:
    case MENU_REQUEST_DESCRIBED_ITEM:
    case MENU_REQUEST_MAP_ITEM:
        inventory_finish();
        break;
    case MENU_REQUEST_OPTIONS:
    case MENU_REQUEST_OPTIONS_EMBLEM:
        options_edit_commit(request);
        break;
    case MENU_REQUEST_SAVE:
        if (saves_made) {
            system_save_write();
        }
        break;
    case MENU_REQUEST_LOAD:
        menu_levels.levels[0].back_item =
            choice_offered_index(MENU_CHOICE_LOAD);
        break;
    case MENU_REQUEST_LAUNCH:
        menu_launch_title(choice);
        break;
    case MENU_REQUEST_SHOP:
        shop_finish();
        break;
    case MENU_REQUEST_VIEWER:
        menu_levels.levels[0].back_item =
            choice_offered_index(MENU_CHOICE_VIEWER);
        viewer_grid_reset();
        break;
    }
    menu_levels_not_kept = 0;
    next_mode = choice;
    menu_done = 1;
    menu_task_request = -1;
}

// clear the player's item timers and drain. unless menu_levels_not_kept is set,
// remember the tab and list for the next MENU_REQUEST_INVENTORY
void inventory_finish(void)
{
    if (!menu_levels_not_kept) {
        kept_tab = menu_levels.levels[0].item;
        kept_tab_list = menu_levels.levels[1].item;
        if (kept_tab >= INVENTORY_TABS) {
            kept_tab = MENU_TAB_EQUIP;
            kept_tab_list = 0;
        }
        if (kept_tab == MENU_TAB_EQUIP) {
            kept_equip_list = kept_tab_list;
        }
    }
    memset(player_item_timers, 0, sizeof(player_item_timers));
    player_drain_fraction = 0.0F;
}

void options_edit_commit(int request)
{
    // @hack type: use the low byte of options_language rather than the
    // full value
    language = (unsigned char)options_language;
    disc_error_language = language;
#ifdef NGB_ARM64
    ngb::flash_step_enabled = ngb::flash_step_edited;
#endif
    system_save = options_edited;
    voice_language_kept = options_edited.voice_language;
    system_save_write();
    if (request == MENU_REQUEST_OPTIONS_EMBLEM) {
        menu_levels.levels[0].back_item =
            choice_offered_index(MENU_CHOICE_ONLINE);
    } else {
        menu_levels.levels[0].back_item =
            choice_offered_index(MENU_CHOICE_OPTIONS);
    }
}

// launch the selected game as another title. the code menu fills game_handover
// before launch. ignore choices that do not name a game
void menu_launch_title(int choice)
{
    if (choice < 0 || choice > CODE_MENU_GAMES - 1) {
        menu_levels.levels[0].back_item =
            choice_offered_index(MENU_CHOICE_LAUNCH);
        return;
    }
    sound_system_stop();
    memset(&launch_data_sent, 0, sizeof(launch_data_sent));
    launch_data_sent.kind = LAUNCH_GAME;
    strcpy(game_handover.path, RETURN_PATH_TEXT);
    launch_data_sent.payload.game = game_handover;
    // @hack spelling: each branch launches its own path. selecting the path
    // first would let them share a call
    if (language != LANGUAGE_JAPANESE) {
        XLaunchNewImageA(LAUNCH_PATH_TEXT, &launch_data_sent);
    } else {
        XLaunchNewImageA(LAUNCH_JAPANESE_PATH_TEXT, &launch_data_sent);
    }
}
