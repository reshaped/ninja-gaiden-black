// draws the score panel: the total, three bonus rows below it as they count
// into the total, and the blow_tally row

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/mode.h"
#include "game/score.h"
#include "hud/combo.h"
#include "hud/hud.h"
#include "hud/score_panel.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "render/color.h"
#include "save/saved_game.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/digits.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "hud/score_panel_draw/values.inc"

#define PANEL_SCALE 0.9F
// the game keeps this one among its read-only tables
extern const float label_scale = 0.75F * PANEL_SCALE;
#define COUNT_SCALE (0.6F * PANEL_SCALE)
#define AMOUNT_SCALE (0.7F * PANEL_SCALE)
// the width a bar or a mark allows each digit of a count, and of an amount,
// in pixels. number_digits_queue sets digits 10 pixels apart at COUNT_SCALE
// and 12 at AMOUNT_SCALE
#define COUNT_DIGIT_WIDTH (12.0F * PANEL_SCALE)
#define AMOUNT_DIGIT_WIDTH (14.0F * PANEL_SCALE)

// the panel's columns, in pixels right of score_panel.x: its labels, its
// counts and its amounts
#define LABEL_X 90
#define COUNT_X 147
#define AMOUNT_X 144
#define ICON_LEFT 14 // the pixels each icon stands left of its row's label

// the total's places down the screen, in pixels: its label, its count, and
// its icon and bar. a row's label, count, icon and bar stand ROW_HEIGHT times
// its ScoreRow below the total's. a row's amount starts level with its
// count
#define LABEL_Y 102
#define COUNT_Y 99
#define BAR_Y 79
#define ROW_HEIGHT 23

// where the draw list sorts the panel's icons, counts and bars
#define PANEL_ORDER 0x1eb
#define BAR_IMAGE_WIDTH 22.0F // the width of a bar's middle, unscaled
// icon, bar middle and bar end images for the total and the rows
#define TOTAL_ICON_IMAGE 0x13c
#define ROW_ICON_IMAGE 0x139
#define TOTAL_BAR_IMAGE 0x13d
#define TOTAL_BAR_END_IMAGE 0x13e
#define BAR_IMAGE 0x13a
#define BAR_END_IMAGE 0x13b

// a mark is centred on a span of the width it allows its digits and
// MARK_MARGIN pixels more. the span starts MARK_MARGIN / 2 pixels left of the
// digits. the mark's image is MARK_IMAGE_WIDTH pixels wide
#define MARK_MARGIN 40
#define MARK_IMAGE_WIDTH 32.0F
#define MARK_DROP 10 // the pixels an amount's mark stands below the amount
// an amount's mark, and a tally's, is AMOUNT_MARK_SCALE_X of its span wide.
// its height is AMOUNT_MARK_SCALE_Y times its image's
#define AMOUNT_MARK_SCALE_X 0.7F
#define AMOUNT_MARK_SCALE_Y 1.05F

// the labels' texts: a row's is ROW_LABEL_TEXT_ID plus its ScoreRow
#define ROW_LABEL_TEXT_ID 0x62
#define BLOW_TALLY_LABEL_TEXT_ID 0x69
#define LABEL_UNREAD 120.0F

unsigned char score_time_queue(short x, short y, float scale, float alpha);
void score_text_draw(short x, short y, float scale, float alpha,
                     const char *text, float unread);
void score_bar_queue(short x, short y, float width, float alpha);
unsigned char score_amount_queue(short x, short y, float alpha,
                                 unsigned int value);

// score_total_scale scales the label, count and bar width per digit. no code
// writes score_total_scale, score_total_width_pad or score_total_drop
float score_total_scale = SCORE_TOTAL_SCALE_INITIAL;

float score_total_width_pad; // the pixels added to the total's bar

int score_total_drop; // the pixels the total's label and count move down

// vertical position and rise distance of a tally value, in pixels
#define TALLY_VALUE_Y 211
#define TALLY_RISE_HEIGHT 92.0F

// draw below the panel during the counting phase. use the panel's x position
// and hud_level for opacity. the label fades as the value rises, leaving a
// flash at its starting position
void tally_row_draw(const TallyTimeline *timeline, const short *x,
                    const Tally *tally, unsigned int value,
                    unsigned int label_id, float unread)
{
    unsigned int digits = 1;
    unsigned int left = value;
    while (left >= 10) {
        left /= 10;
        digits++;
    }
    if (tally->counting.running != 1) {
        return;
    }
    if (tally->counting.steps > timeline->label.from &&
        tally->counting.steps < timeline->label.to) {
        short label_x = *x + LABEL_X;
        const char *label = text_for(label_id, text_language);
        float fade = 1.0F;
        if (tally->counting.steps > timeline->label_fade.from &&
            tally->counting.steps < timeline->label_fade.to) {
            fade = 1.0F -
                   (float)(tally->counting.steps - timeline->label_fade.from) /
                       (float)(timeline->label_fade.to -
                               timeline->label_fade.from);
        }
        // @hack link: forwarding the unused argument to score_text_draw keeps
        // score_panel_draw passing LABEL_UNREAD
        score_text_draw(label_x, LABEL_Y + ROW_HEIGHT * SCORE_ROWS, label_scale,
                        hud_level * fade, label, unread);
    }
    if (tally->counting.steps > timeline->value.from &&
        tally->counting.steps < timeline->value.to) {
        short value_x = *x + AMOUNT_X;
        int drop = 0;
        if (tally->counting.steps > timeline->value_rise.from &&
            tally->counting.steps < timeline->value_rise.to) {
            float t =
                (float)(tally->counting.steps - timeline->value_rise.from) /
                (float)(timeline->value_rise.to - timeline->value_rise.from);
            drop = -float_to_int(t * t * TALLY_RISE_HEIGHT);
        }
        score_amount_queue(value_x, drop + TALLY_VALUE_Y, hud_level, value);
    }
    if (tally->counting.steps > timeline->mark.from &&
        tally->counting.steps < timeline->mark.to) {
        short mark_x = *x + AMOUNT_X - MARK_MARGIN / 2;
        float mark_width = digits * AMOUNT_DIGIT_WIDTH + MARK_MARGIN;
        float t = (float)(tally->counting.steps - timeline->mark.from) /
                  (float)(timeline->mark.to - timeline->mark.from);
        score_mark_queue(
            float_to_int(mark_width * 0.5F) + mark_x, TALLY_VALUE_Y + MARK_DROP,
            (mark_width / MARK_IMAGE_WIDTH) * AMOUNT_MARK_SCALE_X,
            AMOUNT_MARK_SCALE_Y,
            (t < 0.5F ? t * 2.0F : ((t - 0.5F) * -2.0F) + 1.0F) * hud_level);
    }
}

#define TALLY_GLOW 0.7F // the alpha a tally's glow on the total starts at

// fade the glow on the total from TALLY_GLOW toward zero during the active
// phase's glow interval. return zero outside that interval. scoring takes
// priority when both phases run
float tally_glow(const Tally *tally)
{
    float glow = 0.0F;
    const TallyPhase *phase = 0;
    const TallyTimeline *timeline = 0;
    if (tally->scoring.running == 1) {
        phase = &tally->scoring;
        timeline = &tally_scoring_timeline;
    } else if (tally->counting.running == 1) {
        phase = &tally->counting;
        timeline = &tally_counting_timeline;
    }
    if (phase && timeline) {
        unsigned int steps = phase->steps;
        if (steps > timeline->glow.from && steps < timeline->glow.to) {
            glow =
                (1.0F - (float)(steps - timeline->glow.from) /
                            (float)(timeline->glow.to - timeline->glow.from)) *
                TALLY_GLOW;
        }
    }
    return glow;
}

#define REACTION_AMOUNT SCORE_ROWS
#define AMOUNTS (REACTION_AMOUNT + 1)

// the steps of a counting state
#define COUNT_FADE_STEPS 10 // each row's count fades into its amount
#define FLASH_STEPS 30 // the amounts' flash lights up, or goes out
#define RISE_START 90 // the amounts start to rise into the total
#define ROWS_OUT_START 160 // the rows start to fade out
// a level-end bonus lights the total when paid and fades by ROWS_OUT_START. the
// standalone streak animation lights it at STREAK_LANDS_AT, five steps after
// payment, using STREAK_GLOW
#define AMOUNT_GLOW 0.3F
#define STREAK_LANDS_AT 100
#define STREAK_GLOW 0.7F

// the width of a bar under a count of one digit, in pixels. each further
// digit adds the width it is allowed
#define BAR_LEAST_WIDTH 55.0F
// right edge of a minimum-width bar, in pixels from the count's x
#define BAR_END_X 5

// the standalone streak animation uses GLOW_TIME. GLOW_UNLIT stays dark
#define GLOW_STREAK 0
#define GLOW_TIME 1
#define GLOW_UNLIT 2
#define GLOW_DEFEATS 3
#define GLOW_REACTION_TALLY 4
#define GLOW_BLOW_TALLY 5
#define GLOWS 6

#define TOTAL_DIGITS_MOST 9
#define STREAK_DIGITS_MOST 3
#define DEFEATS_DIGITS_MOST 5
// the pixels the total's mark allows a digit, whatever the total's scale
#define TOTAL_MARK_DIGIT_WIDTH 12.0F
#define TOTAL_MARK_Y 108 // the total's marks' place down, in pixels

void score_panel_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    const ComboCounter *counter = &combo_counters[combo_current];
    const SavedGame *save = &saved_game;
    if (score_panel.state == SCORE_PANEL_HIDDEN) {
        return;
    }
    float amount_alpha[AMOUNTS];
    float flash_alpha[AMOUNTS];
    // each amount's offset down, in pixels, which its rise makes negative
    short amount_drop[AMOUNTS] = {0, 0, 0, 0, 0};
    float glow[GLOWS];
    glow[GLOW_STREAK] = glow[GLOW_TIME] = glow[GLOW_UNLIT] =
        glow[GLOW_DEFEATS] = glow[GLOW_REACTION_TALLY] = glow[GLOW_BLOW_TALLY] =
            0.0F;
    switch (score_panel.state) {
    case SCORE_PANEL_COUNTING_STREAK: {
        int step = SCORE_STREAK_STEPS - score_panel.steps_left;
        score_panel.progress = step * (1.0F / SCORE_STREAK_STEPS);
        if (step <= COUNT_FADE_STEPS) {
            amount_alpha[SCORE_ROW_STREAK] = step * (1.0F / COUNT_FADE_STEPS);
        } else if (step >= STREAK_LANDS_AT) {
            amount_alpha[SCORE_ROW_STREAK] = 0.0F;
        } else {
            amount_alpha[SCORE_ROW_STREAK] = 1.0F;
        }
        // the count fades out into its amount, and back in after the flash
        if (step <= COUNT_FADE_STEPS) {
            score_panel.count_fade[SCORE_ROW_STREAK] =
                1.0F - step * (1.0F / COUNT_FADE_STEPS);
        } else if (step >= 2 * FLASH_STEPS &&
                   step <= 2 * FLASH_STEPS + COUNT_FADE_STEPS) {
            score_panel.count_fade[SCORE_ROW_STREAK] =
                (step - 2 * FLASH_STEPS) * (1.0F / COUNT_FADE_STEPS);
        }
        if (step <= FLASH_STEPS) {
            flash_alpha[SCORE_ROW_STREAK] = step * (1.0F / FLASH_STEPS);
        } else if (step <= 2 * FLASH_STEPS) {
            flash_alpha[SCORE_ROW_STREAK] =
                1.0F - (step - FLASH_STEPS) * (1.0F / FLASH_STEPS);
        } else {
            flash_alpha[SCORE_ROW_STREAK] = 0.0F;
        }
        if (step >= RISE_START && step <= STREAK_LANDS_AT) {
            float t =
                (step - RISE_START) * (1.0F / (STREAK_LANDS_AT - RISE_START));
            amount_drop[SCORE_ROW_STREAK] =
                -float_to_int(t * t * (ROW_HEIGHT * SCORE_ROW_STREAK));
        } else {
            amount_drop[SCORE_ROW_STREAK] = 0;
        }
        if (step >= STREAK_LANDS_AT && step <= SCORE_STREAK_STEPS) {
            glow[GLOW_TIME] =
                (1.0F - (step - STREAK_LANDS_AT) *
                            (1.0F / (SCORE_STREAK_STEPS - STREAK_LANDS_AT))) *
                STREAK_GLOW;
        } else {
            glow[GLOW_TIME] = 0.0F;
        }
        amount_drop[SCORE_ROW_DEFEATS] = 0;
        amount_drop[SCORE_ROW_TIME] = 0;
        amount_alpha[SCORE_ROW_DEFEATS] = 0.0F;
        amount_alpha[SCORE_ROW_TIME] = 0.0F;
        flash_alpha[SCORE_ROW_DEFEATS] = 0.0F;
        flash_alpha[SCORE_ROW_TIME] = 0.0F;
        glow[GLOW_UNLIT] = 0.0F;
        glow[GLOW_DEFEATS] = 0.0F;
        break;
    }
    case SCORE_PANEL_COUNTING_TIMED:
    case SCORE_PANEL_COUNTING: {
        int step = SCORE_COUNTING_STEPS - score_panel.steps_left;
        score_panel.progress = step * (1.0F / SCORE_COUNTING_STEPS);
        if (step <= COUNT_FADE_STEPS) {
            float t = step * (1.0F / COUNT_FADE_STEPS);
            float fade = 1.0F - t;
            score_panel.count_fade[SCORE_ROW_STREAK] =
                score_panel.count_fade[SCORE_ROW_DEFEATS] = fade;
            amount_alpha[SCORE_ROW_STREAK] = amount_alpha[SCORE_ROW_DEFEATS] =
                t;
            if (score_panel.time_row_state) {
                score_panel.count_fade[SCORE_ROW_TIME] = fade;
                amount_alpha[SCORE_ROW_TIME] = t;
            } else if (save->online_map < MAP_NONE) {
                score_panel.count_fade[SCORE_ROW_TIME] = fade;
                amount_alpha[SCORE_ROW_TIME] = t;
            } else {
                float time_fade =
                    score_panel.amounts[SCORE_ROW_TIME] > 0 ? fade : 0.0F;
                score_panel.count_fade[SCORE_ROW_TIME] = time_fade;
                amount_alpha[SCORE_ROW_TIME] =
                    score_panel.amounts[SCORE_ROW_TIME] > 0 ? t : 0.0F;
            }
        } else {
            if (step >= SCORE_STREAK_ADD_AT) {
                amount_alpha[SCORE_ROW_STREAK] = 0.0F;
            } else {
                amount_alpha[SCORE_ROW_STREAK] = 1.0F;
            }
            if (step >= SCORE_DEFEATS_ADD_AT) {
                amount_alpha[SCORE_ROW_DEFEATS] = 0.0F;
            } else {
                amount_alpha[SCORE_ROW_DEFEATS] = 1.0F;
            }
            if (score_panel.time_row_state == SCORE_PANEL_AT_REST ||
                score_panel.amounts[SCORE_ROW_TIME] > 0 ||
                save->online_map < MAP_NONE) {
                if (step >= SCORE_TIME_ADD_AT) {
                    amount_alpha[SCORE_ROW_TIME] = 0.0F;
                } else {
                    amount_alpha[SCORE_ROW_TIME] = 1.0F;
                }
            } else {
                amount_alpha[SCORE_ROW_TIME] = 0.0F;
            }
        }
        if (step <= FLASH_STEPS) {
            flash_alpha[SCORE_ROW_STREAK] = flash_alpha[SCORE_ROW_DEFEATS] =
                step * (1.0F / FLASH_STEPS);
            if (score_panel.time_row_state || save->online_map < MAP_NONE) {
                flash_alpha[SCORE_ROW_TIME] = step * (1.0F / FLASH_STEPS);
            } else if (score_panel.amounts[SCORE_ROW_TIME] > 0) {
                flash_alpha[SCORE_ROW_TIME] = step * (1.0F / FLASH_STEPS);
            } else {
                flash_alpha[SCORE_ROW_TIME] = 0.0F;
            }
        } else if (step <= 2 * FLASH_STEPS) {
            flash_alpha[SCORE_ROW_STREAK] = flash_alpha[SCORE_ROW_DEFEATS] =
                1.0F - (step - FLASH_STEPS) * (1.0F / FLASH_STEPS);
            if (score_panel.time_row_state || save->online_map < MAP_NONE) {
                flash_alpha[SCORE_ROW_TIME] =
                    1.0F - (step - FLASH_STEPS) * (1.0F / FLASH_STEPS);
            } else if (score_panel.amounts[SCORE_ROW_TIME] > 0) {
                flash_alpha[SCORE_ROW_TIME] =
                    1.0F - (step - FLASH_STEPS) * (1.0F / FLASH_STEPS);
            } else {
                flash_alpha[SCORE_ROW_TIME] = 0.0F;
            }
        } else {
            flash_alpha[SCORE_ROW_STREAK] = flash_alpha[SCORE_ROW_DEFEATS] =
                flash_alpha[SCORE_ROW_TIME] = 0.0F;
        }
        if (step >= RISE_START && step <= SCORE_STREAK_ADD_AT) {
            float t = (step - RISE_START) *
                      (1.0F / (SCORE_STREAK_ADD_AT - RISE_START));
            amount_drop[SCORE_ROW_STREAK] =
                -float_to_int(t * t * (ROW_HEIGHT * SCORE_ROW_STREAK));
        } else {
            amount_drop[SCORE_ROW_STREAK] = 0;
        }
        if (step >= RISE_START && step <= SCORE_DEFEATS_ADD_AT) {
            float t = (step - RISE_START) *
                      (1.0F / (SCORE_DEFEATS_ADD_AT - RISE_START));
            amount_drop[SCORE_ROW_DEFEATS] =
                -float_to_int(t * t * (ROW_HEIGHT * SCORE_ROW_DEFEATS));
        } else {
            amount_drop[SCORE_ROW_DEFEATS] = 0;
        }
        if (score_panel.time_row_state ||
            score_panel.amounts[SCORE_ROW_TIME] > 0 ||
            save->online_map < MAP_NONE) {
            if (step >= RISE_START && step <= SCORE_TIME_ADD_AT) {
                float t = (step - RISE_START) *
                          (1.0F / (SCORE_TIME_ADD_AT - RISE_START));
                amount_drop[SCORE_ROW_TIME] =
                    -float_to_int(t * t * (ROW_HEIGHT * SCORE_ROW_TIME));
            } else {
                amount_drop[SCORE_ROW_TIME] = 0;
            }
        }
        // reaction_score's rise, which no row draws
        if (step >= RISE_START && step <= REACTION_SCORE_ADD_AT) {
            float t = (step - RISE_START) *
                      (1.0F / (REACTION_SCORE_ADD_AT - RISE_START));
            amount_drop[REACTION_AMOUNT] =
                -float_to_int(t * t * (ROW_HEIGHT * REACTION_AMOUNT));
        }
        if (step >= SCORE_STREAK_ADD_AT && step <= ROWS_OUT_START) {
            glow[GLOW_STREAK] =
                (1.0F - (step - SCORE_STREAK_ADD_AT) *
                            (1.0F / (ROWS_OUT_START - SCORE_STREAK_ADD_AT))) *
                AMOUNT_GLOW;
        } else {
            glow[GLOW_STREAK] = 0.0F;
        }
        if (step >= SCORE_DEFEATS_ADD_AT && step <= ROWS_OUT_START) {
            glow[GLOW_DEFEATS] =
                (1.0F - (step - SCORE_DEFEATS_ADD_AT) *
                            (1.0F / (ROWS_OUT_START - SCORE_DEFEATS_ADD_AT))) *
                AMOUNT_GLOW;
        } else {
            glow[GLOW_DEFEATS] = 0.0F;
        }
        if (score_panel.time_row_state ||
            score_panel.amounts[SCORE_ROW_TIME] > 0 ||
            save->online_map < MAP_NONE) {
            if (step >= SCORE_TIME_ADD_AT && step <= ROWS_OUT_START) {
                glow[GLOW_TIME] =
                    (1.0F - (step - SCORE_TIME_ADD_AT) *
                                (1.0F / (ROWS_OUT_START - SCORE_TIME_ADD_AT))) *
                    AMOUNT_GLOW;
            } else {
                glow[GLOW_TIME] = 0.0F;
            }
        }
        if (step < ROWS_OUT_START) {
            score_panel.row_fade[SCORE_ROW_STREAK] =
                score_panel.row_fade[SCORE_ROW_DEFEATS] = 1.0F;
        } else if (step <= SCORE_COUNTING_STEPS) {
            score_panel.row_fade[SCORE_ROW_STREAK] =
                score_panel.row_fade[SCORE_ROW_DEFEATS] =
                    1.0F - (step - ROWS_OUT_START) *
                               (1.0F / (SCORE_COUNTING_STEPS - ROWS_OUT_START));
        } else {
            score_panel.row_fade[SCORE_ROW_STREAK] =
                score_panel.row_fade[SCORE_ROW_DEFEATS] = 0.0F;
        }
        if (score_panel.time_row_state ||
            score_panel.amounts[SCORE_ROW_TIME] > 0 ||
            save->online_map < MAP_NONE) {
            if (step < ROWS_OUT_START) {
                score_panel.row_fade[SCORE_ROW_TIME] = 1.0F;
            } else if (step <= SCORE_COUNTING_STEPS) {
                score_panel.row_fade[SCORE_ROW_TIME] =
                    1.0F - (step - ROWS_OUT_START) *
                               (1.0F / (SCORE_COUNTING_STEPS - ROWS_OUT_START));
            } else {
                score_panel.row_fade[SCORE_ROW_TIME] = 0.0F;
            }
        } else {
            score_panel.row_fade[SCORE_ROW_TIME] = 0.0F;
        }
        break;
    }
    default:
        amount_drop[SCORE_ROW_STREAK] = 0;
        amount_alpha[SCORE_ROW_STREAK] = 0.0F;
        flash_alpha[SCORE_ROW_STREAK] = 0.0F;
        glow[GLOW_STREAK] = 0.0F;
        glow[GLOW_TIME] = 0.0F;
        amount_drop[SCORE_ROW_DEFEATS] = 0;
        amount_drop[SCORE_ROW_TIME] = 0;
        amount_alpha[SCORE_ROW_DEFEATS] = 0.0F;
        amount_alpha[SCORE_ROW_TIME] = 0.0F;
        flash_alpha[SCORE_ROW_DEFEATS] = 0.0F;
        flash_alpha[SCORE_ROW_TIME] = 0.0F;
        glow[GLOW_UNLIT] = 0.0F;
        glow[GLOW_DEFEATS] = 0.0F;
        break;
    }
    if (score_panel.foe_seen == 1) {
        glow[GLOW_REACTION_TALLY] = tally_glow(&reaction_tally);
        glow[GLOW_BLOW_TALLY] = tally_glow(&blow_tally);
    } else {
        glow[GLOW_REACTION_TALLY] = 0.0F;
        glow[GLOW_BLOW_TALLY] = 0.0F;
    }

    short label_x = score_panel.x + LABEL_X;
    score_text_draw(
        label_x, score_total_drop + LABEL_Y, score_total_scale * label_scale,
        score_panel.level * hud_level,
        text_for(ROW_LABEL_TEXT_ID + SCORE_ROW_TOTAL, text_language),
        LABEL_UNREAD);
    Sprite sprite;
    sprite_init(&sprite, TOTAL_ICON_IMAGE, label_x - ICON_LEFT, BAR_Y,
                PANEL_ORDER);
    sprite.alpha = score_panel.level * hud_level;
    sprite_queue(&sprite);
    short count_x = score_panel.x + COUNT_X;
    sprite_init(&sprite, DIGITS_IMAGE, count_x, score_total_drop + COUNT_Y,
                PANEL_ORDER);
    sprite.scale_x = sprite.scale_y = score_total_scale * COUNT_SCALE;
    sprite.alpha =
        score_panel.count_fade[SCORE_ROW_TOTAL] * score_panel.level * hud_level;
    Vector blue = {129.0F, 129.0F, 255.0F, 128.0F};
    unsigned char digits = number_digits_queue(
        &sprite, save->score, TOTAL_DIGITS_MOST, color_pack(&blue.x), 0);
    // @hack spelling: each row uses float_to_int even for constants
    count_x += BAR_END_X - float_to_int(BAR_LEAST_WIDTH);
    sprite_init(&sprite, TOTAL_BAR_IMAGE, count_x, BAR_Y, PANEL_ORDER);
    float width =
        (digits < 2 ? BAR_LEAST_WIDTH
                    : (digits - 1) * score_total_scale * COUNT_DIGIT_WIDTH +
                          BAR_LEAST_WIDTH) +
        score_total_width_pad;
    sprite.scale_x = FLOAT_QUOTIENT(width, BAR_IMAGE_WIDTH);
    sprite.alpha = score_panel.level * hud_level;
    sprite_queue(&sprite);
    sprite_init(&sprite, TOTAL_BAR_END_IMAGE, count_x + float_to_int(width),
                BAR_Y, PANEL_ORDER);
    sprite.alpha = score_panel.level * hud_level;
    sprite_queue(&sprite);
    short mark_x = score_panel.x + COUNT_X - MARK_MARGIN / 2;
    float mark_width = digits * TOTAL_MARK_DIGIT_WIDTH + MARK_MARGIN;
    // @bug logic: the loop stops before GLOW_BLOW_TALLY, so blow_tally's
    // glow, worked out above, never shows
    for (int i = 0; i < GLOW_BLOW_TALLY; i++) {
        score_mark_queue(float_to_int(mark_width * 0.5F) + mark_x, TOTAL_MARK_Y,
                         mark_width / MARK_IMAGE_WIDTH, 1.0F,
                         glow[i] * score_panel.level * hud_level);
    }

    label_x = score_panel.x + LABEL_X;
    score_text_draw(
        label_x, LABEL_Y + ROW_HEIGHT * SCORE_ROW_STREAK, label_scale,
        score_panel.level * hud_level * score_panel.row_fade[SCORE_ROW_STREAK],
        text_for(ROW_LABEL_TEXT_ID + SCORE_ROW_STREAK, text_language),
        LABEL_UNREAD);
    sprite_init(&sprite, ROW_ICON_IMAGE, label_x - ICON_LEFT,
                BAR_Y + ROW_HEIGHT * SCORE_ROW_STREAK, PANEL_ORDER);
    sprite.alpha =
        score_panel.level * hud_level * score_panel.row_fade[SCORE_ROW_STREAK];
    sprite_queue(&sprite);
    count_x = score_panel.x + COUNT_X;
    sprite_init(&sprite, DIGITS_IMAGE, count_x,
                COUNT_Y + ROW_HEIGHT * SCORE_ROW_STREAK, PANEL_ORDER);
    sprite.scale_x = counter->sprites[COMBO_SPRITE_COUNT].scale_x * COUNT_SCALE;
    sprite.scale_y = counter->sprites[COMBO_SPRITE_COUNT].scale_y * COUNT_SCALE;
    sprite.alpha = score_panel.level * hud_level *
                   score_panel.count_fade[SCORE_ROW_STREAK];
    unsigned short count = save->streak_on ? save->level_streak_hits : 0;
    Vector red = {255.0F, 0.0F, 0.0F, 128.0F};
    digits = number_digits_queue(&sprite, count, STREAK_DIGITS_MOST,
                                 color_pack(&red.x), 0);
    count_x += BAR_END_X - float_to_int(BAR_LEAST_WIDTH);
    if (digits < 2) {
        width = BAR_LEAST_WIDTH;
    } else {
        width = (digits - 1) * COUNT_DIGIT_WIDTH + BAR_LEAST_WIDTH;
    }
    score_bar_queue(count_x, BAR_Y + ROW_HEIGHT * SCORE_ROW_STREAK, width,
                    score_panel.level * hud_level *
                        score_panel.row_fade[SCORE_ROW_STREAK]);
    short amount_x = score_panel.x + AMOUNT_X;
    short amount_y =
        amount_drop[SCORE_ROW_STREAK] + COUNT_Y + ROW_HEIGHT * SCORE_ROW_STREAK;
    digits = score_amount_queue(amount_x, amount_y,
                                score_panel.level * hud_level *
                                    amount_alpha[SCORE_ROW_STREAK],
                                score_panel.amounts[SCORE_ROW_STREAK]);
    mark_width = digits * AMOUNT_DIGIT_WIDTH + MARK_MARGIN;
    score_mark_queue(
        float_to_int(mark_width * 0.5F) + amount_x - MARK_MARGIN / 2,
        amount_y + MARK_DROP,
        (mark_width / MARK_IMAGE_WIDTH) * AMOUNT_MARK_SCALE_X,
        AMOUNT_MARK_SCALE_Y,
        score_panel.level * hud_level * flash_alpha[SCORE_ROW_STREAK]);

    label_x = score_panel.x + LABEL_X;
    score_text_draw(
        label_x, LABEL_Y + ROW_HEIGHT * SCORE_ROW_DEFEATS, label_scale,
        score_panel.level * hud_level * score_panel.row_fade[SCORE_ROW_DEFEATS],
        text_for(ROW_LABEL_TEXT_ID + SCORE_ROW_DEFEATS, text_language),
        LABEL_UNREAD);
    sprite_init(&sprite, ROW_ICON_IMAGE, label_x - ICON_LEFT,
                BAR_Y + ROW_HEIGHT * SCORE_ROW_DEFEATS, PANEL_ORDER);
    sprite.alpha =
        score_panel.level * hud_level * score_panel.row_fade[SCORE_ROW_DEFEATS];
    sprite_queue(&sprite);
    count_x = score_panel.x + COUNT_X;
    sprite_init(&sprite, DIGITS_IMAGE, count_x,
                COUNT_Y + ROW_HEIGHT * SCORE_ROW_DEFEATS, PANEL_ORDER);
    sprite.scale_x = sprite.scale_y = COUNT_SCALE;
    sprite.alpha = score_panel.level * hud_level *
                   score_panel.count_fade[SCORE_ROW_DEFEATS];
    digits = number_digits_queue(&sprite, save->level_defeats,
                                 DEFEATS_DIGITS_MOST, color_pack(&red.x), 0);
    count_x += BAR_END_X - float_to_int(BAR_LEAST_WIDTH);
    if (digits < 2) {
        width = BAR_LEAST_WIDTH;
    } else {
        width = (digits - 1) * COUNT_DIGIT_WIDTH + BAR_LEAST_WIDTH;
    }
    score_bar_queue(count_x, BAR_Y + ROW_HEIGHT * SCORE_ROW_DEFEATS, width,
                    score_panel.level * hud_level *
                        score_panel.row_fade[SCORE_ROW_DEFEATS]);
    amount_x = score_panel.x + AMOUNT_X;
    amount_y = amount_drop[SCORE_ROW_DEFEATS] + COUNT_Y +
               ROW_HEIGHT * SCORE_ROW_DEFEATS;
    digits = score_amount_queue(amount_x, amount_y,
                                score_panel.level * hud_level *
                                    amount_alpha[SCORE_ROW_DEFEATS],
                                score_panel.amounts[SCORE_ROW_DEFEATS]);
    mark_width = digits * AMOUNT_DIGIT_WIDTH + MARK_MARGIN;
    score_mark_queue(
        float_to_int(mark_width * 0.5F) + amount_x - MARK_MARGIN / 2,
        amount_y + MARK_DROP,
        (mark_width / MARK_IMAGE_WIDTH) * AMOUNT_MARK_SCALE_X,
        AMOUNT_MARK_SCALE_Y,
        score_panel.level * hud_level * flash_alpha[SCORE_ROW_DEFEATS]);

    label_x = score_panel.x + LABEL_X;
    score_text_draw(label_x, LABEL_Y + ROW_HEIGHT * SCORE_ROW_TIME, label_scale,
                    score_panel.level * hud_level *
                        score_panel.row_fade[SCORE_ROW_TIME],
                    text_for(ROW_LABEL_TEXT_ID + SCORE_ROW_TIME, text_language),
                    LABEL_UNREAD);
    sprite_init(&sprite, ROW_ICON_IMAGE, label_x - ICON_LEFT,
                BAR_Y + ROW_HEIGHT * SCORE_ROW_TIME, PANEL_ORDER);
    sprite.alpha =
        score_panel.level * hud_level * score_panel.row_fade[SCORE_ROW_TIME];
    sprite_queue(&sprite);
    count_x = score_panel.x + COUNT_X;
    digits = score_time_queue(
        count_x, COUNT_Y + ROW_HEIGHT * SCORE_ROW_TIME, COUNT_SCALE,
        score_panel.level * hud_level * score_panel.count_fade[SCORE_ROW_TIME]);
    count_x += BAR_END_X - float_to_int(BAR_LEAST_WIDTH);
    if (digits < 2) {
        width = BAR_LEAST_WIDTH;
    } else {
        width = (digits - 1) * COUNT_DIGIT_WIDTH + BAR_LEAST_WIDTH;
    }
    score_bar_queue(count_x, BAR_Y + ROW_HEIGHT * SCORE_ROW_TIME, width,
                    score_panel.level * hud_level *
                        score_panel.row_fade[SCORE_ROW_TIME]);
    amount_x = score_panel.x + AMOUNT_X;
    amount_y =
        amount_drop[SCORE_ROW_TIME] + COUNT_Y + ROW_HEIGHT * SCORE_ROW_TIME;
    digits = score_amount_queue(amount_x, amount_y,
                                score_panel.level * hud_level *
                                    amount_alpha[SCORE_ROW_TIME],
                                score_panel.amounts[SCORE_ROW_TIME]);
    mark_width = digits * AMOUNT_DIGIT_WIDTH + MARK_MARGIN;
    score_mark_queue(
        float_to_int(mark_width * 0.5F) + amount_x - MARK_MARGIN / 2,
        amount_y + MARK_DROP,
        (mark_width / MARK_IMAGE_WIDTH) * AMOUNT_MARK_SCALE_X,
        AMOUNT_MARK_SCALE_Y,
        score_panel.level * hud_level * flash_alpha[SCORE_ROW_TIME]);

    if (score_panel.foe_seen == 1) {
        // @hack link: passing score_panel.x by value changes score_panel_flush,
        // score_panel_track and score_panel_step
        tally_row_draw(&tally_counting_timeline, &score_panel.x, &blow_tally,
                       blow_tally_scale, BLOW_TALLY_LABEL_TEXT_ID,
                       LABEL_UNREAD);
    }
}

// queue the time row's count from x and y. returns how many digits and
// separators it queued
unsigned char score_time_queue(short x, short y, float scale, float alpha)
{
    unsigned int time = 0;
    Sprite sprite;
    sprite_init(&sprite, DIGITS_IMAGE, x, y, PANEL_ORDER);
    sprite.scale_x = sprite.scale_y = scale;
    sprite.alpha = alpha;
    if (mission_play_outside_live_story()) {
        time = saved_game.level_steps;
        if (time > LEVEL_STEPS_MOST) {
            time = LEVEL_STEPS_MOST;
        }
    } else {
        unsigned int limit = saved_game.level_step_limit;
        if (limit > saved_game.level_steps) {
            time = limit - saved_game.level_steps;
        }
    }
    Vector red = {255.0F, 0.0F, 0.0F, 128.0F};
    return time_digits_queue(&sprite, time, TIME_SECONDS_9999,
                             color_pack(&red.x));
}

#define LABEL_ORDER 0x1cc

void score_text_draw(short x, short y, float scale, float alpha,
                     const char *text, float unread)
{
    Label label;
    label_init(&label, text, x, y, LABEL_ORDER, FONT_OTHER);
    label.scale_x = label.scale_y = scale;
    label.alpha = alpha;
    label_draw(&label);
}

// queue a bar width pixels long from x: its middle, then its end
void score_bar_queue(short x, short y, float width, float alpha)
{
    Sprite bar;
    sprite_init(&bar, BAR_IMAGE, x, y, PANEL_ORDER);
    bar.scale_x = FLOAT_QUOTIENT(width, BAR_IMAGE_WIDTH);
    bar.alpha = alpha;
    sprite_queue(&bar);
    sprite_init(&bar, BAR_END_IMAGE, x + float_to_int(width), y, PANEL_ORDER);
    bar.alpha = alpha;
    sprite_queue(&bar);
}

#define SHADOW_ALPHA 204.0F // the black copies' alpha at an alpha of 1
#define AMOUNT_ORDER 0x1ed
#define AMOUNT_DIGITS_MOST 9

// queue value's digits from x and y, over black copies. returns how many
unsigned char score_amount_queue(short x, short y, float alpha,
                                 unsigned int value)
{
    Sprite amount;
    sprite_init(&amount, DIGITS_IMAGE, x, y, AMOUNT_ORDER);
    amount.scale_x = amount.scale_y = AMOUNT_SCALE;
    amount.alpha = alpha;
    // @hack type: store black in a Vector instead of FloatColor
    Vector black = {0.0F, 0.0F, 0.0F, alpha * SHADOW_ALPHA};
    return number_digits_queue(&amount, value, AMOUNT_DIGITS_MOST,
                               color_pack(&black.x), 0);
}
