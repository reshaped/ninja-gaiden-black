// the menus over play, and the start of the title launch screen

#include "file/load.h"
#include "file/loaded.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/map.h"
#include "map/suspend.h"
#include "menu/request.h"
#include "menu/shop.h"
#include "render/xpr.h"
#include "screen/dissolve.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/image_bank.h"

unsigned char menu_levels_not_kept;

static void menu_run_over_play(int request)
{
    play_hold = PLAY_TASKS_HELD;
    map_suspend_for_menu();
    menu_run(request);
    map_resume_when_free(1);
}

void stage_inventory_task(void)
{
    menu_run_over_play(MENU_REQUEST_INVENTORY);
}

void stage_launch_start(int value)
{
    menu_request_value = value;
    menu_task_start(MENU_TASK_TITLE_LAUNCH, TASK_MENUS);
}

// the draw order of the shop's last frame as it dissolves over play
#define SHOP_DISSOLVE_ORDER 0x1ea

void stage_shop_run(int list)
{
    menu_request_value = list;
    channels_pause(CHANNELS_ALL);
    stream_sounds_pause();
    play_hold = PLAY_TASKS_HELD;
    map_suspend_for_menu();
    image_bank_release(&image_banks[MENU_IMAGES_BANK]);
    load_queue_unload_file(MENU_IMAGES_FILE);
    load_queue_file(SHOP_SCREEN_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    image_bank_load_index(SHOP_SCREEN_BANK,
                          (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
    menu_task_start(MENU_REQUEST_SHOP, TASK_MENUS);
    do {
        task_leave(1);
    } while (!menu_done);
    screen_dissolve_start(1, 1.0F);
    screen_dissolve.held = 1;
    screen_dissolve.order = SHOP_DISSOLVE_ORDER;
    map_resume_when_free(0);
    screen_dissolve_return(RESUME_FADE_STEPS);
    channels_resume(CHANNELS_ALL);
    stream_sounds_resume();
}

void stage_described_item_run(int id)
{
    menu_request_value = id;
    menu_levels_not_kept = 1;
    menu_run_over_play(MENU_REQUEST_DESCRIBED_ITEM);
}

void stage_map_item_run(int word)
{
    menu_request_value = word;
    menu_levels_not_kept = 1;
    menu_run_over_play(MENU_REQUEST_MAP_ITEM);
}

void stage_map_item_task(void)
{
    menu_request_value = mark_box_current;
    menu_levels_not_kept = 1;
    menu_run_over_play(MENU_REQUEST_MAP_ITEM);
}
