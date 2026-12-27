// the saves screen's backdrop, window and message bar

#include <d3d8types.h>
#include <stdio.h>
#include <xbox.h>
#include "game/boot.h"
#include "game/frame.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/band.h"
#include "menu/message_bar.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/style.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/tint.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/results.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "menu/saves_screen/text.inc"
#include "menu/saves_screen/values.inc"

const char *save_value_texts[SAVE_VALUE_KINDS][LANGUAGES] = {
    {SAVE_VALUE_0_0_TEXT, SAVE_VALUE_0_1_TEXT, SAVE_VALUE_0_2_TEXT,
     SAVE_VALUE_0_3_TEXT, SAVE_VALUE_0_4_TEXT, SAVE_VALUE_0_5_TEXT},
    {SAVE_VALUE_1_0_TEXT, SAVE_VALUE_1_1_TEXT, SAVE_VALUE_1_2_TEXT,
     SAVE_VALUE_1_3_TEXT, SAVE_VALUE_1_4_TEXT, SAVE_VALUE_1_5_TEXT},
    {SAVE_VALUE_2_0_TEXT, SAVE_VALUE_2_1_TEXT, SAVE_VALUE_2_2_TEXT,
     SAVE_VALUE_2_3_TEXT, SAVE_VALUE_2_4_TEXT, SAVE_VALUE_2_5_TEXT},
    {SAVE_VALUE_3_0_TEXT, SAVE_VALUE_3_1_TEXT, SAVE_VALUE_3_2_TEXT,
     SAVE_VALUE_3_3_TEXT, SAVE_VALUE_3_4_TEXT, SAVE_VALUE_3_5_TEXT},
    {SAVE_VALUE_4_0_TEXT, SAVE_VALUE_4_1_TEXT, SAVE_VALUE_4_2_TEXT,
     SAVE_VALUE_4_3_TEXT, SAVE_VALUE_4_4_TEXT, SAVE_VALUE_4_5_TEXT},
    {SAVE_VALUE_5_0_TEXT, SAVE_VALUE_5_1_TEXT, SAVE_VALUE_5_2_TEXT,
     SAVE_VALUE_5_3_TEXT, SAVE_VALUE_5_4_TEXT, SAVE_VALUE_5_5_TEXT},
    {SAVE_VALUE_6_0_TEXT, SAVE_VALUE_6_1_TEXT, SAVE_VALUE_6_2_TEXT,
     SAVE_VALUE_6_3_TEXT, SAVE_VALUE_6_4_TEXT, SAVE_VALUE_6_5_TEXT},
    {SAVE_VALUE_7_0_TEXT, SAVE_VALUE_7_1_TEXT, SAVE_VALUE_7_2_TEXT,
     SAVE_VALUE_7_3_TEXT, SAVE_VALUE_7_4_TEXT, SAVE_VALUE_7_5_TEXT},
    {SAVE_VALUE_8_0_TEXT, SAVE_VALUE_8_1_TEXT, SAVE_VALUE_8_2_TEXT,
     SAVE_VALUE_8_3_TEXT, SAVE_VALUE_8_4_TEXT, SAVE_VALUE_8_5_TEXT},
};

// a tournament's name, by its number and text_language. row 0 is for none
const char *tournament_names[3][LANGUAGES] = {
    {TOURNAMENT_NAME_0_0_TEXT, TOURNAMENT_NAME_0_1_TEXT,
     TOURNAMENT_NAME_0_2_TEXT, TOURNAMENT_NAME_0_3_TEXT,
     TOURNAMENT_NAME_0_4_TEXT, TOURNAMENT_NAME_0_5_TEXT},
    {TOURNAMENT_NAME_1_0_TEXT, TOURNAMENT_NAME_1_1_TEXT,
     TOURNAMENT_NAME_1_2_TEXT, TOURNAMENT_NAME_1_3_TEXT,
     TOURNAMENT_NAME_1_4_TEXT, TOURNAMENT_NAME_1_5_TEXT},
    {TOURNAMENT_NAME_2_0_TEXT, TOURNAMENT_NAME_2_1_TEXT,
     TOURNAMENT_NAME_2_2_TEXT, TOURNAMENT_NAME_2_3_TEXT,
     TOURNAMENT_NAME_2_4_TEXT, TOURNAMENT_NAME_2_5_TEXT},
};

int save_summary_font = SAVE_SUMMARY_FONT_INITIAL;

// the backdrop's bands. they scroll left
short saves_bands_scroll; // in pixels, 0 or less

Transition saves_screen_transition;

float saves_bands_level; // always 1

Transition saves_message_transition;

Transition saves_window_transition;

unsigned short unread_8f8628;

short save_row_y_offset;

MessageBar saves_message;

int saves_key_loaded; // 1 if CHAPTER_SCREEN_KEY was loaded at the last draw

int saves_text_shown;

// draw steps since reset or release. this drives the scrolling bands and the
// pulse of the bands and window border
int saves_screen_steps = 0;

int saves_screen_transition_step(Transition *transition,
                                 const PageRequest *request);

// @hack link: copying the body of transition_stop_move instead of calling it
// preserves the linker's numbering of globals
static inline void saves_transition_reset(Transition *transition)
{
    transition->remaining = 0;
    transition->fade = 0.0F;
    transition->fade_other = 1.0F;
    transition->offset = 0;
    transition->drop = 0;
    transition->kind = 0;
    transition->unk_1e = 0;
}

void saves_screen_reset(void)
{
    saves_screen_steps = 0;
    saves_bands_scroll = 0;
    saves_bands_level = 1.0F;
    unread_8f8628 = 0;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = CHAPTER_SCREEN_KEY;
        key_slots_take(1, &key, KEY_SLOT_UNNAMED);
    }
    save_row_y_offset = 0;
    saves_message.id = 0;
    saves_message.steps = 0;
    saves_text_shown = 1;
    saves_key_loaded = 1;
    save_summary_font = menu_font;
}

// give the menus their language and font back, and free the item slots
void saves_screen_release(void)
{
    // @hack type: the language test reads only the low byte. the direct form is
    // language == LANGUAGE_JAPANESE
    text_language = (unsigned char)language == LANGUAGE_JAPANESE ? TEXT_JAPANESE
                                                                 : TEXT_OTHER;
    saves_screen_steps = 0;
    saves_bands_scroll = 0;
    saves_bands_level = 1.0F;
    unread_8f8628 = 0;
    menu_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        menu_font = FONT_FULL_WIDTH;
    }
    save_summary_font = menu_font;
    item_slots_release();
}

#define BAND_OVERLAP 4 // of each band over the one before, in pixels

#define SAVES_BAND_IMAGE 0x2b4
#define SAVE_BANNER_GLOW_IMAGE 0xb9
#define LOAD_BANNER_GLOW_IMAGE 0xb8
#define SAVE_BACKDROP_MARK_IMAGE 0x2bf
#define SAVE_BACKDROP_RIGHT_IMAGE 0x2c1
#define SAVE_BACKDROP_SIDE_IMAGE 0x2c3
#define SAVE_BACKDROP_TOP_IMAGE 0x2c5
#define SAVE_BACKDROP_LOWER_IMAGE 0x2c9
#define SAVE_BACKDROP_UPPER_IMAGE 0x2cb

int saves_screen_step_draw(PageRequest *request)
{
    Sprite sprite;
    saves_key_loaded = key_slot_is_loaded(CHAPTER_SCREEN_KEY);
    saves_text_shown = 1;
    save_row_y_offset = 0;
    if (language == LANGUAGE_JAPANESE) {
        save_row_y_offset = -1;
        if (!saves_key_loaded) {
            saves_text_shown = 0;
        }
    }
    // add this offset to a save image ID to get the corresponding load image
    int load = request->choice != SAVES_CHOICE_SAVE;
    int moving =
        saves_screen_transition_step(&saves_screen_transition, request);
    float pulse =
        pulse_between(saves_screen_steps++, steps_per_second * 3, 102, 204);
    // half a pixel a step. every second band is flipped, so two make a cycle
    saves_bands_scroll =
        -(float_to_int(saves_screen_steps * 0.5F) %
          (present_parameters.BackBufferHeight * 2 - 2 * BAND_OVERLAP));
    sprite_init(&sprite, SAVE_BACKDROP_LOWER_IMAGE + load, 0x250, 0xe0, 0x1bc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_UPPER_IMAGE + load, 0x250, 0xa0, 0x1bc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_MARK_IMAGE + load, 0x231, -0x3, 0x1cc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_MARK_IMAGE + load, 0x277, 0x14, 0x1cc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_MARK_IMAGE + load, 0x288, 0x5a, 0x1cc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_MARK_IMAGE + load, -0x1c, 0x12, 0x1cc);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_TOP_IMAGE + load, 0x242, 0x8, 0x1cd);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_SIDE_IMAGE + load, 0x28f, 0x21, 0x1cd);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_SIDE_IMAGE + load, -0x4, 0x1f, 0x1cd);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BACKDROP_RIGHT_IMAGE + load, 0x29c, 0x68, 0x1cd);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_EDGE_IMAGE + load, 0x25a, 0x1f, 0x1cb);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 0.9F;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_EDGE_IMAGE + load, 0x2a2, 0x36, 0x1ca);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 0.9F;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_EDGE_IMAGE + load, 0x2b3, 0x7c, 0x1c9);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 0.9F;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_EDGE_IMAGE + load, 0xd, 0x34, 0x1cb);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 0.9F;
    sprite_queue(&sprite);
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, SAVES_BAND_IMAGE, 0, 0, 0x1b9);
        sprite.color = color_pack(&black.x);
        sprite.alpha = saves_bands_level * pulse;
        sprite.x = (present_parameters.BackBufferHeight - BAND_OVERLAP) * i +
                   saves_bands_scroll;
        sprite.scale_x = sprite.scale_y =
            present_parameters.BackBufferHeight / STRETCHED_IMAGE_SIZE;
        // @hack spelling: computes the flip from i with arithmetic. i & 1 ?
        // SPRITE_FLIPPED : SPRITE_UNFLIPPED names both cases
        sprite.flip_x = 1 - ((i & 1) << 1);
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, SAVE_BANNER_BACK_IMAGE + load, 0, 0x1c, 0x1bd);
    sprite.scale_x = present_parameters.BackBufferWidth / STRETCHED_IMAGE_SIZE;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_INNER_EDGE_IMAGE + load, 0x211, 0x19,
                0x1be);
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_BANNER_INNER_EDGE_IMAGE + load, -0x22, 0x19,
                0x1be);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    if (request->choice == SAVES_CHOICE_SAVE) {
        sprite_init(&sprite, SAVE_BANNER_BESIDE_IMAGE, 0x5f, 0x21, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_BANNER_BESIDE_IMAGE, 0x161, 0x21, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_BANNER_IMAGE, 0x89, 0x29, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_BANNER_GLOW_IMAGE, 0x38, 0x20, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_BANNER_GLOW_IMAGE, 0x21c, 0x22, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_BANNER_GLOW_IMAGE, 0x8c, 0x2c, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, LOAD_BANNER_BESIDE_IMAGE, 0x5f, 0x21, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, LOAD_BANNER_BESIDE_IMAGE, 0x16f, 0x21, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, LOAD_BANNER_IMAGE, 0x89, 0x29, 0x1e0);
        sprite_queue(&sprite);
        sprite_init(&sprite, LOAD_BANNER_GLOW_IMAGE, 0x38, 0x20, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        sprite_init(&sprite, LOAD_BANNER_GLOW_IMAGE, 0x21c, 0x22, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        sprite_init(&sprite, LOAD_BANNER_GLOW_IMAGE, 0x8d, 0x2a, 0x1d6);
        sprite.scale_x = sprite.scale_y = 0.6F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
    }
    return moving;
}

// @bug memory: this limit exceeds the size of tournament_names by one.
// tournament 3 reads the adjacent save_kind_names
#define TOURNAMENT_NAME_ROWS 4

#define RANKED_MARK_IMAGE 0x2e0
#define TOURNAMENT_PICTURE_IMAGE 0x2d8
#define TOURNAMENT_LABEL_IMAGE 0x2d2
#define TOURNAMENT_LABEL_END_IMAGE 0x2d3
#define SUMMARY_EDGE_IMAGE 0x2d6

#define SUMMARY_SHADE_COLOR 0xb3000000 // black at 0.7

int saves_window_step_draw(PageRequest *window)
{
    int row_images[SAVE_SUMMARY_ROWS] = {SAVE_NAME_IMAGE, SAVE_VALUE_IMAGE,
                                         SAVE_TIME_IMAGE, SAVE_DIFFICULTY_IMAGE,
                                         SAVE_SCORE_IMAGE};
    // @bug logic: difficulties 0 to 2 use the texts for 1 to 3
    unsigned int difficulty_texts[3] = {SAVE_DIFFICULTY_TEXT_ID + 1,
                                        SAVE_DIFFICULTY_TEXT_ID + 2,
                                        SAVE_DIFFICULTY_TEXT_ID + 3};
    int result = saves_window_transition_step(&saves_window_transition, window);
    float pulse_level =
        pulse(saves_screen_steps, 128, 0, steps_per_second) * (1.0F / 255.0F);
    if (window->index >= SAVE_SUMMARIES) {
        return 0;
    }
    SaveSummary *summary = &save_summaries[window->index];
    float scale = system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN
                      ? SAVE_WIDE_PICTURE_SCALE
                      : 1.0F;
    // the shade behind the summary. a tournament's name row makes it taller
    int top;
    int height;
    if (!summary->tournament) {
        top = 0x99;
        height = 0xaa;
    } else {
        top = 0x89;
        height = 0xba;
    }
    Panel panel;
    panel.width = present_parameters.BackBufferWidth;
    panel.x = 0;
    panel.y = top;
    panel.height = SUMMARY_SHADE_FADE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = SUMMARY_SHADE_COLOR;
    panel.color_bottom_right = SUMMARY_SHADE_COLOR;
    panel.blended = 1;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    // @hack redundant: both panels repeat unchanged fields. this one also sets
    // corner colors with blending disabled
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = top + SUMMARY_SHADE_FADE;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = height;
    panel.blended = panel.blend = 0;
    panel.outline = 0;
    panel.color = SUMMARY_SHADE_COLOR;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    panel.x = 0;
    panel.y = height + top + SUMMARY_SHADE_FADE;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = SUMMARY_SHADE_FADE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = SUMMARY_SHADE_COLOR;
    panel.color_top_right = SUMMARY_SHADE_COLOR;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = SUMMARY_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    Sprite sprite;
    int image;
    if (summary->state != SAVE_SUMMARY_FAILED) {
        image = image_catalog_image(summary->picture, CATALOG_SAVE_IMAGE, 0);
    } else {
        image = image_catalog_image(SAVE_PICTURE_FAILED, CATALOG_SAVE_IMAGE, 0);
    }
    sprite_init(&sprite, image, 0xa4, 0xfa, SUMMARY_PICTURE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = scale;
    sprite_queue(&sprite);
    if (!summary->tournament && summary->story_chapter &&
        summary->state == SAVE_SUMMARY_USED) {
        sprite_init(&sprite, SAVE_STORY_MARK_IMAGE, 0xa4, 0xa7,
                    SUMMARY_PICTURE_ORDER + 2);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = scale;
        sprite_queue(&sprite);
    }
    if (summary->tournament && summary->whole_game_ranked &&
        summary->state == SAVE_SUMMARY_USED) {
        sprite_init(&sprite, RANKED_MARK_IMAGE, 0xa3, 0xf9,
                    SUMMARY_PICTURE_ORDER + 1);
        sprite.angle = TURN_RADIANS / 60;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = scale;
        sprite_queue(&sprite);
    }
    // inset the border to match the narrower widescreen picture
    float inset = (1.0F - scale) * SAVE_PICTURE_HALF_WIDTH;
    sprite_init(&sprite, SAVE_PICTURE_SIDE_IMAGE, float_to_int(inset) + 0x1f,
                0xa5, SUMMARY_PICTURE_ORDER + 1);
    sprite.alpha = pulse_level;
    sprite.scale_x = 2.0F;
    sprite_queue(&sprite);
    sprite.x = 0x109 - float_to_int(inset);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_PICTURE_END_IMAGE, float_to_int(inset) + 0x2b,
                0x99, SUMMARY_PICTURE_ORDER + 1);
    sprite.alpha = pulse_level;
    sprite.scale_x = scale;
    sprite.scale_y = 2.0F;
    sprite_queue(&sprite);
    sprite.y = 0x13b;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    if (summary->state != SAVE_SUMMARY_USED) {
        return result;
    }
    short y;
    if (!summary->tournament) {
        y = 0x99;
    } else {
        y = 0x89;
        sprite_init(&sprite, TOURNAMENT_PICTURE_IMAGE, 0x36, 0x95,
                    SUMMARY_ROW_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, TOURNAMENT_LABEL_IMAGE, 0x11f, 0x95,
                    SUMMARY_ROW_ORDER);
        sprite.scale_x = 0.8F;
        sprite.shade = 0.8F;
        sprite_queue(&sprite);
        sprite_init(&sprite, TOURNAMENT_LABEL_END_IMAGE, 0x176, 0x95,
                    SUMMARY_ROW_ORDER);
        sprite.scale_x = 0.8F;
        sprite.shade = 0.8F;
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_ROW_MARK_IMAGE, 0x194, 0x97,
                    SUMMARY_ROW_ORDER);
        sprite.scale_x = 0.8F;
        sprite.shade = 0.8F;
        sprite_queue(&sprite);
        Label name;
        label_init(&name, summary->name, 0x1a2, 0x99, SUMMARY_ROW_ORDER,
                   FONT_OTHER);
        // @hack redundant: label_init's anchor and scales stored again
        name.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        name.scale_y = 1.0F;
        name.scale_x = 1.0F;
        Vector box;
        label_measure(&box, &name);
        if (box.z > SAVE_ROW_WIDTH_MOST) {
            name.scale_x = (SAVE_ROW_WIDTH_MOST / box.z) * name.scale_x;
        }
        if (saves_text_shown) {
            label_draw(&name);
        }
        sprite_init(&sprite, SAVE_ROW_DIVIDER_IMAGE, 0x11c, 0xaf,
                    SUMMARY_ROW_ORDER);
        sprite.scale_x = SAVE_ROW_DIVIDER_SCALE;
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, SUMMARY_EDGE_IMAGE, 0, y + 1, SUMMARY_EDGE_ORDER);
    sprite.scale_x = present_parameters.BackBufferWidth / STRETCHED_IMAGE_SIZE;
    sprite.alpha = 0.5F;
    sprite_queue(&sprite);
    sprite_init(&sprite, SUMMARY_EDGE_IMAGE, 0, 0x14d, SUMMARY_EDGE_ORDER);
    sprite.scale_x = present_parameters.BackBufferWidth / STRETCHED_IMAGE_SIZE;
    sprite.alpha = 0.5F;
    sprite_queue(&sprite);
    char text[256];
    y = 0xb3;
    for (unsigned int row = 0; row < SAVE_SUMMARY_ROWS; row++) {
        sprite_init(&sprite, row_images[row], 0x11f, y, SUMMARY_ROW_ORDER);
        sprite.scale_x = 0.8F;
        sprite.shade = 0.8F;
        sprite_queue(&sprite);
        sprite_init(&sprite, SAVE_ROW_MARK_IMAGE, 0x194, y, SUMMARY_ROW_ORDER);
        sprite.scale_x = 0.8F;
        sprite.shade = 0.8F;
        sprite_queue(&sprite);
        // @hack redundant: state tested above too
        if (summary->state == SAVE_SUMMARY_USED) {
            const char *value;
            int font = FONT_OTHER;
            // @hack redundant: the last three rows restore the initial font
            switch (row) {
            case SAVE_ROW_NAME:
                if (!summary->tournament) {
                    if (summary->variant != CHAPTER_END) {
                        value = text_for(
                            TEXT_ID(VARIANT_NAME_GROUP, summary->variant),
                            text_language);
                    } else {
                        value = text_for(VARIANT_NAME_GROUP << TEXT_GROUP_SHIFT,
                                         text_language);
                    }
                    font = save_summary_font;
                } else {
                    unsigned char tournament = summary->tournament;
                    if (tournament >= TOURNAMENT_NAME_ROWS) {
                        tournament = 0;
                    }
                    value = tournament_names[tournament][text_language];
                    font = save_summary_font;
                }
                break;
            case SAVE_ROW_VALUE:
                if (summary->kind >= SAVE_VALUE_KIND_FIRST) {
                    // @bug memory: kinds above SAVE_VALUE_KIND_LAST index
                    // past save_value_texts into tournament_names and
                    // then save_kind_names
                    //
                    // @hack type: narrow the difference to unsigned short
                    // before indexing save_value_texts
                    value = save_value_texts[(
                        unsigned short)(summary->kind - SAVE_VALUE_KIND_FIRST)]
                                            [text_language];
                    font = save_summary_font;
                } else {
                    value = text_for(PICTURE_NAME_GROUP << TEXT_GROUP_SHIFT |
                                         summary->picture,
                                     text_language);
                    font = save_summary_font;
                }
                break;
            case SAVE_ROW_TIME: {
                unsigned short hours;
                unsigned short minutes;
                time_split(summary->play_time, &hours, &minutes, 0, 0);
                hours = true ? play_time_hours(hours, &minutes) : 0;
                unsigned short shown_minutes =
                    minutes > 59 ? play_time_minutes(minutes) : minutes;
                minutes = true ? shown_minutes : 0;
                sprintf(text, PLAY_TIME_FORMAT_TEXT, hours, minutes);
                value = text;
                font = FONT_OTHER;
                break;
            }
            case SAVE_ROW_DIFFICULTY: {
                // @bug logic: difficulties 3 and 4 are lowered to 2 in the
                // summary itself, and save_summary_difficulty_text reads 2 for
                // them until the next fill
                //
                // @hack type: binds the clamped byte to an int reference
                // before the store. a single store to summary->difficulty
                // drops the reference
                const int &held = (unsigned char)(summary->difficulty > 2
                                                      ? 2
                                                      : summary->difficulty);
                summary->difficulty = held;
                value = text_for(difficulty_texts[summary->difficulty],
                                 text_language);
                font = FONT_OTHER;
                break;
            }
            case SAVE_ROW_SCORE:
                sprintf(text, NUMBER_FORMAT_TEXT, summary->score);
                value = text;
                font = FONT_OTHER;
                break;
            }
            Label label;
            label_init(&label, value, 0x1a2, y + 4, SUMMARY_ROW_ORDER, font);
            // @hack redundant: label_init's anchor and scales stored again
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            label.scale_y = 1.0F;
            label.scale_x = 1.0F;
            Vector box;
            label_measure(&box, &label);
            if (box.z > SAVE_ROW_WIDTH_MOST) {
                label.scale_x = (SAVE_ROW_WIDTH_MOST / box.z) * label.scale_x;
            }
            if (font == FONT_FULL_WIDTH) {
                label.place.y += save_row_y_offset;
            }
            if (saves_text_shown) {
                label_draw(&label);
            }
        }
        if (row < SAVE_SUMMARY_ROWS - 1) {
            sprite_init(&sprite, SAVE_ROW_DIVIDER_IMAGE, 0x11c, y + 0x1a,
                        SUMMARY_ROW_ORDER);
            sprite.scale_x = SAVE_ROW_DIVIDER_SCALE;
            sprite_queue(&sprite);
        }
        y += 0x1e;
    }
    // @hack redundant: state tested above too
    if (summary->state == SAVE_SUMMARY_USED) {
        life_meter_draw(summary->slot_2_item, summary->health,
                        summary->health_max, summary->points,
                        summary->points_max);
    }
    return result;
}

#define BAR_BLACK 0x7f000000
#define BAR_GOLD 0x7fbfa640 // the rules
#define BAR_IMAGE_GOLD 0xffbfa640
#define BAR_SECOND_IMAGE_GOLD 0x80bfa640

int saves_message_bar_step_draw(PromptRequest *request)
{
    int result =
        saves_message_transition_step(&saves_message_transition, request);
    int height = present_parameters.BackBufferHeight;
    Panel panel;
    panel_fill_queue(&panel, 0, height, present_parameters.BackBufferWidth,
                     SAVES_BAR_HEIGHT, BAR_BLACK,
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, SAVES_BAR_RULE_X, height - SAVES_BAR_HEIGHT,
                     SAVES_BAR_RULE_WIDTH, SAVES_BAR_RULE_HEIGHT, BAR_GOLD,
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - SAVES_BAR_HEIGHT, SAVES_BAR_TAB_WIDTH,
                     SAVES_BAR_TAB_HEIGHT, BAR_BLACK,
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - SAVES_BAR_TAB_LINE_RISE,
                     SAVES_BAR_TAB_WIDTH, SAVES_BAR_RULE_HEIGHT, BAR_BLACK,
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, SAVES_BAR_TAB_RULE_Y, SAVES_BAR_TAB_WIDTH,
                     SAVES_BAR_RULE_HEIGHT, BAR_GOLD,
                     ANCHOR(ANCHOR_START, ANCHOR_START));
    Sprite sprite;
    sprite_init(&sprite, SAVES_BAR_IMAGE, SAVES_BAR_TAB_WIDTH,
                SAVES_BAR_TAB_RULE_Y, 0x1cc);
    sprite.color = BAR_IMAGE_GOLD;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVES_BAR_SECOND_IMAGE, SAVES_BAR_SECOND_IMAGE_X,
                SAVES_BAR_SECOND_IMAGE_Y, 0x1cd);
    // @hack redundant: the alpha set to the 1 sprite_init gives it
    sprite.alpha = 1.0F;
    sprite.color = BAR_SECOND_IMAGE_GOLD;
    sprite_queue(&sprite);
    Label label;
    if (!(request->message == SAVES_ASK_LOAD_TEXT_ID ||
          request->message == SAVES_ASK_SAVE_NEW_TEXT_ID ||
          request->message == SAVES_ASK_SAVE_OVER_TEXT_ID ||
          request->message == SAVES_EMPTY_TEXT_ID)) {
        const char *text = text_for(PICK_PROMPT_TEXT_ID, text_language);
        if (text) {
            label_init(&label, text, SAVES_BAR_PROMPT_X, SAVES_BAR_PROMPT_Y,
                       0x1d6, FONT_OTHER);
            label.scale_x = label.scale_y = 0.75F;
            label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
            label.alpha = 0.9F;
            label_draw(&label);
        }
    }
    if (request->message || saves_message.id) {
        int fading;
        // @hack type: casts request->message to unsigned short for the switch.
        // switch (request->message) drops the cast
        switch ((unsigned short)request->message) {
        case SAVES_ASK_LOAD_TEXT_ID:
        case SAVES_ASK_SAVE_NEW_TEXT_ID:
        case SAVES_ASK_SAVE_OVER_TEXT_ID:
        case SAVES_EMPTY_TEXT_ID:
            fading = message_bar_show(&saves_message, request->message);
            if (!fading) {
                fading = result;
            }
            break;
        default:
            if (saves_message.id == SAVES_ASK_LOAD_TEXT_ID ||
                saves_message.id == SAVES_ASK_SAVE_NEW_TEXT_ID ||
                saves_message.id == SAVES_ASK_SAVE_OVER_TEXT_ID ||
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
            } else {
                if (saves_message.steps) {
                    --saves_message.steps;
                    if (saves_message.steps < MESSAGE_BAR_FADE_STEPS) {
                        saves_message.fade = saves_message.steps *
                                             (1.0F / MESSAGE_BAR_FADE_STEPS);
                    } else if (saves_message.steps >=
                               MESSAGE_BAR_SHOW_STEPS -
                                   MESSAGE_BAR_FADE_STEPS) {
                        // @hack type: routes the steps gone through a short on
                        // the way to float. the unsigned difference can
                        // convert directly
                        saves_message.fade = (short)(MESSAGE_BAR_SHOW_STEPS -
                                                     saves_message.steps) *
                                             (1.0F / MESSAGE_BAR_FADE_STEPS);
                    }
                    result = 1;
                } else if (saves_message.id) {
                    saves_message.steps = 0;
                    saves_message.id = 0;
                }
                // @hack type: compares the message as an unsigned short rather
                // than as request->message itself
                if (request->message &&
                    saves_message.id != (unsigned short)request->message) {
                    saves_message.id = request->message;
                    saves_message.steps = MESSAGE_BAR_SHOW_STEPS;
                    saves_message.fade = 0.0F;
                }
            }
            fading = result;
            break;
        }
        const char *text = text_for(saves_message.id, text_language);
        if (text) {
            label_init(&label, text, SAVES_BAR_MESSAGE_X, SAVES_BAR_MESSAGE_Y,
                       0x1e0, save_summary_font);
            // @hack redundant: label_init already anchors the top left
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            label.alpha = saves_message.fade;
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

#define SAVES_MOVE_STEPS 10
// after the screen closes, hold black for 20 steps and fade back in over the
// next 20
#define BLACK_LIFT_STEPS 20

int saves_screen_transition_step(Transition *transition,
                                 const PageRequest *request)
{
    int result = 0;
    switch (request->state) {
    case TRANSITION_ENTER: {
        saves_transition_reset(transition);
        transition->kind = TRANSITION_ENTER;
        transition->remaining = SAVES_MOVE_STEPS;
        hud_shown = 0;
        corner_icons_reset();
        life_meter_layout = LIFE_METER_SAVES;
        caption_close();
        prompt_close();
        main_box_close();
        screen_tint_stop(0);
        screen_tint_stop(1);
        screen_tint_stop(2);
        screen_tint_start(0, SCREEN_TINT_BLACK, SAVES_MOVE_STEPS, 0xff, 0, 0);
        screen_tint_fade_to(0, SAVES_MOVE_STEPS, 0);
        // @hack type: casts language to unsigned char for this test. language
        // == LANGUAGE_JAPANESE needs no cast
        unsigned char shown_language;
        if ((unsigned char)language == LANGUAGE_JAPANESE) {
            shown_language = TEXT_JAPANESE;
        } else {
            shown_language = TEXT_OTHER;
        }
        text_language = shown_language;
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        menu_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            menu_font = FONT_FULL_WIDTH;
        }
        save_summary_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            unsigned short key = CHAPTER_SCREEN_KEY;
            key_slots_take(1, &key, KEY_SLOT_UNNAMED);
            save_summary_font = FONT_FULL_WIDTH;
        }
        break;
    }
    case TRANSITION_LEAVE:
        transition->kind = TRANSITION_LEAVE;
        transition->remaining = SAVES_MOVE_STEPS;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, SAVES_MOVE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
        result = 1;
        if (transition->remaining == 1) {
            hud_level_rest(1.0F);
            life_meter_layout = LIFE_METER_SAVES;
        }
        break;
    case TRANSITION_LEAVE:
        result = 1;
        if (transition->remaining == 0) {
            hud_level_rest(0.0F);
            hud_shown = 1;
            life_meter_layout = LIFE_METER_PLAY;
            saves_screen_reset();
            screen_tint_start(0, SCREEN_TINT_BLACK, BLACK_LIFT_STEPS, 0xff, 0,
                              0);
            screen_tint_fade_to(0, BLACK_LIFT_STEPS, 0);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
            screen_tints[0].delay = BLACK_LIFT_STEPS;
            saves_screen_release();
        }
        break;
    }
    if (transition->kind) {
        if (transition->remaining) {
            transition->remaining--;
        } else {
            result = 0;
            if (transition->kind == TRANSITION_LEAVE) {
                transition->kind = 0;
            } else {
                saves_transition_reset(transition);
            }
        }
    }
    return result;
}
