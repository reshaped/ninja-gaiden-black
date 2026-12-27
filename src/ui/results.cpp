// the results screen: its states, its step and the draw of its tally. it also
// defines image_banks, hud_shown and ui/screen.h's globals but screen_font

#include <algorithm>
#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/info.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/frame.h"
#include "game/play.h"
#include "game/saved_game.h"
#include "game/score.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "hud/score_panel.h"
#include "input/pad.h"
#include "map/map.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/choice.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/xpr.h"
#include "save/saved_game.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "text/font.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/number.h"
#include "ui/results.h"
#include "ui/screen.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "ui/results/text.inc"
#include "ui/results/values.inc"

// the screen's images, loaded in place of PLAY_IMAGES_FILE
#define RESULTS_FILE 0x64a
#define RESULTS_BANK 6

// the most a row's count shows
#define COUNT_MOST 99999
#define COUNT_DIGITS 5

static inline int count_held(int value, int most)
{
    int held = value > most ? most : value;
    return held < 0 ? 0 : held;
}

unsigned char chapter_shown = CHAPTER_SHOWN_INITIAL;

// the colour behind the rows' counts
Vector results_number_color = {
#include "ui/results/results_number_color.inc"
};

// nothing reads unread_43a0d0 to unread_43a0e8
float unread_43a0d0 = UNREAD_FLOAT_INITIAL;
short unread_43a0d4 = UNREAD_SHORT_0_INITIAL;
short unread_43a0d8 = UNREAD_SHORT_1_INITIAL;
short unread_43a0dc = UNREAD_SHORT_2_INITIAL;
short unread_43a0e0 = UNREAD_SHORT_3_INITIAL;
short unread_43a0e4 = UNREAD_SHORT_4_INITIAL;
short unread_43a0e8 = UNREAD_SHORT_5_INITIAL;

ImageBank image_banks[IMAGE_BANKS] = {
#include "ui/results/image_banks.inc"
};

unsigned char results_rank;
int chapter_banner_shown;
// the counts as the screen loads, kept to make results_counts_shown
ResultCounts results_counts;
// what the score gains from each row, and in all
unsigned int results_bonus_total;
unsigned int results_bonus_time;
unsigned int results_bonus_defeats;
unsigned int results_bonus_money;
unsigned int results_bonus_gauge;
unsigned int results_bonus_left; // still to count into the total
unsigned short results_band_scroll_right;
float screen_level;
unsigned int screen_steps;
ResultCounts results_counts_shown;
int results_gauge_fill; // the player's points as the screen loads
float unread_8daf68; // 1 once a state has waited
unsigned int screen_steps_left;
// copies of the bonuses. nothing reads them
unsigned int results_bonus_time_kept;
unsigned int results_bonus_defeats_kept;
unsigned int results_bonus_money_kept;
unsigned int results_bonus_gauge_kept;
int results_money; // the money row's count, 0 to COUNT_MOST
int results_gauge_capacity; // the gauge's most, the player's points_max
int results_gauge_fill_kept; // a copy. nothing reads it
int unread_8db024;
int results_money_kept; // a copy. nothing reads it
short results_band_scroll_left;
int results_state;
int results_score_before; // the score as the tally starts
unsigned int results_counted; // the bonuses counted into the total so far
int hud_shown;

#define TINT_FADE_STEPS 20 // the black over a fading screen

void results_state_set(unsigned int state)
{
    if (state >= RESULTS_STATES) {
        return;
    }
    results_state = state;
    switch (state) {
    case RESULTS_IDLE:
        screen_steps = 0;
        screen_steps_left = 0;
        results_band_scroll_left = 0;
        results_band_scroll_right = 0;
        unread_8db024 = 0;
        screen_level = 0.0F;
        break;
    case RESULTS_LOADING: {
        chapter_screen_clear();
        score_panel_settle();
        sound_stop_all();
        if (chapter_shown == CHAPTER_NONE) {
            chapter_shown = chapter_current;
        }
        hud_shown = 0;
        corner_icons_reset();
        image_bank_release(&image_banks[PLAY_IMAGES_BANK]);
        load_queue_unload_file(PLAY_IMAGES_FILE);
        load_queue_file(RESULTS_FILE,
                        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        // @hack type: ids is an array of one. item_slots_take needs only an
        // unsigned short
        unsigned short ids[1];
        ids[0] = chapter_shown;
        item_slots_take(ids, CATALOG_CHAPTER_IMAGE, 0, 1);
        caption_close();
        prompt_close();
        main_box_close();
        play_hold = PLAY_TASKS_HELD;
        menus_out++;
        screen_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            screen_font = FONT_FULL_WIDTH;
        }
        screen_level = 0.0F;
        screen_steps_left = RESULTS_LOADING_STEPS;
        screen_tint_stop(2);
        break;
    }
    case RESULTS_TALLY:
        screen_steps_left = RESULTS_TALLY_STEPS;
        screen_level = 0.0F;
        screen_tint_stop(1);
        screen_tint_stop(0);
        break;
    case RESULTS_TALLY_WAITING:
        screen_steps_left = 0;
        screen_level = 1.0F;
        unread_8daf68 = 1.0F;
        score_add(results_counted);
        break;
    case RESULTS_RANK:
    case RESULTS_RANK_AFTER_TALLY: {
        screen_steps_left = RESULTS_RANK_STEPS;
        screen_level = 1.0F;
        unsigned char rank = score_rank();
        if (rank > RANK_LOWEST) {
            rank = RANK_LOWEST;
        }
        results_rank = rank;
        break;
    }
    case RESULTS_RANK_WAITING:
        screen_steps_left = 0;
        screen_level = 1.0F;
        unread_8daf68 = 1.0F;
        break;
    case RESULTS_TALLY_FADING:
        screen_level = 1.0F;
        screen_steps_left = RESULTS_TALLY_FADE_STEPS;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, TINT_FADE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case RESULTS_RANK_FADING:
        screen_steps_left = RESULTS_RANK_FADE_STEPS;
        screen_level = 1.0F;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, TINT_FADE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        music_stop();
        break;
    case RESULTS_TALLY_RELEASING:
        image_bank_release(&image_banks[RESULTS_BANK]);
        load_queue_unload_file(RESULTS_FILE);
        if (!chapter_is_unnumbered(chapter_shown)) {
            load_queue_file(
                PLAY_IMAGES_FILE,
                (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        }
        chapter_shown = CHAPTER_NONE;
        results_rank = 0;
        break;
    case RESULTS_RANK_RELEASING:
        image_bank_release(&image_banks[RESULTS_BANK]);
        load_queue_unload_file(RESULTS_FILE);
        if (!chapter_is_unnumbered(chapter_shown)) {
            load_queue_file(
                PLAY_IMAGES_FILE,
                (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        }
        chapter_shown = CHAPTER_NONE;
        results_rank = 0;
        break;
    }
}

// @hack link: nothing reads results_state_set_taker. deleting it loses the
// address reference that keeps the state argument of results_state_set on the
// stack, as the game passes it
void *results_state_set_taker = (void *)results_state_set;

#define TALLY_FADE_IN_STEPS 20
#define UNNUMBERED_TALLY_MUSIC 0x3c

// @hack spelling: <= 0 on the unsigned screen_steps_left tests only for zero,
// as == 0 does
void results_step(void)
{
    switch (results_state) {
    case RESULTS_LOADING:
        if (!load_queue_busy() && screen_steps_left <= 0) {
            image_bank_load_index(
                RESULTS_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            results_state_set(RESULTS_TALLY);
            int money, money_kept;
            if (!chapter_is_unnumbered(chapter_shown)) {
                results_counts_shown = results_counts =
                    saved_game.chapter_counts;
                money = money_kept =
                    saved_game.money - saved_game.chapter_counts.taken;
            } else {
                // @hack spelling: two memcpys and separate sums fill
                // results_counts_shown. adding the chapter time and defeats to
                // results_counts first would allow one copy
                results_counts = saved_game.game_counts;
                const size_t head = offsetof(ResultCounts, continues);
                memcpy(&results_counts_shown, &results_counts, head);
                memcpy((char *)&results_counts_shown + head,
                       (const char *)&results_counts + head,
                       sizeof(results_counts_shown) - head);
                results_counts_shown.time += saved_game.chapter_counts.time;
                results_counts_shown.defeats +=
                    saved_game.chapter_counts.defeats;
                results_counts.time += saved_game.chapter_counts.time;
                results_counts.defeats += saved_game.chapter_counts.defeats;
                money = money_kept = saved_game.money;
            }
            if (money > COUNT_MOST) {
                money = COUNT_MOST;
            }
            results_money = money < 0 ? 0 : money;
            if (money_kept > COUNT_MOST) {
                money_kept = COUNT_MOST;
            }
            results_gauge_fill = results_gauge_fill_kept =
                character_infos[0].points;
            results_counted = 0;
            results_money_kept = money_kept < 0 ? 0 : money_kept;
            results_gauge_capacity = character_infos[0].points_max;
            results_score_before = saved_game.score;
            results_bonus_time = results_bonus_time_kept =
                results_time_bonus(results_counts_shown.time);
            results_bonus_defeats = results_bonus_defeats_kept =
                results_defeats_bonus(results_counts_shown.defeats);
            results_bonus_money = results_bonus_money_kept =
                results_money_bonus(results_money);
            results_bonus_gauge = results_bonus_gauge_kept =
                results_gauge_bonus(results_gauge_fill);
            results_bonus_left = results_bonus_total =
                results_bonus_gauge + results_bonus_money +
                results_bonus_defeats + results_bonus_time;
        }
        if (screen_steps_left != 0) {
            screen_steps_left--;
        }
        break;
    case RESULTS_TALLY: {
        short passed = RESULTS_TALLY_STEPS - screen_steps_left;
        screen_steps++;
        screen_steps_left--;
        if (passed <= TALLY_FADE_IN_STEPS) {
            // @hack redundant: a clamp of screen_level, already 0 to 1
            screen_level = passed * (1.0F / TALLY_FADE_IN_STEPS);
            if (screen_level > 1.0F) {
                screen_level = 1.0F;
            } else if (screen_level < 0.0F) {
                screen_level = 0.0F;
            }
            if (passed == TALLY_FADE_IN_STEPS &&
                chapter_is_unnumbered(chapter_shown)) {
                music_play(UNNUMBERED_TALLY_MUSIC);
            }
        }
        if (screen_steps_left <= 0) {
            results_state_set(RESULTS_TALLY_WAITING);
        }
        break;
    }
    case RESULTS_TALLY_WAITING: {
        int pressed = pads[player_pads[0]].pressed;
        screen_steps++;
        if ((pressed & (PAD_A | PAD_X)) || (pressed & PAD_START)) {
            results_state_set(RESULTS_RANK_AFTER_TALLY);
        }
        break;
    }
    case RESULTS_TALLY_FADING:
        if (screen_steps_left <= 0) {
            if (!chapter_is_unnumbered(chapter_shown)) {
                results_state_set(RESULTS_TALLY_RELEASING);
                screen_level = 0.0F;
            } else {
                results_state = RESULTS_IDLE;
                screen_steps = 0;
                screen_steps_left = 0;
                screen_level = 0.0F;
                results_band_scroll_left = 0;
                results_band_scroll_right = 0;
                unread_8db024 = 0;
                image_bank_release(&image_banks[RESULTS_BANK]);
                load_queue_unload_file(RESULTS_FILE);
                play_hold = PLAY_TASKS_RUNNING;
                chapter_shown = CHAPTER_NONE;
                results_rank = 0;
            }
        }
        screen_steps_left--;
        hud_level_rest(0.0F);
        hud_shown = 0;
        corner_icons_reset();
        break;
    case RESULTS_TALLY_RELEASING:
        if (!load_queue_busy()) {
            image_bank_load_index(
                PLAY_IMAGES_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            hud_shown = 1;
            hud_level_rise(HUD_RISE_STEPS);
            results_state = RESULTS_IDLE;
            screen_steps = 0;
            results_band_scroll_left = 0;
            results_band_scroll_right = 0;
            unread_8db024 = 0;
            play_hold = PLAY_TASKS_RUNNING;
            screen_steps_left = 0;
            screen_level = 0.0F;
        }
        break;
    case RESULTS_RANK:
    case RESULTS_RANK_AFTER_TALLY: {
        short passed = RESULTS_RANK_STEPS - screen_steps_left;
        screen_steps_left--;
        screen_steps++;
        screen_level = 1.0F;
        if (passed == RANK_NAMES_STEP) {
            unsigned short id = 0;
            item_slots_take(&id, CATALOG_RANK_NAMES, 0, 1);
            chapter_banner_shown = 0;
        } else {
            // @bug logic: screen_steps goes back to 0 at every step but one.
            // the pulses and scrolls that run by it stand still until
            // RESULTS_RANK_WAITING
            screen_steps = 0;
        }
        if (screen_steps_left <= 0) {
            results_state_set(RESULTS_RANK_WAITING);
        }
        break;
    }
    case RESULTS_RANK_WAITING: {
        screen_steps++;
        screen_level = 1.0F;
        int pressed = pads[player_pads[0]].pressed;
        if ((pressed & (PAD_A | PAD_X)) || (pressed & PAD_START)) {
            results_state_set(RESULTS_RANK_FADING);
            if (menus_out > 0) {
                menus_out--;
            }
        }
        hud_shown = 0;
        corner_icons_reset();
        break;
    }
    case RESULTS_RANK_FADING:
        if (screen_steps_left <= 0) {
            if (!chapter_is_unnumbered(chapter_shown)) {
                results_state_set(RESULTS_RANK_RELEASING);
                screen_level = 0.0F;
            } else {
                results_state = RESULTS_IDLE;
                screen_steps = 0;
                screen_steps_left = 0;
                screen_level = 0.0F;
                results_band_scroll_left = 0;
                results_band_scroll_right = 0;
                unread_8db024 = 0;
                // RESULTS_BANK and RESULTS_FILE stay loaded here.
                // chapter_clear_run (map/end.cpp) sets RESULTS_TALLY_FADING
                // next, whose end releases them
                image_bank_release(&image_banks[RANK_NAMES_BANK]);
                load_queue_unload_file(RANK_NAMES_FILE);
                chapter_shown = CHAPTER_NONE;
                play_hold = PLAY_TASKS_RUNNING;
                screen_tint_stop(0);
            }
        }
        screen_steps_left--;
        hud_level_rest(0.0F);
        hud_shown = 0;
        corner_icons_reset();
        break;
    case RESULTS_RANK_RELEASING:
        if (!load_queue_busy()) {
            image_bank_load_index(
                PLAY_IMAGES_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            hud_shown = 1;
            hud_level_rise(HUD_RISE_STEPS);
            results_state = RESULTS_IDLE;
            screen_steps = 0;
            results_band_scroll_left = 0;
            results_band_scroll_right = 0;
            unread_8db024 = 0;
            play_hold = PLAY_TASKS_RUNNING;
            screen_steps_left = 0;
            screen_level = 0.0F;
        }
        break;
    }
}

// the tally's rows, top to bottom. all but the total bring a bonus
#define TIME_ROW 0
#define DEFEATS_ROW 1
#define MONEY_ROW 2
#define GAUGE_ROW 3
#define TOTAL_ROW 4
#define BONUS_ROWS 4
#define TALLY_ROWS 5

// the tally's steps, from its start
#define BLACK_STEPS 50 // the black over the screen lifts
#define BODY_STEP 40 // the title and the body begin to slide down
#define BODY_STEPS 40
#define BAND_STEP 80 // the band begins to open out
#define BAND_STEPS 40
#define ROWS_STEP 180 // the first row begins to come in

// a row comes in ROW_STEPS after the one above. its star swells and fades as it
// crosses the row, and the row's amount comes in with the fade
#define ROW_STEPS 10
#define STAR_SWELL_STEPS 10
#define STAR_STEPS 20
#define ROW_ENTRY_STEPS 40 // until the row's bar has faded too

// later steps, from ROWS_STEP
#define BARS_STEP 160 // the amounts' bars light
#define BARS_PEAK_STEP 180
#define SLIDE_STEP 220 // the amounts slide down into the total
#define COUNT_STEP 225 // the bonuses begin to count up
#define COUNT_UP_STEPS 80
#define COUNT_END_STEP (COUNT_STEP + COUNT_UP_STEPS)

#define SLIDE_STEPS 20 // steps for the time amount, the longest slide
#define SLIDE_ROW_STEPS 5 // steps earlier each lower row lands
#define GLINT_STEPS 20 // the total's bar glints as each amount lands
#define PROMPT_IN_STEPS 20

// the total flashes brighter during the first half of the count and dims to
// TOTAL_FLASH_LOW during the second. when the count ends the flash jumps past
// half strength, rises to full by TOTAL_FLASH_FULL_STEP and fades out
#define TOTAL_FLASH_IN_STEP (COUNT_STEP + COUNT_UP_STEPS / 2)
#define TOTAL_FLASH_FULL_STEP (COUNT_END_STEP + 6)
#define TOTAL_FLASH_GONE_STEP (COUNT_END_STEP + 50)
// out of 255
#define TOTAL_FLASH_HIGH 179
#define TOTAL_FLASH_LOW 89

// the tally's sounds
#define ROW_SOUND 0xa0
#define STAGE_END_SOUND 0x9f // the rows are all in, or the count has ended
#define BARS_SOUND 0xa1
#define SLIDE_SOUND 0x9d
#define COUNT_SOUND 0xa8 // stopped as the count ends
#define COUNT_END_SOUND 0x9e

// in pixels
#define HALF_SCREEN 0x168
#define BODY_RISE 420 // how far above its place the body starts
#define TITLE_RISE 88
#define BAND_OUTER_SHIFT 69 // how far each pair of the band's pieces opens
#define BAND_INNER_SHIFT 258
#define TIME_ROW_Y 0xb6 // the middle of the time's row in the body
#define ROW_HEIGHT 42
#define TOTAL_ROW_HEIGHT 45 // from the gauge's row to the total's
#define ROW_NAME_X 0x75
#define ROW_NAME_RISE 10 // from a row's middle to the top of its name
#define STAR_X 0x118 // where a star starts
#define STAR_Y 0xb5 // the time's star
#define STAR_TRAVEL 560
#define FLASH_X 0x72
#define FLASH_Y 0x96 // the time's flash
#define DIGIT_SCALE 0.8F // across
#define DIGIT_WIDTH 20.0F // at DIGIT_SCALE
#define SEPARATOR_WIDTH 11.2F
#define COUNT_X 0x124 // the left of a row's count
#define AMOUNT_RIGHT 0x260 // the right of an amount and of the total
#define AMOUNT_WIDTH_MOST 173.0F // reduce spacing above this width

#define BANNER_ORDER 0x1b8
#define TALLY_ORDER 0x1cc
#define DIGIT_FRONT_ORDER 0x1cd
#define BAR_ORDER 0x1ce
#define FLASH_ORDER 0x1d3

#define BAR_IMAGE 0xba // behind a count or an amount
#define BAR_IMAGE_WIDTH 80.0F // in pixels
#define CHAPTER_DIGIT_IMAGE 0x203 // digit 0. the other digits follow
// the title's halves, and the marks at its ends
#define NUMBERED_TITLE_LEFT_IMAGE 0x1f3
#define NUMBERED_TITLE_RIGHT_IMAGE 0x1f4
#define UNNUMBERED_TITLE_LEFT_IMAGE 0x1f7
#define UNNUMBERED_TITLE_RIGHT_IMAGE 0x1f8
#define TITLE_LEFT_END_IMAGE 0x1f5
#define TITLE_RIGHT_END_IMAGE 0x1f6
// the body's border: its top and bottom edges, the line under a row, and the
// line over the total. each line is four pieces and an end
#define BORDER_X 0x51
#define BORDER_PIECE_WIDTH 0x80
#define BORDER_EDGE_IMAGE 0x1fd // the left half
#define BORDER_ROW_IMAGE 0x1f9
#define BORDER_ROW_END_IMAGE 0x1fa
#define BORDER_CLOSE_IMAGE 0x1fb
#define BORDER_CLOSE_END_IMAGE 0x1fc
// the band across the body, in four pairs of pieces
#define BAND_END_IMAGE 0x236
#define BAND_IMAGE 0x237
#define BAND_INNER_RIGHT_IMAGE 0x238 // the first of the inner right pair

#define TIME_NAME_IMAGE 0x1fe
#define DEFEATS_NAME_IMAGE 0x1ff
#define MONEY_NAME_IMAGE 0x200
#define GAUGE_NAME_IMAGE 0x201
#define TOTAL_NAME_IMAGE 0x202
#define STAR_IMAGE 0x23a
#define FLASH_IMAGE 0x239 // a row's or the total's

// @hack link: RESULTS_SPRITE_INIT expands sprite_init with reference stores for
// the first twelve fields to keep the same sprite_queue calls inline in
// results_draw
#define SPRITE_FIELD_SET(TYPE, FIELD)                                          \
    TYPE &out_##FIELD = to->FIELD;                                             \
    out_##FIELD = in_##FIELD
#define RESULTS_SPRITE_INIT(SPRITE, IMAGE, X, Y, ORDER)                        \
    {                                                                          \
        Sprite *to = (SPRITE);                                                 \
        int in_image = (IMAGE);                                                \
        short in_x = (X);                                                      \
        short in_y = (Y);                                                      \
        unsigned short in_order = (ORDER);                                     \
        unsigned char in_anchor = ANCHOR(ANCHOR_START, ANCHOR_START);          \
        char in_flip_x = SPRITE_UNFLIPPED;                                     \
        char in_flip_y = SPRITE_UNFLIPPED;                                     \
        int in_blend = QUAD_BLEND_ALPHA;                                       \
        float in_scale_x = 1.0F;                                               \
        float in_scale_y = 1.0F;                                               \
        float in_shade = 1.0F;                                                 \
        float in_alpha = 1.0F;                                                 \
        float in_angle = 0.0F;                                                 \
        unsigned int in_color = -1;                                            \
        SPRITE_FIELD_SET(int, image);                                          \
        SPRITE_FIELD_SET(short, x);                                            \
        SPRITE_FIELD_SET(short, y);                                            \
        SPRITE_FIELD_SET(unsigned short, order);                               \
        SPRITE_FIELD_SET(unsigned char, anchor);                               \
        SPRITE_FIELD_SET(char, flip_x);                                        \
        SPRITE_FIELD_SET(char, flip_y);                                        \
        SPRITE_FIELD_SET(int, blend);                                          \
        SPRITE_FIELD_SET(float, scale_x);                                      \
        SPRITE_FIELD_SET(float, scale_y);                                      \
        SPRITE_FIELD_SET(float, shade);                                        \
        SPRITE_FIELD_SET(float, alpha);                                        \
        to->angle = in_angle;                                                  \
        to->color = in_color;                                                  \
    }

void results_draw(void)
{
    float star_alpha[BONUS_ROWS];
    float star_scale[BONUS_ROWS];
    float flash_alpha[BONUS_ROWS];
    float amount_alpha[BONUS_ROWS];
    float glint_alpha[BONUS_ROWS];
    float bar_alpha[BONUS_ROWS];
    int star_shown[BONUS_ROWS];
    int glint_shown[BONUS_ROWS];
    int flash_shown[BONUS_ROWS];
    int amount_shown[BONUS_ROWS];
    int flashing;
    short star_x[BONUS_ROWS];
    short amount_slide[BONUS_ROWS];
    short band_x[4];
    // @hack redundant: five row alphas, each always 1
    float row_alpha[TALLY_ROWS];
    float fade_out;
    float fade_in;
    float prompt_alpha;
    float flash_level;
    int body_y;
    int title_y;
    int i;
    int digit_count = 0;
    int bar_width = 0;
    for (i = 0; i < BONUS_ROWS; i++) {
        star_shown[i] = 0;
    }
    for (i = 0; i < BONUS_ROWS; i++) {
        glint_shown[i] = 0;
    }
    for (i = 0; i < BONUS_ROWS; i++) {
        flash_shown[i] = 0;
    }
    for (i = 0; i < BONUS_ROWS; i++) {
        amount_shown[i] = 0;
    }
    flashing = 0;
    std::fill(star_alpha, star_alpha + BONUS_ROWS, 0.0F);
    std::fill(star_scale, star_scale + BONUS_ROWS, 0.0F);
    std::fill(flash_alpha, flash_alpha + BONUS_ROWS, 0.0F);
    std::fill(amount_alpha, amount_alpha + BONUS_ROWS, 0.0F);
    std::fill(glint_alpha, glint_alpha + BONUS_ROWS, 0.0F);
    std::fill(bar_alpha, bar_alpha + BONUS_ROWS, 0.0F);
    switch (results_state) {
    case RESULTS_TALLY: {
        short passed = RESULTS_TALLY_STEPS - screen_steps_left;
        if (passed <= BLACK_STEPS) {
            fade_out = 1.0F - passed * (1.0F / BLACK_STEPS);
        } else {
            fade_out = 0.0F;
        }
        if (passed < BODY_STEP) {
            fade_in = 0.0F;
        } else if (passed < BODY_STEP + BODY_STEPS) {
            fade_in = (passed - BODY_STEP) * (1.0F / BODY_STEPS);
        } else {
            fade_in = 1.0F;
        }
        if (passed < BODY_STEP) {
            body_y = -BODY_RISE;
            title_y = -TITLE_RISE;
        } else if (passed < BODY_STEP + BODY_STEPS) {
            float part = sqrt((passed - BODY_STEP) * (1.0F / BODY_STEPS));
            body_y = -float_to_int((1.0F - part) * BODY_RISE);
            title_y = -float_to_int((1.0F - part) * TITLE_RISE);
        } else {
            body_y = 0;
            title_y = 0;
        }
        if (passed < BAND_STEP) {
            band_x[0] = 0;
            band_x[1] = 0;
            band_x[2] = 0;
            band_x[3] = 0;
        } else if (passed < BAND_STEP + BAND_STEPS) {
            float part = sqrt((passed - BAND_STEP) * (1.0F / BAND_STEPS));
            band_x[0] = -float_to_int(part * BAND_OUTER_SHIFT);
            band_x[1] = -float_to_int(part * BAND_INNER_SHIFT);
            band_x[2] = float_to_int(part * BAND_INNER_SHIFT);
            band_x[3] = float_to_int(part * BAND_OUTER_SHIFT);
        } else {
            band_x[0] = -BAND_OUTER_SHIFT;
            band_x[1] = -BAND_INNER_SHIFT;
            band_x[2] = BAND_INNER_SHIFT;
            band_x[3] = BAND_OUTER_SHIFT;
        }
        switch (passed) {
        case ROWS_STEP:
        case ROWS_STEP + ROW_STEPS:
        case ROWS_STEP + 2 * ROW_STEPS:
        case ROWS_STEP + 3 * ROW_STEPS:
            bank_sound_start(ROW_SOUND, SOUND_NO_UNIT);
            break;
        case ROWS_STEP + 3 * ROW_STEPS + STAR_STEPS:
            bank_sound_start(STAGE_END_SOUND, SOUND_NO_UNIT);
            break;
        case ROWS_STEP + BARS_STEP:
            bank_sound_start(BARS_SOUND, SOUND_NO_UNIT);
            break;
        case ROWS_STEP + SLIDE_STEP:
            bank_sound_start(SLIDE_SOUND, SOUND_NO_UNIT);
            break;
        case ROWS_STEP + COUNT_STEP:
            bank_sound_start(COUNT_SOUND, SOUND_NO_UNIT);
            break;
        case ROWS_STEP + COUNT_END_STEP:
            channels_stop(COUNT_SOUND);
            bank_sound_start(COUNT_END_SOUND, SOUND_NO_UNIT);
            bank_sound_start(STAGE_END_SOUND, SOUND_NO_UNIT);
            break;
        }
        // @hack redundant: flash_shown and flash_alpha always match star_shown
        // and star_alpha
        for (i = 0; i < BONUS_ROWS; i++) {
            short start = ROWS_STEP + i * ROW_STEPS;
            if (passed < start) {
                star_shown[i] = 0;
                flash_shown[i] = 0;
                amount_shown[i] = 0;
            } else if (passed < start + ROW_ENTRY_STEPS) {
                int gone = passed - start;
                star_shown[i] = 1;
                flash_shown[i] = 1;
                if (gone <= STAR_SWELL_STEPS) {
                    star_scale[i] = star_alpha[i] =
                        gone * (1.0F / STAR_SWELL_STEPS);
                } else if (gone <= STAR_STEPS) {
                    star_scale[i] = star_alpha[i] =
                        1.0F - (gone - STAR_SWELL_STEPS) *
                                   (1.0F / (STAR_STEPS - STAR_SWELL_STEPS));
                }
                if (gone <= STAR_STEPS) {
                    float part = gone * (1.0F / STAR_STEPS);
                    star_x[i] = float_to_int(part * STAR_TRAVEL);
                } else {
                    star_x[i] = STAR_TRAVEL;
                }
                if (gone <= STAR_SWELL_STEPS) {
                    flash_alpha[i] = gone * (1.0F / STAR_SWELL_STEPS);
                } else if (gone <= STAR_STEPS) {
                    flash_alpha[i] =
                        1.0F - (gone - STAR_SWELL_STEPS) *
                                   (1.0F / (STAR_STEPS - STAR_SWELL_STEPS));
                }
                if (gone <= STAR_SWELL_STEPS) {
                    amount_alpha[i] = 0.0F;
                    amount_shown[i] = 0;
                    amount_slide[i] = 0;
                } else if (gone <= STAR_STEPS) {
                    amount_alpha[i] = (gone - STAR_SWELL_STEPS) *
                                      (1.0F / (STAR_STEPS - STAR_SWELL_STEPS));
                    amount_shown[i] = 1;
                    amount_slide[i] = 0;
                }
                if (gone <= STAR_SWELL_STEPS) {
                    bar_alpha[i] = 0.0F;
                } else if (gone <= STAR_STEPS) {
                    bar_alpha[i] = (gone - STAR_SWELL_STEPS) *
                                   (1.0F / (STAR_STEPS - STAR_SWELL_STEPS));
                } else if (gone <= ROW_ENTRY_STEPS) {
                    bar_alpha[i] =
                        1.0F - (gone - STAR_STEPS) *
                                   (1.0F / (ROW_ENTRY_STEPS - STAR_STEPS));
                }
            }
        }
        // @hack spelling: this loop and the glint loop each compute
        // rows_passed. one computation before both covers them. the code also
        // recomputes the full slide, though distance already holds it
        for (i = 0; i < BONUS_ROWS; i++) {
            int rows_passed = passed - ROWS_STEP;
            int entered = ROW_ENTRY_STEPS + i * ROW_STEPS;
            int distance = (GAUGE_ROW - i) * ROW_HEIGHT + TOTAL_ROW_HEIGHT;
            int landed = SLIDE_STEP + SLIDE_STEPS - i * SLIDE_ROW_STEPS;
            if (rows_passed > entered - (ROW_ENTRY_STEPS - STAR_STEPS) &&
                rows_passed <= SLIDE_STEP) {
                amount_alpha[i] = 1.0F;
                amount_slide[i] = 0;
                amount_shown[i] = 1;
            } else if (rows_passed > SLIDE_STEP && rows_passed <= landed) {
                amount_alpha[i] = 1.0F;
                float rate = 1.0F / (landed - SLIDE_STEP);
                amount_slide[i] =
                    float_to_int(rate * (rows_passed - SLIDE_STEP) * distance);
                amount_shown[i] = 1;
            } else if (rows_passed > landed) {
                amount_slide[i] =
                    (GAUGE_ROW - i) * ROW_HEIGHT + TOTAL_ROW_HEIGHT;
                amount_alpha[i] = 0.0F;
                amount_shown[i] = 0;
            }
            if (rows_passed > entered && rows_passed <= BARS_STEP) {
                bar_alpha[i] = 0.0F;
            } else if (rows_passed > BARS_STEP &&
                       rows_passed <= BARS_PEAK_STEP) {
                bar_alpha[i] = (rows_passed - BARS_STEP) *
                               (1.0F / (BARS_PEAK_STEP - BARS_STEP));
                amount_shown[i] = 1;
            } else if (rows_passed > BARS_PEAK_STEP &&
                       rows_passed <= SLIDE_STEP) {
                bar_alpha[i] =
                    1.0F - (rows_passed - BARS_PEAK_STEP) *
                               (1.0F / (SLIDE_STEP - BARS_PEAK_STEP));
            }
        }
        // @hack spelling: store the negative of the start in offset rather than
        // the start itself
        for (i = 0; i < BONUS_ROWS; i++) {
            int rows_passed = passed - ROWS_STEP;
            int offset = i * SLIDE_ROW_STEPS - (SLIDE_STEP + SLIDE_STEPS);
            if (rows_passed <= -offset) {
                glint_alpha[i] = 0.0F;
            } else if (rows_passed <= GLINT_STEPS - offset) {
                glint_alpha[i] =
                    1.0F - (rows_passed + offset) * (1.0F / GLINT_STEPS);
                glint_shown[i] = 1;
            } else {
                glint_alpha[i] = 0.0F;
            }
        }
        int rows_passed = passed - ROWS_STEP;
        if (rows_passed <= COUNT_STEP) {
            flash_level = 0.0F;
        } else if (rows_passed <= TOTAL_FLASH_IN_STEP) {
            float part = (rows_passed - COUNT_STEP) *
                         (1.0F / (TOTAL_FLASH_IN_STEP - COUNT_STEP));
            flash_level = part * 0.7F;
            flashing = 1;
        } else if (rows_passed <= COUNT_END_STEP) {
            flash_level =
                pulse(rows_passed - TOTAL_FLASH_IN_STEP, TOTAL_FLASH_HIGH,
                      TOTAL_FLASH_LOW, COUNT_UP_STEPS / 2) *
                (1.0F / 255.0F);
            flashing = 1;
        } else if (rows_passed <= TOTAL_FLASH_FULL_STEP) {
            float part = (rows_passed - COUNT_END_STEP) *
                         (1.0F / (TOTAL_FLASH_FULL_STEP - COUNT_END_STEP));
            flash_level = part * (110.0F / 255.0F) + 145.0F / 255.0F;
            flashing = 1;
        } else if (rows_passed <= TOTAL_FLASH_GONE_STEP) {
            flash_level =
                1.0F -
                (rows_passed - TOTAL_FLASH_FULL_STEP) *
                    (1.0F / (TOTAL_FLASH_GONE_STEP - TOTAL_FLASH_FULL_STEP));
            flashing = 1;
        }
        // the bonuses count up into the total by 1 / COUNT_UP_STEPS of their
        // sum a step. the last step adds what is left
        if (rows_passed > COUNT_STEP && rows_passed <= COUNT_END_STEP) {
            unsigned int step =
                float_to_int(results_bonus_total * (1.0F / COUNT_UP_STEPS));
            unsigned int total = results_counted;
            if (total < SCORE_MOST) {
                if (step + total > SCORE_MOST) {
                    total = SCORE_MOST;
                } else if (results_bonus_left >= step) {
                    total += step;
                    results_bonus_left -= step;
                } else {
                    total += results_bonus_left;
                    results_bonus_left = 0;
                }
                results_counted = total;
            }
            if (rows_passed == COUNT_END_STEP) {
                results_counted += results_bonus_left;
                results_bonus_left = 0;
            }
        }
        std::fill(row_alpha, row_alpha + TALLY_ROWS, 1.0F);
        if (passed < ROWS_STEP + COUNT_END_STEP) {
            prompt_alpha = 0.0F;
        } else if (passed < ROWS_STEP + COUNT_END_STEP + PROMPT_IN_STEPS) {
            prompt_alpha = (passed - (ROWS_STEP + COUNT_END_STEP)) *
                           (1.0F / PROMPT_IN_STEPS);
        } else {
            prompt_alpha = 1.0F;
        }
        break;
    }
    case RESULTS_RANK:
    case RESULTS_TALLY_WAITING:
    case RESULTS_TALLY_FADING:
    case RESULTS_RANK_AFTER_TALLY:
        fade_out = 0.0F;
        fade_in = 1.0F;
        body_y = 0;
        title_y = 0;
        prompt_alpha = 1.0F;
        std::fill(row_alpha, row_alpha + TALLY_ROWS, 1.0F);
        band_x[0] = -BAND_OUTER_SHIFT;
        band_x[1] = -BAND_INNER_SHIFT;
        band_x[2] = BAND_INNER_SHIFT;
        band_x[3] = BAND_OUTER_SHIFT;
        break;
    }

    const int &score = results_score_before;
    float level;
    if (results_state != RESULTS_TALLY) {
        level = screen_level;
    } else {
        level = 1.0F;
    }
    float glow =
        pulse(screen_steps, 102, 25, steps_per_second) * (1.0F / 255.0F);
    float blink =
        pulse(screen_steps, 255, 0, steps_per_second) * (1.0F / 255.0F);
    Vector total_color;
    // @hack redundant: a store to total_color.x that never runs
    if (false) {
        total_color.x = 0.0F;
    }
    Vector shadow = {0.0F, 0.0F, 0.0F, level * 128.0F};
    Vector color;
    vector_copy(&color, &results_number_color);
    color.w = level * 128.0F;
    vector_copy(&total_color, &menu_base_color);
    total_color.w = level * 128.0F;
    if (chapter_banner_shown) {
        side_banner_queue(
            image_catalog_image(chapter_shown, CATALOG_CHAPTER_IMAGE, 0), level,
            BANNER_ORDER, 1);
    }

    Panel panel;
    Vector dim = {0.0F, 0.0F, 0.0F, fade_in * 51.0F};
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = color_pack(&dim.x);
    panel.order = 0x1b9;
    panel_queue(&panel);

    Vector shade = {0.0F, 0.0F, 0.0F, fade_in * 128.0F};
    Vector clear = {0.0F, 0.0F, 0.0F, 0.0F};
    panel_init(&panel, 0, 0, HALF_SCREEN, present_parameters.BackBufferHeight);
    panel.color = color_pack(&shade.x);
    panel.color_top_right = color_pack(&clear.x);
    panel.color_bottom_left = color_pack(&shade.x);
    panel.color_bottom_right = color_pack(&clear.x);
    panel.blended = 1;
    panel.order = 0x1ba;
    panel_queue(&panel);
    panel_init(&panel, HALF_SCREEN, 0, HALF_SCREEN,
               present_parameters.BackBufferHeight);
    panel.color = color_pack(&clear.x);
    panel.color_top_right = color_pack(&shade.x);
    panel.color_bottom_left = color_pack(&clear.x);
    panel.color_bottom_right = color_pack(&shade.x);
    panel.blended = 1;
    panel.order = 0x1ba;
    panel_queue(&panel);

    Vector black = {0.0F, 0.0F, 0.0F, fade_out * 255.0F};
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = color_pack(&black.x);
    panel.order = 0x1e0;
    panel_queue(&panel);

    Vector band_color = {0.0F, 0.0F, 0.0F, level * 179.0F};
    panel_init(&panel, 0, body_y + 0xa2, present_parameters.BackBufferWidth,
               0xdd);
    panel.color = color_pack(&band_color.x);
    panel.order = 0x1b9;
    panel_queue(&panel);
    Vector edge = {0.0F, 0.0F, 0.0F, level * 179.0F};
    Vector edge_end = {0.0F, 0.0F, 0.0F, level * 77.0F};
    panel_init(&panel, 0, body_y + 0x184, present_parameters.BackBufferWidth,
               0x1e);
    panel.color = color_pack(&edge.x);
    panel.color_top_right = color_pack(&edge.x);
    panel.color_bottom_left = color_pack(&edge_end.x);
    panel.color_bottom_right = color_pack(&edge_end.x);
    panel.blended = 1;
    panel.order = 0x1ba;
    panel_queue(&panel);

    Sprite sprite;
    RESULTS_SPRITE_INIT(&sprite, BUTTON_X_IMAGE, 0x21e, 0x18c, TALLY_ORDER);
    sprite.alpha = blink * level * prompt_alpha;
    sprite_queue(&sprite);

    Label label;
    label_init(&label, PROMPT_TEXT, 0x235, 0x18e, TALLY_ORDER, FONT_OTHER);
    label.alpha = level * prompt_alpha;
    label_draw(&label);

    unsigned short digits[NUMBER_DIGITS];
    short y;
    if (!chapter_is_unnumbered(chapter_shown)) {
        y = title_y + 0x38;
        short x = present_parameters.BackBufferWidth / 2;
        number_digits_split(digits, chapter_shown + 1, 2);
        if (digits[1] > 0) {
            int half = float_to_int(ceil(DIGIT_WIDTH * 0.5));
            x -= half;
            RESULTS_SPRITE_INIT(&sprite, CHAPTER_DIGIT_IMAGE + digits[1], x, y,
                                DIGIT_FRONT_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
            sprite.alpha = level;
            sprite_queue(&sprite);
            x = present_parameters.BackBufferWidth / 2 + half;
        }
        RESULTS_SPRITE_INIT(&sprite, CHAPTER_DIGIT_IMAGE + digits[0], x, y,
                            DIGIT_FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        sprite.alpha = level;
        sprite_queue(&sprite);
    }

    y = title_y + 0x2b;
    if (!chapter_is_unnumbered(chapter_shown)) {
        RESULTS_SPRITE_INIT(&sprite, NUMBERED_TITLE_LEFT_IMAGE, 0, y,
                            TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, NUMBERED_TITLE_RIGHT_IMAGE, 0x200, y,
                            TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
    } else {
        RESULTS_SPRITE_INIT(&sprite, UNNUMBERED_TITLE_LEFT_IMAGE, 0, y,
                            TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, UNNUMBERED_TITLE_RIGHT_IMAGE, 0x200, y,
                            TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
    }

    y = title_y + 0x1c;
    RESULTS_SPRITE_INIT(&sprite, TITLE_LEFT_END_IMAGE, 0x67, y, 0x1d6);
    sprite.alpha = level;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, TITLE_RIGHT_END_IMAGE, 0x223, y, 0x1d6);
    sprite.alpha = level;
    sprite_queue(&sprite);

    y = body_y + 0x94;
    RESULTS_SPRITE_INIT(&sprite, BORDER_EDGE_IMAGE, 0, y, TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    short lower = y + 0xe1;
    RESULTS_SPRITE_INIT(&sprite, BORDER_EDGE_IMAGE, 0, lower, TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BORDER_EDGE_IMAGE, 0xd0, y, TALLY_ORDER);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BORDER_EDGE_IMAGE, 0xd0, lower, TALLY_ORDER);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);

    y = body_y + 0xca;
    int j;
    for (j = 0; j < 3; j++) {
        RESULTS_SPRITE_INIT(&sprite, BORDER_ROW_IMAGE, BORDER_X, y,
                            TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
        sprite.x = BORDER_X + BORDER_PIECE_WIDTH;
        sprite_queue(&sprite);
        sprite.x = BORDER_X + 2 * BORDER_PIECE_WIDTH;
        sprite_queue(&sprite);
        sprite.x = BORDER_X + 3 * BORDER_PIECE_WIDTH;
        sprite_queue(&sprite);
        y += ROW_HEIGHT;
    }
    y = body_y + 0xca;
    for (j = 0; j < 3; j++) {
        RESULTS_SPRITE_INIT(&sprite, BORDER_ROW_END_IMAGE,
                            BORDER_X + 4 * BORDER_PIECE_WIDTH, y, TALLY_ORDER);
        sprite.alpha = level;
        sprite_queue(&sprite);
        y += ROW_HEIGHT;
    }

#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    y = body_y + 0xae;
    for (j = 0; j < TALLY_ROWS; j++) {
        label_init(&label, ROW_SEPARATOR_TEXT, 0x112, y, TALLY_ORDER,
                   FONT_OTHER);
        label.alpha = 0.7F;
        label_draw(&label);
        if (j < GAUGE_ROW) {
            y += ROW_HEIGHT;
        } else {
            y += TOTAL_ROW_HEIGHT;
        }
    }

#ifdef NGB_ARM64
    shape.off();
#endif
    y = body_y + 0x148;
    RESULTS_SPRITE_INIT(&sprite, BORDER_CLOSE_IMAGE, BORDER_X, y, TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite.x = BORDER_X + BORDER_PIECE_WIDTH;
    sprite_queue(&sprite);
    sprite.x = BORDER_X + 2 * BORDER_PIECE_WIDTH;
    sprite_queue(&sprite);
    sprite.x = BORDER_X + 3 * BORDER_PIECE_WIDTH;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BORDER_CLOSE_END_IMAGE,
                        BORDER_X + 4 * BORDER_PIECE_WIDTH, y, TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);

    y = body_y + 0xa2;
    RESULTS_SPRITE_INIT(&sprite, BAND_END_IMAGE, band_x[0], y, 0x1d1);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BAND_IMAGE, band_x[0] + 0x25, y, 0x1d1);
    sprite.alpha = level;
    sprite_queue(&sprite);
    short pair_x = band_x[1] + 0x6a;
    RESULTS_SPRITE_INIT(&sprite, BAND_IMAGE, pair_x, y, 0x1cf);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BAND_IMAGE, pair_x + 0x80, y, 0x1cf);
    sprite.alpha = level;
    sprite_queue(&sprite);
    pair_x = band_x[2] + 0x167;
    RESULTS_SPRITE_INIT(&sprite, BAND_INNER_RIGHT_IMAGE, pair_x, y, 0x1d0);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BAND_IMAGE, pair_x + 0x7e, y, 0x1d0);
    sprite.alpha = level;
    sprite_queue(&sprite);
    pair_x = band_x[3] + 0x22b;
    RESULTS_SPRITE_INIT(&sprite, BAND_IMAGE, pair_x, y, 0x1d1);
    sprite.alpha = level;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, BAND_END_IMAGE, pair_x + 0x80, y, 0x1d1);
    sprite.alpha = level;
    sprite_queue(&sprite);

#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::middle);
#endif
    short row_y = body_y + TIME_ROW_Y;
    unsigned short digit_width = float_to_int(DIGIT_WIDTH);
    unsigned short separator_width = float_to_int(SEPARATOR_WIDTH);
    RESULTS_SPRITE_INIT(&sprite, TIME_NAME_IMAGE, ROW_NAME_X,
                        row_y - ROW_NAME_RISE, TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    // @hack type: pass time_split four consecutive array elements in place of
    // separate locals
    unsigned short time[4];
    unsigned short minute_digits[NUMBER_DIGITS];
    unsigned short second_digits[NUMBER_DIGITS];
    time_split(results_counts_shown.time, &time[0], &time[1], &time[2],
               &time[3]);
    if (time[0] > 99) {
        time[0] = 99;
        time[1] = 59;
        time[2] = 59;
    }
    number_digits_split(digits, time[0], 2);
    number_digits_split(minute_digits, time[1], 2);
    number_digits_split(second_digits, time[2], 2);
    bar_width = digit_width * 6;
    short digit_x = COUNT_X;
    short amount_y;
    // @hack type: middle, a long double, holds the ceil result for the center
    // of the bar. the float_to_int argument can call ceil itself
    long double middle = ceil((double)(bar_width / 2 + separator_width));
    RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, float_to_int(middle) + COUNT_X,
                        row_y, BAR_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = (separator_width + bar_width) * (1.0F / BAR_IMAGE_WIDTH);
    sprite.color = color_pack(&color.x);
    sprite.alpha = row_alpha[TIME_ROW] * glow * level;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    for (j = 1; j >= 0; j--) {
        RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                            row_y, TALLY_ORDER);
        sprite.color = color_pack(&color.x);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                            row_y, DIGIT_FRONT_ORDER);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        digit_x += digit_width;
    }
    RESULTS_SPRITE_INIT(&sprite, DIGIT_BACK_IMAGE + DIGIT_SEPARATOR, digit_x,
                        row_y, TALLY_ORDER);
    sprite.color = color_pack(&color.x);
    sprite.alpha = row_alpha[TIME_ROW] * level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.scale_x = DIGIT_SCALE;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, DIGIT_FRONT_IMAGE + DIGIT_SEPARATOR, digit_x,
                        row_y, DIGIT_FRONT_ORDER);
    sprite.alpha = row_alpha[TIME_ROW] * level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.scale_x = DIGIT_SCALE;
    sprite_queue(&sprite);
    digit_x += separator_width;
    for (j = 1; j >= 0; j--) {
        RESULTS_SPRITE_INIT(&sprite, minute_digits[j] + DIGIT_BACK_IMAGE,
                            digit_x, row_y, TALLY_ORDER);
        sprite.color = color_pack(&color.x);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, minute_digits[j] + DIGIT_FRONT_IMAGE,
                            digit_x, row_y, DIGIT_FRONT_ORDER);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        digit_x += digit_width;
    }
    RESULTS_SPRITE_INIT(&sprite, DIGIT_BACK_IMAGE + DIGIT_SEPARATOR, digit_x,
                        row_y, TALLY_ORDER);
    sprite.color = color_pack(&color.x);
    sprite.alpha = row_alpha[TIME_ROW] * level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.scale_x = DIGIT_SCALE;
    sprite_queue(&sprite);
    RESULTS_SPRITE_INIT(&sprite, DIGIT_FRONT_IMAGE + DIGIT_SEPARATOR, digit_x,
                        row_y, DIGIT_FRONT_ORDER);
    sprite.alpha = row_alpha[TIME_ROW] * level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.scale_x = DIGIT_SCALE;
    sprite_queue(&sprite);
    digit_x += separator_width;
    for (j = 1; j >= 0; j--) {
        RESULTS_SPRITE_INIT(&sprite, second_digits[j] + DIGIT_BACK_IMAGE,
                            digit_x, row_y, TALLY_ORDER);
        sprite.color = color_pack(&color.x);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, second_digits[j] + DIGIT_FRONT_IMAGE,
                            digit_x, row_y, DIGIT_FRONT_ORDER);
        sprite.alpha = row_alpha[TIME_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        digit_x += digit_width;
    }

    if (amount_shown[TIME_ROW]) {
        digit_count = number_digits_split(
            digits, count_held(results_bonus_time, SCORE_MOST), NUMBER_DIGITS);
        float span = digit_width * digit_count;
        if (span > AMOUNT_WIDTH_MOST) {
            digit_width =
                float_to_int(floor(digit_width * (AMOUNT_WIDTH_MOST / span)));
        }
        digit_x = AMOUNT_RIGHT -
                  float_to_int(ceil((double)(digit_width * digit_count)));
        bar_width = digit_width * 6;
        short bar_x =
            AMOUNT_RIGHT - float_to_int(ceil((double)(bar_width / 2)));
        amount_y = amount_slide[TIME_ROW] + row_y;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, amount_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = OPAQUE_WHITE;
        sprite.alpha = bar_alpha[TIME_ROW] * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                amount_y, TALLY_ORDER);
            sprite.color = color_pack(&shadow.x);
            sprite.alpha = amount_alpha[TIME_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                amount_y, DIGIT_FRONT_ORDER);
            sprite.alpha = amount_alpha[TIME_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }

    row_y += ROW_HEIGHT;
    digit_width = float_to_int(DIGIT_WIDTH);
    // @hack redundant: separator_width set again here and at each row below,
    // though only the time's row reads it
    separator_width = float_to_int(SEPARATOR_WIDTH);
    RESULTS_SPRITE_INIT(&sprite, DEFEATS_NAME_IMAGE, ROW_NAME_X,
                        body_y + (TIME_ROW_Y + ROW_HEIGHT - ROW_NAME_RISE),
                        TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    {
        digit_count = number_digits_split(
            digits, count_held(results_counts_shown.defeats, COUNT_MOST),
            COUNT_DIGITS);
        bar_width = digit_width * digit_count;
        digit_x = COUNT_X;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE,
                            float_to_int(ceil((double)(bar_width / 2))) +
                                COUNT_X,
                            row_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = color_pack(&color.x);
        sprite.alpha = row_alpha[DEFEATS_ROW] * glow * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                row_y, TALLY_ORDER);
            sprite.color = color_pack(&color.x);
            sprite.alpha = row_alpha[DEFEATS_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                row_y, DIGIT_FRONT_ORDER);
            sprite.alpha = row_alpha[DEFEATS_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }
    if (amount_shown[DEFEATS_ROW]) {
        digit_count = number_digits_split(
            digits, count_held(results_bonus_defeats, SCORE_MOST),
            NUMBER_DIGITS);
        float span = digit_width * digit_count;
        if (span > AMOUNT_WIDTH_MOST) {
            digit_width =
                float_to_int(floor(digit_width * (AMOUNT_WIDTH_MOST / span)));
        }
        digit_x = AMOUNT_RIGHT -
                  float_to_int(ceil((double)(digit_width * digit_count)));
        bar_width = digit_width * 6;
        short bar_x =
            AMOUNT_RIGHT - float_to_int(ceil((double)(bar_width / 2)));
        amount_y = amount_slide[DEFEATS_ROW] + row_y;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, amount_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = OPAQUE_WHITE;
        sprite.alpha = bar_alpha[DEFEATS_ROW] * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                amount_y, TALLY_ORDER);
            sprite.color = color_pack(&shadow.x);
            sprite.alpha = amount_alpha[DEFEATS_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                amount_y, DIGIT_FRONT_ORDER);
            sprite.alpha = amount_alpha[DEFEATS_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }

    row_y += ROW_HEIGHT;
    digit_width = float_to_int(DIGIT_WIDTH);
    separator_width = float_to_int(SEPARATOR_WIDTH);
    RESULTS_SPRITE_INIT(
        &sprite, MONEY_NAME_IMAGE, ROW_NAME_X,
        body_y + (TIME_ROW_Y + MONEY_ROW * ROW_HEIGHT - ROW_NAME_RISE),
        TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    {
        digit_count = number_digits_split(
            digits, count_held(results_money, COUNT_MOST), COUNT_DIGITS);
        bar_width = digit_width * digit_count;
        digit_x = COUNT_X;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE,
                            float_to_int(ceil((double)(bar_width / 2))) +
                                COUNT_X,
                            row_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = color_pack(&color.x);
        sprite.alpha = row_alpha[MONEY_ROW] * glow * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                row_y, TALLY_ORDER);
            sprite.color = color_pack(&color.x);
            sprite.alpha = row_alpha[MONEY_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                row_y, DIGIT_FRONT_ORDER);
            sprite.alpha = row_alpha[MONEY_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }
    if (amount_shown[MONEY_ROW]) {
        digit_count = number_digits_split(
            digits, count_held(results_bonus_money, SCORE_MOST), NUMBER_DIGITS);
        // @bug logic: this amount's digits start at scale 1 and narrow past
        // AMOUNT_WIDTH_MOST. the others keep DIGIT_SCALE, so these draw up to
        // 25% wider
        float scale = 1.0F;
        float span = digit_width * digit_count;
        if (span > AMOUNT_WIDTH_MOST) {
            scale = AMOUNT_WIDTH_MOST / span;
            digit_width = float_to_int(floor(digit_width * scale));
        }
        digit_x = AMOUNT_RIGHT -
                  float_to_int(ceil((double)(digit_width * digit_count)));
        bar_width = digit_width * 6;
        short bar_x =
            AMOUNT_RIGHT - float_to_int(ceil((double)(bar_width / 2)));
        amount_y = amount_slide[MONEY_ROW] + row_y;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, amount_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = OPAQUE_WHITE;
        sprite.alpha = bar_alpha[MONEY_ROW] * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                amount_y, TALLY_ORDER);
            sprite.color = color_pack(&shadow.x);
            sprite.alpha = amount_alpha[MONEY_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = scale;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                amount_y, DIGIT_FRONT_ORDER);
            sprite.alpha = amount_alpha[MONEY_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = scale;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }

    row_y += ROW_HEIGHT;
    digit_width = float_to_int(DIGIT_WIDTH);
    separator_width = float_to_int(SEPARATOR_WIDTH);
    RESULTS_SPRITE_INIT(
        &sprite, GAUGE_NAME_IMAGE, ROW_NAME_X,
        body_y + (TIME_ROW_Y + GAUGE_ROW * ROW_HEIGHT - ROW_NAME_RISE),
        TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    meter_segments_queue(results_gauge_capacity, results_gauge_fill, 200,
                         row_alpha[GAUGE_ROW] * level, body_y);
    if (amount_shown[GAUGE_ROW]) {
        digit_count = number_digits_split(
            digits, count_held(results_bonus_gauge, SCORE_MOST), NUMBER_DIGITS);
        float span = digit_width * digit_count;
        if (span > AMOUNT_WIDTH_MOST) {
            digit_width =
                float_to_int(floor(digit_width * (AMOUNT_WIDTH_MOST / span)));
        }
        digit_x = AMOUNT_RIGHT -
                  float_to_int(ceil((double)(digit_width * digit_count)));
        bar_width = digit_width * 6;
        short bar_x =
            AMOUNT_RIGHT - float_to_int(ceil((double)(bar_width / 2)));
        amount_y = amount_slide[GAUGE_ROW] + row_y;
        RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, amount_y, BAR_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = bar_width * (1.0F / BAR_IMAGE_WIDTH);
        sprite.color = OPAQUE_WHITE;
        sprite.alpha = bar_alpha[GAUGE_ROW] * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
        for (j = digit_count - 1; j >= 0; j--) {
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                                amount_y, TALLY_ORDER);
            sprite.color = color_pack(&shadow.x);
            sprite.alpha = amount_alpha[GAUGE_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                                amount_y, DIGIT_FRONT_ORDER);
            sprite.alpha = amount_alpha[GAUGE_ROW] * level;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = DIGIT_SCALE;
            sprite_queue(&sprite);
            digit_x += digit_width;
        }
    }

    row_y += TOTAL_ROW_HEIGHT;
    digit_width = float_to_int(DIGIT_WIDTH);
    separator_width = float_to_int(SEPARATOR_WIDTH);
    RESULTS_SPRITE_INIT(&sprite, TOTAL_NAME_IMAGE, ROW_NAME_X,
                        body_y + (TIME_ROW_Y + GAUGE_ROW * ROW_HEIGHT +
                                  TOTAL_ROW_HEIGHT - ROW_NAME_RISE),
                        TALLY_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    digit_count = number_digits_split(
        digits, count_held(score + results_counted, SCORE_MOST), NUMBER_DIGITS);
    float span = digit_width * digit_count;
    if (span > AMOUNT_WIDTH_MOST) {
        digit_width =
            float_to_int(floor(digit_width * (AMOUNT_WIDTH_MOST / span)));
    }
    bar_width = digit_width * digit_count;
    digit_x = AMOUNT_RIGHT - float_to_int(ceil((double)bar_width));
    short bar_x = AMOUNT_RIGHT - float_to_int(ceil((double)(bar_width / 2)));
    float total_width = (float)bar_width;
    RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, row_y, BAR_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    float bar_scale = total_width * (1.0F / BAR_IMAGE_WIDTH);
    sprite.scale_x = total_width * (1.0F / BAR_IMAGE_WIDTH);
    sprite.color = color_pack(&total_color.x);
    sprite.alpha = row_alpha[TOTAL_ROW] * glow * level;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    for (j = digit_count - 1; j >= 0; j--) {
        RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_BACK_IMAGE, digit_x,
                            row_y, TALLY_ORDER);
        sprite.color = color_pack(&total_color.x);
        sprite.alpha = row_alpha[TOTAL_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        RESULTS_SPRITE_INIT(&sprite, digits[j] + DIGIT_FRONT_IMAGE, digit_x,
                            row_y, DIGIT_FRONT_ORDER);
        sprite.alpha = row_alpha[TOTAL_ROW] * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = DIGIT_SCALE;
        sprite_queue(&sprite);
        digit_x += digit_width;
    }
    for (j = 0; j < BONUS_ROWS; j++) {
        if (glint_shown[j]) {
            RESULTS_SPRITE_INIT(&sprite, BAR_IMAGE, bar_x, row_y, BAR_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = bar_scale;
            sprite.color = OPAQUE_WHITE;
            sprite.alpha = glint_alpha[j] * level;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
    }

    for (i = 0; i < BONUS_ROWS; i++) {
        if (star_shown[i]) {
            RESULTS_SPRITE_INIT(&sprite, STAR_IMAGE, star_x[i] + STAR_X,
                                STAR_Y + i * ROW_HEIGHT, FLASH_ORDER);
            sprite.alpha = star_alpha[i] * level;
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = star_scale[i];
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
    }
    // @bug logic: the stars loop leaves i at BONUS_ROWS. all row flashes draw
    // three pixels above the total flash, leaving their own rows dark
    y = FLASH_Y + i * ROW_HEIGHT;
    for (j = 0; j < BONUS_ROWS; j++) {
        if (flash_shown[j]) {
            RESULTS_SPRITE_INIT(&sprite, FLASH_IMAGE, FLASH_X, y, FLASH_ORDER);
            sprite.alpha = flash_alpha[j] * level;
            sprite_queue(&sprite);
        }
    }
    if (flashing) {
        RESULTS_SPRITE_INIT(&sprite, FLASH_IMAGE, FLASH_X,
                            FLASH_Y + GAUGE_ROW * ROW_HEIGHT + TOTAL_ROW_HEIGHT,
                            FLASH_ORDER);
        sprite.alpha = level * flash_level;
        sprite_queue(&sprite);
    }
}
