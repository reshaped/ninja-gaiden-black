#include "character/actions.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "character/info.h"
#include "character/move.h"
#include "character/player.h"
#include "character/query.h"
#include "character/state.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "item/inventory.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/map.h"
#include "map/play.h"
#include "map/suspend.h"
#include "menu/request.h"
#include "scene/scene.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "unit/unit.h"
#include "game/pause/text.inc"

// open the map or show a message. advance it with the map button, Back or B
void map_label_open(int buttons);
// certain active items can prevent pausing if the player was their first owner
bool player_may_open_menu(void);

// outside any mark box
const char *no_map_texts[LANGUAGES] = {
    NO_MAP_0_TEXT, NO_MAP_1_TEXT, NO_MAP_2_TEXT,
    NO_MAP_3_TEXT, NO_MAP_4_TEXT, NO_MAP_5_TEXT,
};

// the player lacks the map for this mark box
const char *map_unheld_texts[LANGUAGES] = {
    MAP_UNHELD_0_TEXT, MAP_UNHELD_1_TEXT, MAP_UNHELD_2_TEXT,
    MAP_UNHELD_3_TEXT, MAP_UNHELD_4_TEXT, MAP_UNHELD_5_TEXT,
};

unsigned char play_step_ran;

void play_menu_toggle(void)
{
    if (play_menu_out) {
        play_menu_out = 0;
        if (menus_out > 0) {
            menus_out--;
        }
        if (camera_rig_mode == CAMERA_MODE_FIRST_PERSON) {
            camera_rig_resume(camera_system.current);
            pad_control_reset();
        }
        task_end(TASK_MENUS);
        return;
    }
    unsigned int map_buttons = action_buttons(PAD_ACTION_MAP);
    if (!(gamepads_connected & (1 << player_pads[0]))) {
        Move *move = unit_move(&units[0], units[0].move);
        if (move && (move->action == ACTION_PAD_MOVE_ZOOM ||
                     move->action == ACTION_PAD_MOVE)) {
            units[0].start_move = 0;
        }
    } else {
        int pressed = pads[player_pads[0]].pressed;
        if (!(pressed & PAD_START)) {
            if (pressed & map_buttons) {
                map_label_open(map_buttons);
            }
            return;
        }
    }
    if (player_may_open_menu()) {
        play_menu_out = 1;
        menus_out++;
        task_start(TASK_MENUS, stage_inventory_task);
    }
}

#define MAP_LABEL_BOX 1
#define MAP_LABEL_LINES 4

void map_label_open(int buttons)
{
    unsigned short mark_box = mark_box_current;
    unsigned short item = item_with_word(mark_box);
    if (game_mode_running == MODE_MISSION_PLAY) {
        return;
    }
    if (!player_may_open_menu()) {
        return;
    }
    // @hack spelling: four copies of the same request. neither font & language
    // test changes the result
    // @hack redundant: Back and B guarantee a nonzero advance mask
#ifdef NGB_ARM64
    // the xbox value is unknown. choose the order that most values give
#define MAP_LABEL_ORDER() request.order = 0;
#else
#define MAP_LABEL_ORDER()
#endif
#define MAP_LABEL_OPEN()                                                       \
    do {                                                                       \
        TextBoxRequest request;                                                \
        request.text = text;                                                   \
        request.x = WINDOW_BOX_X;                                              \
        request.y = WINDOW_BOX_Y;                                              \
        request.box = MAP_LABEL_BOX;                                           \
        request.scale_x = 1.0F;                                                \
        request.scale_y = 1.0F;                                                \
        request.alpha = 1.0F;                                                  \
        request.anchor = WINDOW_BOX_ANCHOR;                                    \
        request.font = font;                                                   \
        request.holds = 1;                                                     \
        request.line_limit = MAP_LABEL_LINES;                                  \
        request.timing = TEXT_BOX_UNTIMED;                                     \
        MAP_LABEL_ORDER()                                                      \
        text_box_advance_buttons = buttons | PAD_BACK | PAD_B;                 \
        if (!text_box_advance_buttons)                                         \
            text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;               \
        request.mode = TEXT_BOX_WINDOW;                                        \
        text_box_open(&request);                                               \
    } while (0)
    const char *text;
    if (mark_box == MARK_BOX_NONE) {
        text = no_map_texts[language];
        int font = FONT_OTHER_SMALL;
        if (language == LANGUAGE_JAPANESE) {
            font = FONT_FULL_WIDTH;
        }
        if (font & language) {
            MAP_LABEL_OPEN();
        } else {
            MAP_LABEL_OPEN();
        }
    } else {
        if (inventory_count(item) > 0) {
            play_menu_out = 1;
            menus_out++;
            task_start(TASK_MENUS, stage_map_item_task);
            return;
        }
        text = map_unheld_texts[language];
        int font = FONT_OTHER_SMALL;
        if (language == LANGUAGE_JAPANESE) {
            font = FONT_FULL_WIDTH;
        }
        if (font & language) {
            MAP_LABEL_OPEN();
        } else {
            MAP_LABEL_OPEN();
        }
    }
#undef MAP_LABEL_OPEN
#undef MAP_LABEL_ORDER
}

static inline bool play_tasks_held(void)
{
    return play_hold == PLAY_TASKS_HELD || play_hold == PLAY_TASKS_3;
}

unsigned char play_hold_level(void)
{
    if (play_tasks_held()) {
        return PLAY_HOLD_LEVEL_TASKS;
    }
    if (play_menu_out == 1) {
        return PLAY_HOLD_LEVEL_PAUSE;
    }
    if (menus_out > 0) {
        return PLAY_HOLD_LEVEL_MENU;
    }
    return PLAY_HOLD_LEVEL_NONE;
}

void map_resume_when_free(int fade_in)
{
    while (player_slots_check()) {
        task_yield(1);
    }
    map_resume(fade_in);
    play_hold = PLAY_TASKS_RUNNING;
}

bool player_may_open_menu(void)
{
    bool may = true;
    bool ready = unit_move_ready(&units[0]) &&
                 units[0].family == UNIT_CHARACTER &&
                 units[0].record < CHARACTERS &&
                 character_states[units[0].record].enabled && player_control &&
                 scene_current == SCENE_NONE && movie_playing >= MOVIE_NONE &&
                 play_step_ran && world_paused != 1 && !message_strip_state &&
                 !message_window_state && character_infos[0].health_total != 0;
    if (!ready) {
        return false;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        // @hack redundant: family != UNIT_ITEM already excludes UNIT_NO_FAMILY
        unsigned char family = unit->family;
        if (family == UNIT_NO_FAMILY || family != UNIT_ITEM) {
            continue;
        }
        if (item_unit_first_owner(i) != 0) {
            continue;
        }
        unsigned short kind = unit->kind;
        if (kind < ITEM_NONE) {
            Item *item = item_for(kind);
            if (item && ITEM_CATEGORY_BLOCKS_PAUSE(item->category)) {
                may = false;
                break;
            }
        }
        if (kind == ITEM_FU_SYURI && item_unavailable(ITEM_FU_SYURI) == 1) {
            may = false;
            break;
        }
    }
    return may;
}
