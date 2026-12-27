// texts of a saved game summary and the shade behind it, plus the message bar
// on the front end load and save screens

#include <stdio.h>
#ifdef NGB_ARM64
#include "arm_save_text.h"
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/difficulty.h"
#include "math/vector.h"
#include "menu/message_bar.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/results.h"
#include "ui/sprite.h"
#include "menu/save_texts/text.inc"

// play_time_text_wide, in chars
char *play_time_text(char *text, unsigned int time);

// by text_language, the name of every kind from SAVE_VALUE_KIND_FIRST to
// SAVE_VALUE_KIND_LAST
const char *save_kind_names[LANGUAGES] = {
    SAVE_KIND_NAME_0_TEXT, SAVE_KIND_NAME_1_TEXT, SAVE_KIND_NAME_2_TEXT,
    SAVE_KIND_NAME_3_TEXT, SAVE_KIND_NAME_4_TEXT, SAVE_KIND_NAME_5_TEXT,
};

#define SHADE_ALPHA 179.0F // at a level of 1, out of 255

void save_summary_shade_queue(float level)
{
    Vector black = {0.0F, 0.0F, 0.0F, level * SHADE_ALPHA};
    // the shade fades at the top and bottom
    Panel panel;
    panel.x = 0;
    panel.y = 0x99;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = SUMMARY_SHADE_FADE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    unsigned int shade = color_from_vector(&black);
    panel.color_bottom_left = shade;
    panel.color_bottom_right = shade;
    panel.blended = 1;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    // @hack redundant: x, width, blend, outline, order and anchor stored again
    // on bands two and three. band two ignores its corners. band three repeats
    // the colour
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = 0xa3;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = 0xaa;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = shade;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    panel.x = 0;
    panel.y = 0x14d;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = SUMMARY_SHADE_FADE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = shade;
    panel.color_top_right = shade;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
}

const char *save_summary_name_text(char *text, SaveSummary *summary)
{
    bool kind_named = summary->kind >= SAVE_VALUE_KIND_FIRST &&
                      summary->kind <= SAVE_VALUE_KIND_LAST;
    if (!kind_named) {
        bool variant_named =
            summary->mode == PLAY_MODE_STORY || summary->mode == PLAY_MODE_NONE;
        if (variant_named) {
            if (summary->variant != CHAPTER_END) {
                return text_for(TEXT_ID(VARIANT_NAME_GROUP, summary->variant),
                                text_language);
            }
            return text_for(VARIANT_NAME_GROUP << TEXT_GROUP_SHIFT,
                            text_language);
        }
        // the titles are the other way round: TEXT_OTHER holds the Japanese,
        // and the call passes language instead of text_language. languages 2 to
        // 5 give null
        return text_for(TEXT_ID(CHAPTER_TITLE_GROUP,
                                summary->chapter + CHAPTER_TITLE_FIRST),
                        language);
    }
    return save_kind_names[text_language];
}

#define COUNTER_FORMAT_TEXT_ID 0x6f

const char *save_summary_value_text(char *text, SaveSummary *summary)
{
    if (summary->mode == PLAY_MODE_STORY || summary->mode == PLAY_MODE_NONE) {
        return text_for(PICTURE_NAME_GROUP << TEXT_GROUP_SHIFT |
                            summary->picture,
                        text_language);
    }
    if (summary->kind >= SAVE_VALUE_KIND_FIRST &&
        summary->kind <= SAVE_VALUE_KIND_LAST) {
        // @hack type: cast the difference to unsigned short before indexing
        // save_value_texts
        return save_value_texts[(unsigned short)(summary->kind -
                                                 SAVE_VALUE_KIND_FIRST)]
                               [text_language];
    }
    sprintf(text, text_for(COUNTER_FORMAT_TEXT_ID, text_language),
            summary->row_position + 1);
    return text;
}

const char *save_summary_time_text(char *text, SaveSummary *summary)
{
    return play_time_text(text, summary->play_time);
}

const char *save_summary_difficulty_text(char *text, SaveSummary *summary)
{
    unsigned int texts[DIFFICULTIES] = {
        SAVE_DIFFICULTY_TEXT_ID, SAVE_DIFFICULTY_TEXT_ID + 1,
        SAVE_DIFFICULTY_TEXT_ID + 2, SAVE_DIFFICULTY_TEXT_ID + 3,
        SAVE_DIFFICULTY_TEXT_ID + 4};
    // @hack type: bind the clamped value to a const int reference before
    // storing it in summary->difficulty
    const int &lowered = (unsigned char)(summary->difficulty > DIFFICULTY_TOP
                                             ? DIFFICULTY_TOP
                                             : summary->difficulty);
    summary->difficulty = lowered;
    return text_for(texts[summary->difficulty], text_language);
}

const char *save_summary_score_text(char *text, SaveSummary *summary)
{
    sprintf(text, NUMBER_FORMAT_TEXT, summary->score);
    return text;
}

void save_summary_value_draw(const char *text, short x, short y, float alpha,
                             int font)
{
    Label label;
    label_init(&label, text, x, y, SUMMARY_ROW_ORDER, font);
    // @hack redundant: label_init's scales and anchor stored again
    label.scale_y = 1.0F;
    label.scale_x = 1.0F;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.alpha *= alpha;
    Vector box;
    label_measure(&box, &label);
    if (box.z > SAVE_ROW_WIDTH_MOST) {
        float narrow = SAVE_ROW_WIDTH_MOST / box.z;
        label.scale_x *= narrow;
    }
    if (font == FONT_FULL_WIDTH) {
        label.place.y += save_row_y_offset;
    }
    if (saves_text_shown) {
        label_draw(&label);
    }
}

#define BAR_ALPHA 127.5F // at an alpha of 1, out of 255
// the colour of the bar's rules, by channel and packed
#define RULE_RED 191.0F
#define RULE_GREEN 166.0F
#define RULE_BLUE 64.0F
#define RULE_RGB 0xbfa640

int save_menu_message_bar_step_draw(float alpha, int message,
                                    unsigned int caption)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    int result = 0;
    int height = present_parameters.BackBufferHeight;
    Panel panel;
    Vector shadow = {0.0F, 0.0F, 0.0F, alpha * BAR_ALPHA};
    Vector rule = {RULE_RED, RULE_GREEN, RULE_BLUE, alpha * BAR_ALPHA};
    panel_fill_queue(&panel, 0, height, present_parameters.BackBufferWidth,
                     SAVES_BAR_HEIGHT, color_pack(&shadow.x),
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, SAVES_BAR_RULE_X, height - SAVES_BAR_HEIGHT,
                     SAVES_BAR_RULE_WIDTH, SAVES_BAR_RULE_HEIGHT,
                     color_pack(&rule.x), ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - SAVES_BAR_HEIGHT, SAVES_BAR_TAB_WIDTH,
                     SAVES_BAR_TAB_HEIGHT, color_pack(&shadow.x),
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - SAVES_BAR_TAB_LINE_RISE,
                     SAVES_BAR_TAB_WIDTH, SAVES_BAR_RULE_HEIGHT,
                     color_pack(&shadow.x), ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, SAVES_BAR_TAB_RULE_Y, SAVES_BAR_TAB_WIDTH,
                     SAVES_BAR_RULE_HEIGHT, color_pack(&rule.x),
                     ANCHOR(ANCHOR_START, ANCHOR_START));
    Sprite sprite;
    sprite_init(&sprite, SAVES_BAR_IMAGE, SAVES_BAR_TAB_WIDTH,
                SAVES_BAR_TAB_RULE_Y, 0x1cc);
    sprite.color = (unsigned int)(int)(alpha * 255.0F) << 24 | RULE_RGB;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVES_BAR_SECOND_IMAGE, SAVES_BAR_SECOND_IMAGE_X,
                SAVES_BAR_SECOND_IMAGE_Y, 0x1cd);
    // @hack redundant: the alpha set to the 1 sprite_init gives it
    sprite.alpha = 1.0F;
    sprite.color = (unsigned int)(int)(alpha * 128.0F) << 24 | RULE_RGB;
    sprite_queue(&sprite);
    Label label;
    if (!(message == SAVES_ASK_LOAD_TEXT_ID ||
          message == SAVES_ASK_SAVE_NEW_TEXT_ID ||
          message == SAVES_ASK_SAVE_OVER_TEXT_ID ||
          message == SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID ||
          message == SAVES_SAVE_FAILED_TEXT_ID ||
          message == SAVES_EMPTY_TEXT_ID)) {
        const char *text = text_for(caption, text_language);
        if (text) {
            label_init(&label, text, SAVES_BAR_PROMPT_X, SAVES_BAR_PROMPT_Y,
                       0x1d6, FONT_OTHER);
            label.scale_x = label.scale_y = 0.75F;
            label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
            label.alpha = alpha * 0.9F;
#ifdef NGB_ARM64
            shape.about(ngb::KeptShape::right);
#endif
            label_draw(&label);
#ifdef NGB_ARM64
            shape.about(ngb::KeptShape::left);
#endif
        }
    }
    if (message || saves_message.id) {
        int fading = 0;
        switch (message) {
        case SAVES_ASK_LOAD_TEXT_ID:
        case SAVES_ASK_SAVE_NEW_TEXT_ID:
        case SAVES_ASK_SAVE_OVER_TEXT_ID:
        case SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID:
        case SAVES_SAVE_FAILED_TEXT_ID:
        case SAVES_EMPTY_TEXT_ID:
            if (saves_message.id != message) {
                saves_message.id = message;
                saves_message.steps = MESSAGE_BAR_FADE_STEPS;
                saves_message.fade = 0.0F;
            } else if (saves_message.steps) {
                --saves_message.steps;
                saves_message.fade = 1.0F - saves_message.steps *
                                                (1.0F / MESSAGE_BAR_FADE_STEPS);
                fading = 1;
            } else {
                saves_message.steps = 0;
                saves_message.fade = 1.0F;
            }
            break;
        default:
            if (saves_message.id == SAVES_ASK_LOAD_TEXT_ID ||
                saves_message.id == SAVES_ASK_SAVE_NEW_TEXT_ID ||
                saves_message.id == SAVES_ASK_SAVE_OVER_TEXT_ID ||
                saves_message.id ==
                    SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID ||
                saves_message.id == SAVES_SAVE_FAILED_TEXT_ID ||
                saves_message.id == SAVES_EMPTY_TEXT_ID) {
                if (saves_message.steps) {
                    --saves_message.steps;
                    // @bug logic: releasing a held message during fade-in uses
                    // the remaining fade-in steps for fade-out. after just one
                    // step the opacity jumps from zero to almost full
                    saves_message.fade =
                        saves_message.steps * (1.0F / MESSAGE_BAR_FADE_STEPS);
                    if (!saves_message.steps) {
                        saves_message.id = 0;
                    }
                } else {
                    saves_message.steps = MESSAGE_BAR_FADE_STEPS;
                }
                result = 1;
                break;
            }
            if (saves_message.steps) {
                --saves_message.steps;
                if (saves_message.steps < MESSAGE_BAR_FADE_STEPS) {
                    saves_message.fade =
                        saves_message.steps * (1.0F / MESSAGE_BAR_FADE_STEPS);
                } else if (saves_message.steps >=
                           MESSAGE_BAR_SHOW_STEPS - MESSAGE_BAR_FADE_STEPS) {
                    // @hack type: the elapsed steps pass through short
                    // before the float multiply. the unsigned difference can
                    // feed it directly
                    saves_message.fade =
                        (short)(MESSAGE_BAR_SHOW_STEPS - saves_message.steps) *
                        (1.0F / MESSAGE_BAR_FADE_STEPS);
                }
                if (saves_message.id == SAVES_SAVED_NEW_TEXT_ID ||
                    saves_message.id == SAVES_SAVED_OVER_TEXT_ID) {
                    if (!saves_message.steps) {
                        saves_message.id = 0;
                        break;
                    }
                    result = saves_message.steps == MESSAGE_BAR_FADE_STEPS
                                 ? BAR_TOLD
                                 : 1;
                } else {
                    result = 1;
                }
            } else if (saves_message.id) {
                saves_message.steps = 0;
                saves_message.id = 0;
            }
            if (message && saves_message.id != message) {
                saves_message.id = message;
                saves_message.steps = MESSAGE_BAR_SHOW_STEPS;
                saves_message.fade = 0.0F;
                result = 1;
            }
            break;
        }
        if (!fading) {
            fading = result;
        }
        const char *text = text_for(saves_message.id, text_language);
        if (text) {
            label_init(&label, text, SAVES_BAR_MESSAGE_X, SAVES_BAR_MESSAGE_Y,
                       0x1e0, save_summary_font);
            // @hack redundant: label_init's anchor stored again
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            label.alpha = saves_message.fade * alpha;
            Vector box;
            label_measure(&box, &label);
            if (box.z > MESSAGE_BAR_WIDTH_MOST) {
                float narrow = MESSAGE_BAR_WIDTH_MOST / box.z;
                label.scale_x *= narrow;
            }
            if (saves_text_shown) {
                label_draw(&label);
            }
        }
        result = fading;
    }
    return result;
}

char *play_time_text(char *text, unsigned int time)
{
    unsigned short hours;
    unsigned short minutes;
    time_split(time, &hours, &minutes, 0, 0);
    hours = play_time_hours(hours, &minutes);
    minutes = play_time_minutes(minutes);
    sprintf(text, PLAY_TIME_FORMAT_TEXT, hours, minutes);
    return text;
}

WCHAR *play_time_text_wide(WCHAR *text, unsigned int time)
{
    unsigned short hours;
    unsigned short minutes;
    time_split(time, &hours, &minutes, 0, 0);
    hours = play_time_hours(hours, &minutes);
    minutes = play_time_minutes(minutes);
#ifdef NGB_ARM64
    save_name_format(text, 256, PLAY_TIME_WIDE_FORMAT_TEXT, hours, minutes);
#else
    swprintf(text, PLAY_TIME_WIDE_FORMAT_TEXT, hours, minutes);
#endif
    return text;
}
