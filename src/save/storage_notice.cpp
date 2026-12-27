// the notice that the hard disk lacks room for the title's saves

#include <stdio.h>
#include <string.h>
#include <xbox.h>
#include "game/boot.h"
#include "input/pad.h"
#include "menu/launch.h"
#include "save/save_list.h"
#include "sound/stream.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "save/storage_notice/text.inc"

// STORAGE_NOTICE_NO_SAVES's format of the blocks needed, by language
const char *storage_no_saves_texts[LANGUAGES] = {
    STORAGE_TEXTS_0_0_TEXT, STORAGE_TEXTS_0_1_TEXT, STORAGE_TEXTS_0_2_TEXT,
    STORAGE_TEXTS_0_3_TEXT, STORAGE_TEXTS_0_4_TEXT, STORAGE_TEXTS_0_5_TEXT,
};

// formats by language for STORAGE_NOTICE_SOME_SAVES. these match
// storage_no_saves_texts
const char *storage_some_saves_texts[LANGUAGES] = {
    STORAGE_TEXTS_1_0_TEXT, STORAGE_TEXTS_1_1_TEXT, STORAGE_TEXTS_1_2_TEXT,
    STORAGE_TEXTS_1_3_TEXT, STORAGE_TEXTS_1_4_TEXT, STORAGE_TEXTS_1_5_TEXT,
};

// nothing reads it
char storage_overwrite_text[] = UNREAD_TEXT;

#define STORAGE_NOTICE_ORDER 490
#define STORAGE_NOTICE_X 100

void storage_notice(unsigned char kind, int total, int needed)
{
    char text[256];
    Label label;
    int font = FONT_OTHER_SMALL;
    int y = 360;
    float scale_x = 0.8F;
    float scale_y = 0.8F;
    // @hack spelling: each case repeats the language test that could run once
    // after the switch
    //
    // @hack redundant: each case stores FONT_OTHER_SMALL in font, which already
    // holds that value
    switch (kind) {
    case STORAGE_NOTICE_NO_SAVES:
        sprintf(text, storage_no_saves_texts[language], needed);
        font = FONT_OTHER_SMALL;
        if (language == LANGUAGE_JAPANESE) {
            font = FONT_FULL_WIDTH;
            y = 320;
            scale_x = 1.0F;
            scale_y = 1.0F;
        }
        break;
    case STORAGE_NOTICE_SOME_SAVES:
        sprintf(text, storage_some_saves_texts[language], needed);
        font = FONT_OTHER_SMALL;
        if (language == LANGUAGE_JAPANESE) {
            font = FONT_FULL_WIDTH;
            y = 320;
            scale_x = 1.0F;
            scale_y = 1.0F;
        }
        break;
    }
    if (kind == STORAGE_NOTICE_NONE) {
        return;
    }
    task_leave(1);
    label.text = text;
    label.alpha = 1.0F;
    label.shade = 1.0F;
    label.scale_x = 1.0F;
    label.scale_y = 1.0F;
    label.font = font;
    label.place.x = STORAGE_NOTICE_X;
    label.place.y = y;
    label.place.order = STORAGE_NOTICE_ORDER;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.spacing = 0;
    label.line_gap = 0;
    label.unk_24 = 0;
    label.cut = 0;
    label.revealing = 0;
    label.fades = 0;
    label.fade_span = LABEL_FADE_SPAN;
    label.first_line = 0;
    label.page_end = LABEL_PAGE_LINES;
    label.fade_top = 0;
    label.fade_bottom = 0;
    label.line_limit = LABEL_PAGE_LINES;
    label.mode = 0;
    label.more = 1;
    label.effect.tween = 0;
    label.effect.steps = 0;
    label.effect.wait = 0;
    label.effect.shown = LABEL_ALL_SHOWN;
    label.scale_x = scale_x;
    label.scale_y = scale_y;
    label_draw(&label);
    int pressed = pads[player_pads[0]].pressed;
    while (!(pressed & PAD_A)) {
        if (pressed & PAD_B) {
            sound_system_stop();
            memset(&launch_data_sent, 0, sizeof(launch_data_sent));
            LD_LAUNCH_DASHBOARD *launch =
                (LD_LAUNCH_DASHBOARD *)&launch_data_sent;
            launch->dwReason = XLD_LAUNCH_DASHBOARD_MEMORY;
            launch->dwParameter1 = 'u';
            launch->dwParameter2 = total;
            XLaunchNewImageA(0, launch);
            return;
        }
        task_leave(1);
        label_init(&label, text, STORAGE_NOTICE_X, y, STORAGE_NOTICE_ORDER,
                   font);
        label.scale_x = scale_x;
        label.scale_y = scale_y;
        label_draw(&label);
        pressed = pads[player_pads[0]].pressed;
    }
}
