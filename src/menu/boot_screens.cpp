// the startup screen, and the notice of a Japanese console

#include <math.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/boot_screens.h"
#include "menu/choice.h"
#include "menu/tween.h"
#include "screen/screen.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/label.h"
#include "ui/screen.h"
#include "ui/sprite.h"

int startup_fade_state;

int region_notice_fade_state;

short startup_text_scroll = 0;

int startup_screen_steps = 0;

void startup_screen_fade_step(void)
{
    switch (startup_fade_state) {
    case BOOT_FADE_IN: {
        screen_level =
            1.0F - screen_steps_left * (1.0F / STARTUP_FADE_IN_STEPS);
        if (screen_level > 1.0F) {
            screen_level = 1.0F;
        } else if (screen_level < 0.0F) {
            screen_level = 0.0F;
        }
        // @hack type: int ready stores a flag that fits a bool
        //
        // @hack spelling: the condition calls XGetGameRegion twice. one region
        // test ahead of the key check covers both
        int ready = key_slot_is_loaded(OPTIONS_KEY);
        if ((XGetGameRegion() == XC_GAME_REGION_JAPAN && ready) ||
            XGetGameRegion() != XC_GAME_REGION_JAPAN) {
            screen_steps_left--;
        }
        // @hack spelling: the <= 0 test on unsigned screen_steps_left
        // means == 0
        if (screen_steps_left <= 0) {
            startup_fade_state = BOOT_FADE_SHOWN;
            screen_steps = 0;
            screen_steps_left = 0;
            screen_level = 1.0F;
        }
        break;
    }
    case BOOT_FADE_SHOWN:
        screen_steps++;
        screen_level = 1.0F;
        break;
    case BOOT_FADE_LEAVING:
        // @bug logic: the fade out divides by STARTUP_FADE_IN_STEPS, where
        // STARTUP_FADE_OUT_STEPS belongs. the level drops to two thirds at its
        // first step
        screen_level = screen_steps_left * (1.0F / STARTUP_FADE_IN_STEPS);
        if (screen_level > 1.0F) {
            screen_level = 1.0F;
        } else if (screen_level < 0.0F) {
            screen_level = 0.0F;
        }
        if (--screen_steps_left == 0) {
            startup_fade_state = BOOT_FADE_REST;
            startup_screen_steps = 0;
            startup_text_scroll = 0;
            screen_steps = 0;
            screen_steps_left = 0;
            screen_level = 0.0F;
        }
        break;
    }
}

#define STARTUP_IMAGE 0x3ea
#define STARTUP_JAPAN_IMAGE 0x3eb
#define STARTUP_IMAGE_Y 75
#define STARTUP_GLOW_ORDER 0x1cd // a pulsing copy behind the image
#define STARTUP_IMAGE_ORDER 0x1ce
#define STARTUP_TEXT_ID 0x2004b
#define STARTUP_TEXT_TOP 120
#define STARTUP_TEXT_WIDTH_MOST 600.0F
#define STARTUP_TEXT_ORDER 0x1e0
// after a delay, the text scrolls up one pixel every other step. the screen
// fades out at STARTUP_SCROLL_MOST pixels. on Japanese consoles the text stays
// in place for STARTUP_JAPAN_SECONDS
#define STARTUP_SCROLL_SECONDS 3
#define STARTUP_SCROLL_MOST 1000
#define STARTUP_JAPAN_SECONDS 6

int startup_screen_step_draw(void)
{
    if (startup_fade_state == BOOT_FADE_REST) {
        return 0;
    }
    startup_screen_fade_step();
    float scale = 1.0F;
    float alpha = screen_level;
    // @hack type: text x is an unsigned short. int also fits the value
    unsigned short x = 90;
    int fade_bottom = 400;
    // from about a half down to 0 and back every two seconds
    float pulse_level =
        pulse(startup_screen_steps, 128, 0, steps_per_second) * (1.0F / 255.0F);
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        if (startup_screen_steps++ >
                steps_per_second * STARTUP_SCROLL_SECONDS &&
            startup_screen_steps % 2 == 0) {
            if (--startup_text_scroll == -STARTUP_SCROLL_MOST) {
                startup_fade_state = BOOT_FADE_LEAVING;
                screen_steps_left = STARTUP_FADE_OUT_STEPS;
                screen_level = 1.0F;
            }
        }
    } else {
        scale = 0.9F;
        x = 100;
        fade_bottom = 480;
        startup_text_scroll = 0;
        if (startup_screen_steps++ ==
            steps_per_second * STARTUP_JAPAN_SECONDS) {
            startup_fade_state = BOOT_FADE_LEAVING;
            screen_steps_left = STARTUP_FADE_OUT_STEPS;
            screen_level = 1.0F;
        }
    }
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    Sprite sprite;
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        sprite_init(&sprite, STARTUP_IMAGE, SCREEN_MIDDLE_X, STARTUP_IMAGE_Y,
                    STARTUP_IMAGE_ORDER);
    } else {
        sprite_init(&sprite, STARTUP_JAPAN_IMAGE, SCREEN_MIDDLE_X,
                    STARTUP_IMAGE_Y, STARTUP_IMAGE_ORDER);
    }
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        sprite_init(&sprite, STARTUP_IMAGE, SCREEN_MIDDLE_X, STARTUP_IMAGE_Y,
                    STARTUP_GLOW_ORDER);
    } else {
        sprite_init(&sprite, STARTUP_JAPAN_IMAGE, SCREEN_MIDDLE_X,
                    STARTUP_IMAGE_Y, STARTUP_GLOW_ORDER);
    }
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = pulse_level * alpha;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.off();
#endif
    const char *text;
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        text = text_for(STARTUP_TEXT_ID, TEXT_OTHER);
    } else {
        text = text_for(STARTUP_TEXT_ID, TEXT_JAPANESE);
    }
    if (!text) {
        return 1;
    }
    // @hack redundant: the label's anchor and fade_span set again to what
    // label_init gives them
    Label label;
    Vector box;
    label_init(&label, text, 0, 0, STARTUP_TEXT_ORDER, screen_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_y = scale;
    label.scale_x = scale;
    label.line_limit = LABEL_ALL_LINES;
    // @hack redundant: height past line 15 computed from the line count
    // narrowed to unsigned short. nothing reads the result
    unsigned short lines = label_measure(&box, &label);
    float_to_int(floor((double)(lines - 15) * font_char_height(screen_font)));
    label_init(&label, text, x, startup_text_scroll + STARTUP_TEXT_TOP,
               STARTUP_TEXT_ORDER, screen_font);
    label.alpha = alpha;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_y = scale;
    label.scale_x = scale;
    if (box.z > STARTUP_TEXT_WIDTH_MOST) {
        float narrow = STARTUP_TEXT_WIDTH_MOST / box.z;
        label.scale_x *= narrow;
    }
    label.line_limit = LABEL_ALL_LINES;
    label.fades = 1;
    label.fade_top = STARTUP_TEXT_TOP;
    label.fade_bottom = fade_bottom;
    label.fade_span = LABEL_FADE_SPAN;
    label_draw(&label);
    return 1;
}

#define REGION_NOTICE_SHOWN_STEPS 360
#define REGION_NOTICE_IMAGE 0x80c
#define REGION_NOTICE_ORDER 0x1cc
#define REGION_NOTICE_WIDE_SCALE 0.8F

void region_notice_fade_step(void)
{
    switch (region_notice_fade_state) {
    case BOOT_FADE_IN:
        screen_level = 1.0F - FLOAT_QUOTIENT((float)screen_steps_left,
                                             REGION_NOTICE_FADE_STEPS);
        if (--screen_steps_left == 0) {
            region_notice_fade_state = BOOT_FADE_SHOWN;
            screen_steps = 0;
            screen_steps_left = 0;
            screen_level = 1.0F;
        }
        break;
    case BOOT_FADE_SHOWN:
        if (++screen_steps >= REGION_NOTICE_SHOWN_STEPS) {
            region_notice_fade_state = BOOT_FADE_LEAVING;
            screen_steps_left = REGION_NOTICE_FADE_STEPS;
            screen_level = 1.0F;
        }
        break;
    case BOOT_FADE_LEAVING:
        screen_level =
            FLOAT_QUOTIENT((float)screen_steps_left, REGION_NOTICE_FADE_STEPS);
        if (--screen_steps_left == 0) {
            region_notice_fade_state = BOOT_FADE_REST;
            screen_steps = 0;
            screen_steps_left = 0;
            screen_level = 0.0F;
        }
        break;
    }
}

int region_notice_step_draw(void)
{
    float scale_x = 1.0F;
    if (region_notice_fade_state == BOOT_FADE_REST) {
        return 0;
    }
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        return 0;
    }
    region_notice_fade_step();
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        scale_x = REGION_NOTICE_WIDE_SCALE;
    }
    Sprite notice;
    sprite_init(&notice, REGION_NOTICE_IMAGE, SCREEN_MIDDLE_X, SCREEN_MIDDLE_Y,
                REGION_NOTICE_ORDER);
    notice.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    notice.scale_x = scale_x;
    notice.alpha = screen_level;
    sprite_queue(&notice);
    return 1;
}
