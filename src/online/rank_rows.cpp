// the rows of the ranks page, and the board's name over them

#include <stdio.h>
#include "game/frame.h"
#include "math/vector.h"
#include "menu/tween.h"
#include "online/live.h"
#include "online/rankings.h"
#include "online/screen.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/vertex.h"
#include "save/system_save.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "online/rank_rows/text.inc"
#include "online/rank_rows/values.inc"

// how far below a row's top the middles of its text and of its emblem lie
#define ROW_TEXT_DROP 14
#define ROW_EMBLEM_DROP 12
#define ROW_SEPARATOR_X 199 // its middle, between the rank and the emblem
// a row's band, and the red over the player's row
#define BAND_X 65
#define BAND_WIDTH 585

void rank_row_emblem_queue(unsigned int emblem, int y);
void rank_row_name_draw(short y, const char *name);
void rank_row_score_draw(short y, int score);

// nothing writes these two
short board_heading_y = BOARD_HEADING_Y_INITIAL; // its middle
float board_heading_scale = BOARD_HEADING_SCALE_INITIAL;

void online_board_heading_draw(int board)
{
    Label label;
    label_init(&label,
               text_for(TEXT_ID(ONLINE_TEXT_GROUP, board + BOARD_NAME_ID_FIRST),
                        text_language),
               present_parameters.BackBufferWidth / 2, board_heading_y,
               ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.scale_x = board_heading_scale;
    label.scale_y = board_heading_scale;
    label_draw(&label);
}

#define RANK_X 151 // its middle

void rank_row_rank_draw(short y, int rank)
{
    Label label;
    char text[256];
    sprintf(text, NUMBER_FORMAT_TEXT, rank);
    label_init(&label, text, RANK_X, y, ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label_draw(&label);
}

void rank_row_draw(const RankingEntry *row, int y)
{
    char name[256];
    char *to = name;
    const WCHAR *from = row->name;
    while ((*to++ = (char)*from++) != 0) {
    }
    short text_y = y + ROW_TEXT_DROP;
    rank_row_rank_draw(text_y, row->rank);
    Label label;
    label_init(&label, RANK_SEPARATOR_TEXT, ROW_SEPARATOR_X, text_y,
               ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label_draw(&label);
    rank_row_emblem_queue(row->emblem, y + ROW_EMBLEM_DROP);
    rank_row_name_draw(text_y, name);
    rank_row_score_draw(text_y, row->score);
}

// the rules in place of the rank and of the score
#define RANK_RULE_LEFT 126
#define RANK_RULE_RIGHT 158
#define SCORE_RULE_LEFT 546
#define SCORE_RULE_RIGHT 610
#define RULE_DROP 11 // how far below the row's top they lie

void rank_row_own_draw(int y)
{
    Vector yellow = {255.0F, 255.0F, 0.0F, online_light * 255.0F};
    vector_copy(&label_color, &yellow);
    short rule_y = y + RULE_DROP;
    ScreenLine rule;
    int color = D3DCOLOR_ARGB((int)yellow.w, (int)yellow.x, (int)yellow.y,
                              (int)yellow.z);
    screen_line_set(&rule, RANK_RULE_LEFT, rule_y, RANK_RULE_RIGHT, rule_y,
                    color, 2);
    rule.order = ONLINE_TEXT_ORDER;
    quad_queue_line(&quad_queue, &rule);
    short text_y = y + ROW_TEXT_DROP;
    Label label;
    label_init(&label, RANK_SEPARATOR_TEXT, ROW_SEPARATOR_X, text_y,
               ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label_draw(&label);
    rank_row_emblem_queue(system_save.emblem, y + ROW_EMBLEM_DROP);
    rank_row_name_draw(text_y, online_logon_user_name());
    // @hack redundant: the colour is packed already
    color = D3DCOLOR_ARGB((int)yellow.w, (int)yellow.x, (int)yellow.y,
                          (int)yellow.z);
    screen_line_set(&rule, SCORE_RULE_LEFT, rule_y, SCORE_RULE_RIGHT, rule_y,
                    color, 2);
    rule.order = ONLINE_TEXT_ORDER;
    quad_queue_line(&quad_queue, &rule);
    label_color_reset();
}

#define HIGHLIGHT_ROW_HEIGHT 24
// the height of the fade above the row, and of the one below it
#define HIGHLIGHT_FADE_HEIGHT 9

void rank_row_highlight_queue(short y)
{
    float pulse = pulse_between(online_page_steps, steps_per_second, 0, 128);
    Vector red_color = {255.0F, 0.0F, 0.0F, pulse * online_light * 179.0F};
    // the fade above the row, the fade below it, and the row itself
    Panel panel;
    panel.x = BAND_X;
    panel.y = y - HIGHLIGHT_FADE_HEIGHT;
    panel.width = BAND_WIDTH;
    panel.height = HIGHLIGHT_FADE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    unsigned int red = color_from_vector(&red_color);
    panel.color_bottom_left = red;
    panel.color_bottom_right = red;
    panel.blended = 1;
    panel.order = ONLINE_PULSE_ORDER;
    panel.blend = QUAD_BLEND_ADD_ALPHA;
    panel_queue(&panel);
    // @hack redundant: the second and third panels repeat unchanged fields. the
    // third sets corner colors with blending disabled
    panel.x = BAND_X;
    panel.y = y + HIGHLIGHT_ROW_HEIGHT;
    panel.width = BAND_WIDTH;
    panel.height = HIGHLIGHT_FADE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.outline = 0;
    panel.color = red;
    panel.color_top_right = red;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = ONLINE_PULSE_ORDER;
    panel.blend = QUAD_BLEND_ADD_ALPHA;
    panel_queue(&panel);
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = BAND_X;
    panel.y = y;
    panel.width = BAND_WIDTH;
    panel.height = HIGHLIGHT_ROW_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blended = 0;
    panel.outline = 0;
    panel.color = red;
    panel.order = ONLINE_PULSE_ORDER;
    panel.blend = QUAD_BLEND_ADD_ALPHA;
    panel_queue(&panel);
}

#define ROW_BAND_HEIGHT 28
// the line along the band's top, and how far above the band it starts
#define BAND_LINE_IMAGE 0x38d
#define BAND_LINE_IMAGE_WIDTH 512.0F
#define BAND_LINE_RISE 2

void rank_row_band_queue(short y)
{
    Vector black = {0.0F, 0.0F, 0.0F, online_light * 128.0F};
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = BAND_X;
    panel.y = y;
    panel.width = BAND_WIDTH;
    panel.height = ROW_BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.order = ONLINE_PANEL_ORDER;
    panel_queue(&panel);
    Sprite line;
    sprite_init(&line, BAND_LINE_IMAGE, BAND_X, y - BAND_LINE_RISE,
                ONLINE_TEXT_ORDER);
    line.scale_x = BAND_WIDTH / BAND_LINE_IMAGE_WIDTH;
    sprite_queue(&line);
}

#define MARK_IMAGE 0x3b0
#define MARK_X 98 // its middle

void rank_row_mark_queue(int y)
{
    Sprite mark;
    sprite_init(&mark, MARK_IMAGE, MARK_X, y + ROW_TEXT_DROP,
                ONLINE_TEXT_ORDER);
    mark.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&mark);
}

#define EMBLEM_IMAGE 0x3cf // emblem 0's. the others follow it
#define EMBLEM_X 228 // its middle

void rank_row_emblem_queue(unsigned int emblem, int y)
{
    if (emblem < EMBLEMS) {
        Sprite image;
        sprite_init(&image, EMBLEM_IMAGE + emblem, EMBLEM_X, y,
                    ONLINE_TEXT_ORDER);
        image.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite_queue(&image);
    }
}

#define NAME_X 254 // its left
#define NAME_WIDTH 259.0F // a wider name is narrowed to this

void rank_row_name_draw(short y, const char *name)
{
    Label label;
    Vector box;
    label_init(&label, name, NAME_X, y, ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label_measure(&box, &label);
    if (box.z > NAME_WIDTH) {
        float narrow = NAME_WIDTH / box.z;
        label.scale_x *= narrow;
    }
    label_draw(&label);
}

#define SCORE_RIGHT 643
#define SCORE_WIDTH 120.0F // a wider score is narrowed to this

void rank_row_score_draw(short y, int score)
{
    Label label;
    char text[256];
    Vector box;
    sprintf(text, NUMBER_FORMAT_TEXT, score);
    label_init(&label, text, SCORE_RIGHT, y, ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
    label_measure(&box, &label);
    if (box.z > SCORE_WIDTH) {
        float narrow = SCORE_WIDTH / box.z;
        label.scale_x *= narrow;
    }
    label_draw(&label);
}
