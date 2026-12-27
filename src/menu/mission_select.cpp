// mission select steps and picks, plus drawing for the wheel and the
// difficulty menu

#include <d3d8types.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "game/boot.h"
#include "game/difficulty.h"
#include "game/frame.h"
#include "game/mode.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/float.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/entry_menu.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/menu_text.h"
#include "menu/mission_select.h"
#include "menu/player_set_select.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "menu/wheel_cursor.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/main.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/mission_select/text.inc"
#include "menu/mission_select/values.inc"

#define MISSION_SELECT_OPEN_STEPS 20
// grid opacity gained per opening step
#define MISSION_SELECT_STEP_ALPHA (1.0F / MISSION_SELECT_OPEN_STEPS)
// the steps from a pick to the start of the close
#define MISSION_SELECT_PICK_STEPS 20

// the flash of the screen at a pick: a shade preset, and its steps
#define MISSION_PICK_SHADE_PRESET 2
#define MISSION_PICK_SHADE_RISE 2
#define MISSION_PICK_SHADE_HOLD 1
#define MISSION_PICK_SHADE_FALL 16

#define MISSION_ROW_ORDER 0x1c2
#define MISSION_CURSOR_ORDER 0x1c6
// draw order for the prompt and the sum of the best scores
#define MISSION_TEXT_ORDER 0x1e2

void mission_select_draw(MissionSelect *select);
void mission_select_open(MissionSelect *select);
void mission_select_step(MissionSelect *select);
void __stdcall mission_top_mark_queue(short x, short y, unsigned short order,
                                      float scale, float alpha);
void __stdcall mission_mark_queue(unsigned char difficulty, short x, short y,
                                  unsigned short order, float scale,
                                  float alpha);
void __stdcall mission_rows_draw(MissionSelect *select);
void __stdcall mission_row_draw(MissionSelect *select, unsigned int row,
                                short y, float alpha);
void __stdcall mission_last_row_draw(MissionSelect *select, short y,
                                     float alpha);
void __stdcall mission_row_title_draw(int row, short y, float alpha);
void screen_darken_queue(float alpha);
void __stdcall mission_difficulty_menu_draw(MissionSelect *select, float alpha);
void __stdcall best_total_sum_draw(float alpha);
float mission_select_grid_alpha(MissionSelect *select);
float mission_select_menu_alpha(MissionSelect *select);
void __stdcall mission_select_choose_update(MissionSelect *select,
                                            unsigned char port);
void __stdcall mission_difficulty_menu_update(MissionSelect *select,
                                              unsigned char port);

// by difficulty. nothing reads the images of 0 and DIFFICULTY_TOP
extern const int mission_mark_images[DIFFICULTIES] = {
#include "menu/mission_select/mission_mark_images.inc"
};

#ifdef NGB_ARM64
#define UNREAD_CHAR char16_t
#else
#define UNREAD_CHAR wchar_t
#endif
extern const UNREAD_CHAR unread_3e9cfc[] = UNREAD_TEXT;

unsigned char mission_grid[MISSIONS] = {
#include "menu/mission_select/mission_grid.inc"
};

short best_total_y = BEST_TOTAL_Y_INITIAL;
short best_total_x = BEST_TOTAL_X_INITIAL;
short best_total_title_dx = BEST_TOTAL_TITLE_DX_INITIAL;
float best_total_scale = BEST_TOTAL_SCALE_INITIAL;

short mission_row_title_y = MISSION_ROW_TITLE_Y_INITIAL;
short mission_row_title_x = MISSION_ROW_TITLE_X_INITIAL;
float mission_row_title_scale = MISSION_ROW_TITLE_SCALE_INITIAL;

// the last row's width on a widescreen, as a share of its width at 4:3
float mission_last_row_wide_scale = MISSION_LAST_ROW_WIDE_SCALE_INITIAL;

short mission_rows_y = MISSION_ROWS_Y_INITIAL;

// a row's alpha, at a distance in rows from the middle, is
// 1 - distance / 2 * (1 + mission_row_fade), and at least 0
float mission_row_fade = MISSION_ROW_FADE_INITIAL;

int mission_row_height = MISSION_ROW_HEIGHT_INITIAL; // in pixels

// multiply the mission scale by this factor to size the mark. apply the
// resulting scale to its offsets from the mission center
float mission_mark_scale = MISSION_MARK_SCALE_INITIAL;
short mission_mark_offset_y = MISSION_MARK_OFFSET_Y_INITIAL;
short mission_mark_offset_x = MISSION_MARK_OFFSET_X_INITIAL;

// DIFFICULTY_TOP's mark. its scale is a share of the mission's too, but its
// offsets are at the mission's scale
short mission_top_mark_offset_y = MISSION_TOP_MARK_OFFSET_Y_INITIAL;
short mission_top_mark_offset_x = MISSION_TOP_MARK_OFFSET_X_INITIAL;
float mission_top_mark_scale = MISSION_TOP_MARK_SCALE_INITIAL;

static inline int mission_row_headed_for(MissionSelect *select)
{
    return mission_select_rebuilt(select)->rows.next();
}

// queue the mark for the highest difficulty cleared on this mission. skip
// missions the player has yet to clear
static inline void mission_best_mark_queue(int mission, short x, short y,
                                           unsigned short order, float scale,
                                           float alpha)
{
    if (mission < MISSIONS) {
        unsigned char best = system_save.mission_difficulty_best[mission];
        if (best <= DIFFICULTY_TOP) {
            if (best == DIFFICULTY_TOP) {
                mission_top_mark_queue(x, y, order, scale, alpha);
            } else if (best >= 1) {
                mission_mark_queue(best, x, y, order, scale, alpha);
            }
        }
    }
}

// cursor opacity cycles between half and full strength every steps_per_second
// frames
static inline float mission_cursor_alpha(float alpha)
{
    return ((sin((float)system_state.frame_count / steps_per_second *
                 TURN_RADIANS) +
             1.0F) *
                0.25F +
            0.5F) *
           alpha;
}

// start select's change to phase
static inline void mission_select_head(MissionSelect *select, int phase)
{
    select->next_phase = phase;
    select->phase_steps = mission_phase_steps[select->phase][phase];
}

void mission_select_run(MissionSelect *select)
{
    mission_select_open(select);
    while (select->phase != select->next_phase ||
           select->phase != MISSION_SELECT_CLOSED) {
        mission_select_step(select);
        mission_select_draw(select);
        task_leave(1);
    }
}

// the steps a move of the wheel takes after a press, and after a hold
#define MISSION_CURSOR_PRESS_STEPS 10
#define MISSION_CURSOR_HOLD_STEPS 8

#define MISSION_BAR_IMAGE 0x7cf
#define MISSION_BAR_SECOND_IMAGE 0x7d0

#define DIFFICULTY_LABEL_TEXT_ID 1 // difficulty 0's. the others follow
#define DIFFICULTY_LABELS_MIDDLE 0xf0 // the y of the column's middle

MissionSelect::MissionSelect()
    : unk_0(0), unk_4(0), phase(MISSION_SELECT_CLOSED),
      next_phase(MISSION_SELECT_CLOSED), phase_steps(0), ticker(4, 0.8F),
      bar(MISSION_BAR_IMAGE, MISSION_BAR_SECOND_IMAGE, 0x40), prompt(4, 0x19f),
      rows(PAD_WAY_DOWN, PAD_WAY_UP, 0, MISSION_CURSOR_PRESS_STEPS,
           MISSION_CURSOR_HOLD_STEPS),
      difficulty_menu(difficulties, DIFFICULTIES, DIFFICULTY_LABEL_TEXT_ID,
                      DIFFICULTY_LABELS_MIDDLE),
      closing_phase(MISSION_SELECT_CHOOSING), closing_steps(0)
{
    // nothing reads these unlocks. mission_select_choose_update turns every
    // entry but 0 on or off itself, and entry 0 stays off
    for (int i = 0; i < DIFFICULTIES; i++) {
        difficulties[i].unlock = i + UNLOCK_DIFFICULTIES;
    }
}

#define MISSION_BAR_ORDER 0x1e0
#define MISSION_TICKER_ORDER 0x1e1
#define MISSION_SHADE_ORDER 0x1ea

void mission_select_draw(MissionSelect *select)
{
    mission_rows_draw(select);
    best_total_sum_draw(mission_select_grid_alpha(select));
    screen_darken_queue(mission_select_menu_alpha(select));
    mission_difficulty_menu_draw(select, mission_select_menu_alpha(select));
    ticker_text_step(&select->ticker);
    {
        NumberText best;
        best.value = system_save.mission_best_scores[select->ticker.value];
        ticker_text_draw(&select->ticker, mission_select_grid_alpha(select),
                         MISSION_TICKER_ORDER, &best);
    }
    bottom_bar_queue(&select->bar, mission_select_grid_alpha(select),
                     MISSION_BAR_ORDER);
    fading_line_step(&select->prompt);
    fading_line_draw(&select->prompt, mission_select_grid_alpha(select),
                     MISSION_TEXT_ORDER);
    screen_shade.order = MISSION_SHADE_ORDER;
    screen_shade.bucket = DRAW_LAST;
    screen_shade.tracks_only = 1;
}

void MissionSelect::cursor_put(int mission)
{
    column.changed = 0;
    column.low = 0;
    column.high = MISSION_GRID_COLUMNS - 1;
    column.value = 0;
    rows.clear();
    rows.set(0);
    rows.set_last(MISSION_LAST_ROW);
    MissionSelect *again = mission_select_rebuilt(this);
    for (int i = 0; i < MISSIONS; i++) {
        if (mission_grid[i] == mission) {
            // @hack type: use an unsigned divisor in place of int
            column.value = i % (unsigned int)MISSION_GRID_COLUMNS;
            again->rows.set(i / (unsigned int)MISSION_GRID_COLUMNS);
            return;
        }
    }
}

#define MISSION_SELECT_BANNER_IMAGE 0x765
#define MISSION_SELECT_BANNER_INSET 130

void mission_select_open(MissionSelect *select)
{
    select->phase = MISSION_SELECT_CLOSED;
    select->next_phase = MISSION_SELECT_CHOOSING;
    select->phase_steps = MISSION_SELECT_OPEN_STEPS;
    if (mode_left == MODE_PLAY_END || mode_left == MODE_10) {
        screen_tint_stop(0);
        screen_tint_stop(1);
        screen_tint_stop(2);
        progress_state_rise(&backdrop.progress.state);
        music_play(FRONT_END_MUSIC);
        if (language == LANGUAGE_JAPANESE) {
            unsigned short keys[1] = {FRONT_END_KEY};
            key_slots_take(1, keys, KEY_SLOT_UNNAMED);
        }
    }
    select->ticker.font = FONT_OTHER;
    select->ticker.next_font = FONT_OTHER;
    select->ticker.value = 0;
    select->ticker.next_value = 0;
    select->ticker.count = 0;
    select->prompt.id = 0;
    select->prompt.next_id = 0;
    select->prompt.count = 0;
    mission_select_texts_update(select);
    BannerImages images = {MISSION_SELECT_BANNER_IMAGE, BANNER_BACK_IMAGE,
                           BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                           BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, MISSION_SELECT_BANNER_INSET);
    select->closing_steps = 0;
    select->closing_phase = MISSION_SELECT_CHOOSING;
}

#define MISSION_SELECT_MUSIC_FADE_FRAMES 20

void mission_select_step(MissionSelect *select)
{
    if (select->phase == select->next_phase) {
        if (select->closing_steps == 0) {
            switch (select->phase) {
            case MISSION_SELECT_CHOOSING:
                mission_select_choose_update(select, player_pads[0]);
                break;
            case MISSION_SELECT_DIFFICULTY:
                mission_difficulty_menu_update(select, player_pads[0]);
                break;
            }
        } else if (--select->closing_steps == 0) {
            switch (select->closing_phase) {
            case MISSION_SELECT_DIFFICULTY:
                entry_labels_close(&select->difficulty_menu.labels,
                                   ENTRY_FADE_SQUARE);
                cursor_mark_start(&select->difficulty_mark);
                break;
            }
            progress_state_fall(&backdrop.progress.state);
            music_fade(0, FADE_FROM_CURRENT, MISSION_SELECT_MUSIC_FADE_FRAMES);
            // @hack spelling: mission_select_leave_to is written out here,
            // storing next_mode after the phase, rather than called
            mission_select_head(select, MISSION_SELECT_CLOSED);
            next_mode = MODE_MISSION_PLAY;
            progress_state_fall(&menu_banner.progress.state);
        }
    }
    if (select->phase_steps == 0) {
        select->phase = select->next_phase;
    } else {
        select->phase_steps--;
    }
}

unsigned char mission_select_mission_at_cursor(MissionSelect *select)
{
    MissionSelect *again = mission_select_rebuilt(select);
    if (select->rows.next() == MISSION_LAST_ROW) {
        return mission_grid_at(again->rows.current(), 0);
    }
    return mission_grid_at(again->rows.current(), select->column.value);
}

// the top mark has two layers, each with its own backing image
#define TOP_MARK_UPPER_IMAGE 0x768
#define TOP_MARK_UPPER_BACK_IMAGE 0x769
#define TOP_MARK_LOWER_IMAGE 0x76a
#define TOP_MARK_LOWER_BACK_IMAGE 0x767
// the upper pair's offset right and up from the lower, in pixels at scale 1
#define TOP_MARK_UPPER_DX 35.0F
#define TOP_MARK_UPPER_RISE 33.0F

void __stdcall mission_top_mark_queue(short x, short y, unsigned short order,
                                      float scale, float alpha)
{
    Sprite sprite;
    x += (int)(mission_top_mark_offset_x * scale);
    y += (int)(mission_top_mark_offset_y * scale);
    scale = mission_top_mark_scale * scale;
    int dx = float_to_int(scale * TOP_MARK_UPPER_DX);
    int dy = -float_to_int(scale * TOP_MARK_UPPER_RISE);
    sprite_init(&sprite, TOP_MARK_UPPER_IMAGE, x + dx, y + dy, order + 3);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.scale_y = scale;
    sprite.scale_x = scale;
    sprite_queue(&sprite);
    sprite_init(&sprite, TOP_MARK_UPPER_BACK_IMAGE, x + dx, y + dy, order + 2);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.scale_y = scale;
    sprite.scale_x = scale;
    sprite_queue(&sprite);
    sprite_init(&sprite, TOP_MARK_LOWER_IMAGE, x, y, order + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.scale_y = scale;
    sprite.scale_x = scale;
    sprite_queue(&sprite);
    sprite_init(&sprite, TOP_MARK_LOWER_BACK_IMAGE, x, y, order);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha * 0.5F;
    sprite.scale_y = scale;
    sprite.scale_x = scale;
    sprite_queue(&sprite);
}

// difficulty must be 1 to 3
void __stdcall mission_mark_queue(unsigned char difficulty, short x, short y,
                                  unsigned short order, float scale,
                                  float alpha)
{
    Sprite sprite;
    float size = mission_mark_scale * scale;
    sprite_init(&sprite, mission_mark_images[difficulty],
                x + (int)(mission_mark_offset_x * size),
                y + (int)(mission_mark_offset_y * size), order + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.scale_y = size;
    sprite.scale_x = size;
    sprite_queue(&sprite);
}

#define MISSION_ROWS_EITHER_SIDE 3

void __stdcall mission_rows_draw(MissionSelect *select)
{
    float grid_alpha = mission_select_grid_alpha(select);
    MissionSelect *carried = select;
    unsigned int i = 0;
    while (i < MISSION_ROWS) {
        int distance = i - carried->rows.current();
        MissionSelect *again = mission_select_rebuilt(carried);
        select = distance == 0 ? again : carried;
        float turned = again->rows.offset();
        int shift = (int)(mission_row_height * turned);
        int y = mission_row_height * distance - shift;
        // the row's distance from the middle, in units of two rows
        float offset = (float)y / (float)(mission_row_height * 2);
        float away = offset >= 0.0F ? offset : -offset;
        float near = 1.0F - away;
        float unclamped = (near - 1.0F) * mission_row_fade + near;
        float fade = 0.0F;
        if (!(0.0F > unclamped)) {
            fade = unclamped;
        }
        y += mission_rows_y;
        if (abs(distance) <= MISSION_ROWS_EITHER_SIDE) {
            // @hack type: compute the product in double precision even though
            // float is sufficient
            float alpha = (float)((double)fade * grid_alpha);
            if (i == MISSION_LAST_ROW) {
                mission_last_row_draw(select, y, alpha);
            } else {
                mission_row_draw(select, i, y, alpha);
            }
            mission_row_title_draw(i, y, alpha);
        }
        i++;
        carried = again;
    }
}

// the pixels from one column's middle to the next
#define MISSION_COLUMN_PITCH 124
#define MISSION_SCALE 0.8F
// the scale of the cursor and of its mission, as a share of MISSION_SCALE
#define MISSION_CURSOR_SCALE 1.2F

#define MISSION_IMAGE 0x76b // plus the mission
#define MISSION_LOCKED_IMAGE 0x7d4
#define MISSION_OVER_IMAGE 0x7d3 // drawn over either
#define MISSION_CURSOR_IMAGE 0x7d1

void __stdcall mission_row_draw(MissionSelect *select, unsigned int row,
                                short y, float alpha)
{
    // @hack redundant: missions and i given values that nothing reads
    unsigned char *missions = 0;
    unsigned int i = 0;
    float stretch =
        (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN) ? 0.8F : 1.0F;
    // @hack spelling: middle sits 2 pixels left of the screen middle, and each
    // column adds the 2 pixels back. x could be written as (i - 2) pitches from
    // the screen middle
    int middle = present_parameters.BackBufferWidth / 2 - 2;
    missions = &mission_grid[row * MISSION_GRID_COLUMNS];
    for (i = 0; i < MISSION_GRID_COLUMNS; i++) {
        short x =
            middle + i * MISSION_COLUMN_PITCH - (2 * MISSION_COLUMN_PITCH - 2);
        int mission = missions[i];
        int image = mission_state(mission) == MISSION_STATE_LOCKED
                        ? MISSION_LOCKED_IMAGE
                        : MISSION_IMAGE + mission;
        Sprite sprite;
        sprite_init(&sprite, image, x, y, MISSION_ROW_ORDER);
        sprite.scale_y = MISSION_SCALE;
        sprite.alpha = alpha;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = stretch * MISSION_SCALE;
        if (row != MISSION_LAST_ROW && row == mission_row_headed_for(select) &&
            i == select->column.value) {
            // @hack redundant: row has passed this test above
            if (row == mission_row_headed_for(select)) {
                sprite.scale_y *= MISSION_CURSOR_SCALE;
                sprite.scale_x *= MISSION_CURSOR_SCALE;
                sprite.order = MISSION_CURSOR_ORDER;
            }
            Sprite cursor;
            sprite_init(&cursor, MISSION_CURSOR_IMAGE, x, y, sprite.order + 2);
            cursor.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            cursor.scale_y = sprite.scale_y;
            cursor.scale_x = sprite.scale_x;
            cursor.alpha = mission_cursor_alpha(alpha);
            sprite_queue(&cursor);
        }
        sprite_queue(&sprite);
        sprite.order++;
        sprite.image = MISSION_OVER_IMAGE;
        sprite_queue(&sprite);
        // @hack redundant: missions[i] is read again though mission holds it
        mission_best_mark_queue(missions[i], x, y, sprite.order, sprite.scale_y,
                                alpha);
    }
}

#define MISSION_LAST_MARK_WIDE_X 530
#define MISSION_LAST_MARK_X 608

#define MISSION_LAST_ROW_IMAGE 0x7d5
#define MISSION_LAST_ROW_LOCKED_IMAGE 0x7d6
#define MISSION_LAST_ROW_CURSOR_IMAGE 0x7d2

void __stdcall mission_last_row_draw(MissionSelect *select, short y,
                                     float alpha)
{
    float stretch = (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN)
                        ? mission_last_row_wide_scale
                        : 1.0F;
    int middle = present_parameters.BackBufferWidth / 2;
    int mission = mission_grid_at(MISSION_LAST_ROW, 0);
    Sprite sprite;
    sprite_init(&sprite,
                mission_state(mission) != MISSION_STATE_LOCKED
                    ? MISSION_LAST_ROW_IMAGE
                    : MISSION_LAST_ROW_LOCKED_IMAGE,
                middle, y, MISSION_ROW_ORDER);
    sprite.alpha = alpha;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_y = MISSION_SCALE;
    float scale_x = stretch * MISSION_SCALE;
    sprite.scale_x = scale_x;
    sprite_queue(&sprite);
    if (select->rows.next() == MISSION_LAST_ROW) {
        Sprite cursor;
        sprite_init(&cursor, MISSION_LAST_ROW_CURSOR_IMAGE, middle, y,
                    MISSION_ROW_ORDER + 2);
        cursor.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        cursor.scale_y = MISSION_SCALE;
        cursor.scale_x = scale_x * 1.6F;
        cursor.alpha = mission_cursor_alpha(alpha);
        sprite_queue(&cursor);
    }
    int x = (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN)
                ? MISSION_LAST_MARK_WIDE_X
                : MISSION_LAST_MARK_X;
    mission_best_mark_queue(mission, x, y, MISSION_CURSOR_ORDER, MISSION_SCALE,
                            alpha);
}

void __stdcall mission_row_title_draw(int row, short y, float alpha)
{
    Label label;
    unsigned int id = TEXT_ID(CHAPTER_TITLE_GROUP, row + CHAPTER_TITLE_FIRST);
    int font = language != LANGUAGE_JAPANESE ? FONT_OTHER : FONT_FULL_WIDTH;
    if (row == MISSION_LAST_ROW) {
        font = FONT_OTHER;
    }
    // CHAPTER_TITLE_GROUP is read by language, as text/texts.h says
    label_init(&label, text_for(id, language), mission_row_title_x,
               mission_row_title_y + y, MISSION_ROW_ORDER, font);
    label.scale_y = mission_row_title_scale;
    label.scale_x = mission_row_title_scale;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    label.alpha = alpha * 0.8F;
    label_draw(&label);
}

#define SCREEN_DARKEN_ORDER 0x1d6

void screen_darken_queue(float alpha)
{
    if (alpha <= 0.0F) {
        return;
    }
    Panel panel;
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.order = SCREEN_DARKEN_ORDER;
    panel_set_alpha(&panel, alpha * 0.8F);
    panel_queue(&panel);
}

void __stdcall mission_difficulty_menu_draw(MissionSelect *select, float alpha)
{
    if (alpha <= 0.0F) {
        return;
    }
    EntryLabels *labels = &select->difficulty_menu.labels;
    entry_labels_step(labels);
    entry_labels_draw(labels, &select->difficulty_menu.list,
                      select->difficulty_cursor.next);
    if (labels->reveal == ENTRY_REVEAL_NONE ||
        labels->reveal_steps >= ENTRY_REVEAL_MARK_STEP) {
        cursor_mark_step_queue(&select->difficulty_menu.list, labels,
                               &select->difficulty_mark,
                               &select->difficulty_cursor, alpha);
    }
}

void __stdcall best_total_sum_draw(float alpha)
{
    Label label;
    char text[256];
    sprintf(text, BEST_TOTAL_TITLE_FORMAT_TEXT, BEST_TOTAL_TITLE_TEXT);
    label_init(&label, text, best_total_x + best_total_title_dx, best_total_y,
               MISSION_TEXT_ORDER, FONT_OTHER);
    label.scale_y = best_total_scale;
    label.scale_x = best_total_scale;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = alpha;
    label_draw(&label);
    sprintf(text, BEST_TOTAL_FORMAT_TEXT, mission_best_scores_sum());
    label_init(&label, text, best_total_x, best_total_y, MISSION_TEXT_ORDER,
               FONT_OTHER);
    label.scale_y = best_total_scale;
    label.scale_x = best_total_scale;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = alpha;
    label_draw(&label);
}

void mission_select_leave_to(MissionSelect *select, int mode)
{
    next_mode = mode;
    mission_select_head(select, MISSION_SELECT_CLOSED);
    progress_state_fall(&menu_banner.progress.state);
}

float mission_select_grid_alpha(MissionSelect *select)
{
    if (select->phase == MISSION_SELECT_CLOSED &&
        select->next_phase == MISSION_SELECT_CHOOSING) {
        return 1.0F - (float)select->phase_steps * MISSION_SELECT_STEP_ALPHA;
    }
    // @hack spelling: each of the two phases a close starts from gets its own
    // test. phase != MISSION_SELECT_CLOSED covers both
    if ((select->phase == MISSION_SELECT_CHOOSING &&
         select->next_phase == MISSION_SELECT_CLOSED) ||
        (select->phase == MISSION_SELECT_DIFFICULTY &&
         select->next_phase == MISSION_SELECT_CLOSED)) {
        return mission_phase_fraction(select);
    }
    if (select->phase == MISSION_SELECT_CLOSED) {
        return 0.0F;
    }
    return 1.0F;
}

float mission_select_menu_alpha(MissionSelect *select)
{
    if (select->phase == MISSION_SELECT_DIFFICULTY) {
        if (select->next_phase == MISSION_SELECT_CHOOSING) {
            // the initial value is 1 only for a change lasting
            // MISSION_SELECT_OPEN_STEPS
            return (float)select->phase_steps * MISSION_SELECT_STEP_ALPHA;
        }
        return 1.0F;
    }
    if (select->phase == MISSION_SELECT_CHOOSING &&
        select->next_phase == MISSION_SELECT_DIFFICULTY) {
        return 1.0F - mission_phase_fraction(select);
    }
    return 0.0F;
}

#define MISSION_MARK_RISE_STEPS 20

// a pick closes the select when difficulty 1 is all the mission has. otherwise
// it opens the menu of difficulties, with the cursor on the highest
void __stdcall mission_select_choose_update(MissionSelect *select,
                                            unsigned char port)
{
    Pad *pad = &pads[port];
    WrappingValue *column = &select->column;
    select->rows.update(pad);
    if (select->rows.next() < MISSION_LAST_ROW) {
        wrapping_value_step(column, pad);
        if (column->changed == 1) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
    }
    if (select->rows.motion_state == WHEEL_REST) {
        if ((pads[port].pressed & (PAD_START | PAD_A | PAD_X)) &&
            mission_state(mission_select_mission_at_cursor(select)) !=
                MISSION_STATE_LOCKED) {
            if (player_set_select.picked) {
                saved_game.player_set_chosen = player_set_select.chosen;
            }
            unsigned char mission = mission_select_mission_at_cursor(select);
            saved_game.chapter = mission;
            saved_game.play_mode = PLAY_MODE_MISSION;
            saved_game.difficulty = mission_difficulty_next(mission);
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            if (saved_game.difficulty == 1) {
                screen_shade_track_add(
                    MISSION_PICK_SHADE_PRESET, MISSION_PICK_SHADE_RISE,
                    MISSION_PICK_SHADE_HOLD, MISSION_PICK_SHADE_FALL);
                select->closing_phase = select->phase;
                select->closing_steps = MISSION_SELECT_PICK_STEPS;
                return;
            }
            mission_select_head(select, MISSION_SELECT_DIFFICULTY);
            // @hack redundant: mission_difficulty_next runs again here.
            // saved_game.difficulty could supply the value
            unsigned char end = mission_difficulty_next(saved_game.chapter) + 1;
            for (int i = 1; i < end; i++) {
                select->difficulty_menu.list.entries[i].on = 1;
                select->difficulty_menu.list.entries[i].shown = 1;
            }
            for (int i = end; i < DIFFICULTIES; i++) {
                select->difficulty_menu.list.entries[i].on = 0;
                select->difficulty_menu.list.entries[i].shown = 0;
            }
            entry_labels_open(&select->difficulty_menu.labels,
                              &select->difficulty_menu.list);
            select->difficulty_mark.steps = 0;
            select->difficulty_mark.pulsing = 0;
            tween_reset(&select->difficulty_mark.level);
            tween_start_curve(&select->difficulty_mark.level, 1.0F,
                              MISSION_MARK_RISE_STEPS, EASE_LINE);
            select->difficulty_cursor.state = ENTRY_CURSOR_REST;
            select->difficulty_cursor.current = end - 1;
            select->difficulty_cursor.next = end - 1;
            select->difficulty_cursor.left = 0;
            select->difficulty_cursor.length = 0;
            fading_line_change(&select->prompt, PICK_PROMPT_TEXT_ID);
            return;
        }
        int pressed = pads[port].pressed;
        if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            // @hack spelling: mission_select_leave_to is written out here,
            // storing next_mode after the phase, rather than called
            mission_select_head(select, MISSION_SELECT_CLOSED);
            next_mode = MODE_MAIN_MENU;
            progress_state_fall(&menu_banner.progress.state);
            return;
        }
        if (pressed & PAD_Y) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            mission_select_leave_to(select, MODE_PLAYER_SET_SELECT);
            return;
        }
    }
    mission_select_texts_update(select);
}

void __stdcall mission_difficulty_menu_update(MissionSelect *select,
                                              unsigned char port)
{
    entry_cursor_update(&select->difficulty_cursor, pads[player_pads[0]],
                        &select->difficulty_menu);
    if (select->difficulty_cursor.state != ENTRY_CURSOR_REST) {
        return;
    }
    if (pads[port].pressed & (PAD_START | PAD_A | PAD_X)) {
        saved_game.difficulty = select->difficulty_cursor.current;
        screen_shade_track_add(MISSION_PICK_SHADE_PRESET,
                               MISSION_PICK_SHADE_RISE, MISSION_PICK_SHADE_HOLD,
                               MISSION_PICK_SHADE_FALL);
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        select->closing_phase = select->phase;
        select->closing_steps = MISSION_SELECT_PICK_STEPS;
    } else if (pads[port].pressed & (PAD_BACK | PAD_B)) {
        entry_labels_close(&select->difficulty_menu.labels, ENTRY_FADE_BACK);
        mission_select_texts_update(select);
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        mission_select_head(select, MISSION_SELECT_CHOOSING);
    }
}
