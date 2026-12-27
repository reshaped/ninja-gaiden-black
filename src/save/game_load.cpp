// the load of a saved game from its slot, and the message that it failed

#include <xbox.h>
#include "game/boot.h"
#include "game/world.h"
#include "input/pad.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/screen.h"
#include "system/main.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/label.h"
#include "save/game_load/text.inc"

const char *saved_game_load_failed_texts[LANGUAGES] = {
    LOAD_FAILED_0_TEXT, LOAD_FAILED_1_TEXT, LOAD_FAILED_2_TEXT,
    LOAD_FAILED_3_TEXT, LOAD_FAILED_4_TEXT, LOAD_FAILED_5_TEXT,
};

#define LOAD_FAILED_ORDER 490

bool saved_game_load(unsigned char slot)
{
    unsigned char player_set_chosen = saved_game.player_set_chosen;
    unsigned char player_set = saved_game.player_set;
    int result = save_read(SAVE_FILE_GAME, save_slots.entries[slot].name,
                           &saved_game, sizeof(saved_game), 0, 0, 0);
    if (launch_type != LDT_TITLE) {
        saved_game.player_set_chosen = player_set_chosen;
        saved_game.player_set = player_set;
    }
    if (result == SAVE_OK) {
        saved_game.save_slot = slot;
        if (saved_game.play_time < system_save.slot_play_times[slot]) {
            saved_game.play_time = system_save.slot_play_times[slot];
        }
        return true;
    }
    screen_effects_clear();
    do {
        task_leave(1);
        const char *text = saved_game_load_failed_texts[language];
        int x = 150;
        int y = 360;
        // @hack type: the scales are kept in an array, though two separate
        // floats could hold them
        float scale[2] = {0.8F, 0.8F};
        int font = FONT_OTHER_SMALL;
        if (language == LANGUAGE_JAPANESE) {
            font = FONT_FULL_WIDTH;
            x = 180;
            scale[0] = 1.0F;
            scale[1] = 1.0F;
        }
        Label label;
        label_init(&label, text, x, y, LOAD_FAILED_ORDER, font);
        label.scale_x = scale[0];
        label.scale_y = scale[1];
        label_draw(&label);
    } while (!(pads[player_pads[0]].pressed & (PAD_START | PAD_A)));
    return false;
}
