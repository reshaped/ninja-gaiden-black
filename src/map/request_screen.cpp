#include "game/boot.h"
#include "game/mode.h"
#include "game/requests.h"
#include "hud/stage_title.h"
#include "map/map.h"
#include "map/request.h"
#include "map/suspend.h"
#include "menu/request.h"
#include "save/system_save.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/message_window.h"
#include "ui/results.h"
#include "ui/text_box.h"

// the extra list of the install (file/install.h) that a save point keeps
#define SAVE_POINT_INSTALL_LIST 0x1d

// set to run the chapter screen and the results whole, not from their fades
// on. nothing sets it
int map_request_whole;

void map_request_run(void)
{
    if (text_boxes[MAIN_BOX].label.cut ||
        text_boxes[MAIN_BOX].label.revealing || message_strip_state ||
        message_window_state) {
        return;
    }
    if (!map_request) {
        return;
    }
    pad_notice_allowed_in_play = 1;
    switch (map_request) {
    case MAP_REQUEST_SHOP:
        stage_shop_run((unsigned char)map_request_value);
        break;
    case MAP_REQUEST_TITLE:
        title_card_start();
        break;
    case MAP_REQUEST_MAP_ITEM:
        stage_map_item_run((unsigned short)map_request_value);
        break;
    case MAP_REQUEST_DESCRIBED_ITEM:
        stage_described_item_run((unsigned short)map_request_value);
        break;
    case MAP_REQUEST_SAVE:
        if (save_point_run(SAVE_POINT_INSTALL_LIST) < SAVE_SLOTS) {
            map_suspend_for_launch();
            stage_launch_start(0);
            pad_notice_allowed_in_play = 1;
            do {
                task_yield(1);
            } while (!menu_done);
            pad_notice_allowed_in_play = 0;
            map_resume(1);
        }
        break;
    case MAP_REQUEST_CHAPTER_SCREEN:
        chapter_shown = (unsigned char)map_request_value;
        // @hack redundant: chapter_screen_key_take checks the language too
        if (language == LANGUAGE_JAPANESE) {
            chapter_screen_key_take();
        }
        // @bug logic: when map_request_whole is zero, the fade skips loading
        // its images and taking a hold on play. closing still decrements
        // menus_out and can release a hold taken elsewhere
        if (map_request_whole) {
            chapter_screen_state_set(CHAPTER_SCREEN_LOADING);
        } else {
            chapter_screen_state_set(CHAPTER_SCREEN_FADING);
        }
        break;
    case MAP_REQUEST_RESULTS:
        chapter_shown = (unsigned char)map_request_value;
        // @bug logic: when map_request_whole is zero, the fade skips collecting
        // results and taking a hold on play. closing can release another hold
        if (map_request_whole) {
            results_state_set(RESULTS_LOADING);
        } else {
            results_state_set(RESULTS_TALLY_FADING);
        }
        break;
    }
    pad_notice_allowed_in_play = 0;
    map_request = MAP_REQUEST_NONE;
}
