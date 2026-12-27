// the rank the results screen shows after its tally

#include <d3d8types.h>
#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "hud/hud.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "text/font.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/pulse.h"
#include "ui/results.h"
#include "ui/screen.h"
#include "ui/sprite.h"
#include "ui/results_rank/text.inc"

// the rank's steps, with RANK_NAMES_STEP and the emblem's (ui/results.h)
#define BACKDROP_STEPS 20 // the black behind it comes in
#define SHUTTERS_SHUT_STEP 30 // the shutters have met at the middle
#define BURST_STEP 81 // the name's burst starts
#define BURST_STEPS 30
#define FLASH_PEAK_STEP 89
#define SHUTTERS_OPEN_STEP 120 // the shutters stand open again
#define PROMPT_STEP 180 // the prompt begins to come in
#define RANK_SETTLED_STEP 200 // same appearance as RESULTS_RANK_WAITING

// how far an open shutter stands from the middle, in pixels
#define UPPER_SHUTTER_OPEN 155
#define LOWER_SHUTTER_OPEN 156

#define EMBLEM_START_SCALE 15.0F
#define EMBLEM_LANDED_SCALE 2.3F

#define SHUTTERS_OPEN_SOUND 0xa0

// image IDs for the best rank. each lower rank subtracts one from the emblem ID
// and adds one to the name and glow IDs
#define RANK_EMBLEM_IMAGE 0x213
#define RANK_NAME_IMAGE 0x548
#define RANK_GLOW_IMAGE 0x218

// drawn after every name but the worst rank's
#define RANK_SUFFIX_IMAGE 0x54d
#define RANK_SUFFIX_GLOW_IMAGE 0x21d
#define RANK_BANNER_IMAGE 0x214
#define UPPER_SHUTTER_IMAGE 0x215
#define LOWER_SHUTTER_IMAGE 0x216
#define RANK_BAND_IMAGE 0x217 // shared by both layers
#define RANK_BAND_IMAGE_WIDTH 256.0F // in pixels
#define RANK_BANDS 4 // in a layer
#define RANK_BAND_OVERLAP 4 // of each band with the one before, in pixels

void results_rank_draw(void)
{
    int emblems[RANK_LOWEST + 1] = {
        RANK_EMBLEM_IMAGE, RANK_EMBLEM_IMAGE - 1, RANK_EMBLEM_IMAGE - 2,
        RANK_EMBLEM_IMAGE - 3, RANK_EMBLEM_IMAGE - 4};
    int rank_names[RANK_LOWEST + 1] = {RANK_NAME_IMAGE, RANK_NAME_IMAGE + 1,
                                       RANK_NAME_IMAGE + 2, RANK_NAME_IMAGE + 3,
                                       RANK_NAME_IMAGE + 4};
    int rank_glows[RANK_LOWEST + 1] = {RANK_GLOW_IMAGE, RANK_GLOW_IMAGE + 1,
                                       RANK_GLOW_IMAGE + 2, RANK_GLOW_IMAGE + 3,
                                       RANK_GLOW_IMAGE + 4};
    short rank_x[RANK_LOWEST + 1] = {232, 232, 232, 232, 362};
    short rank_y[RANK_LOWEST + 1] = {240, 240, 240, 240, 240};
    short suffix_x[RANK_LOWEST + 1] = {540, 484, 548, 522, 362};
    int spread = 0;
    float backdrop, banner, flash, second_flash, edge_pulse;
    float emblem, emblem_scale, afterimage, echoes, red_emblem;
    float name_alpha, glow, burst, burst_width, red_name, prompt;
    int top, bottom, show_bands, show_edges;
    if (results_state == RESULTS_IDLE || results_state == RESULTS_LOADING ||
        results_state == RESULTS_TALLY ||
        results_state == RESULTS_TALLY_RELEASING) {
        return;
    }
    switch (results_state) {
    // except for one step, results_step keeps screen_steps at 0 until the wait.
    // the bands stay still and the edges and settled glow remain hidden
    case RESULTS_RANK:
    case RESULTS_RANK_AFTER_TALLY: {
        short passed = RESULTS_RANK_STEPS - screen_steps_left;
        backdrop =
            passed <= BACKDROP_STEPS ? passed * (1.0F / BACKDROP_STEPS) : 1.0F;
        if (passed >= RANK_NAMES_STEP) {
            banner = 0.7F;
            show_bands = 1;
        } else {
            banner = 0.0F;
            show_bands = 0;
        }
        if (passed >= BURST_STEP && passed < FLASH_PEAK_STEP) {
            float t =
                (passed - BURST_STEP) * (1.0F / (FLASH_PEAK_STEP - BURST_STEP));
            flash = t * 0.55F + 0.15F;
        } else if (passed >= FLASH_PEAK_STEP && passed < EMBLEM_LANDS_STEP) {
            flash =
                (1.0F - (passed - BURST_STEP) *
                            (1.0F / (EMBLEM_LANDS_STEP - RANK_NAMES_STEP))) *
                0.7F;
        } else if (passed >= EMBLEM_LANDS_STEP && passed < RANK_SETTLED_STEP) {
            flash =
                (1.0F - (passed - EMBLEM_LANDS_STEP) *
                            (1.0F / (RANK_SETTLED_STEP - EMBLEM_LANDS_STEP))) *
                0.5F;
        } else {
            flash = 0.0F;
        }
        second_flash =
            passed >= RANK_NAMES_STEP && passed < EMBLEM_LANDS_STEP
                ? 1.0F - (passed - RANK_NAMES_STEP) *
                             (1.0F / (EMBLEM_LANDS_STEP - RANK_NAMES_STEP))
                : 0.0F;
        if (passed >= RANK_SETTLED_STEP) {
            show_edges = 1;
            edge_pulse = pulse(screen_steps, 0, 179, steps_per_second * 2) *
                         (1.0F / 255.0F);
        } else {
            show_edges = 0;
            edge_pulse = 0.0F;
        }
        switch (passed) {
        case SHUTTERS_OPEN_STEP:
            bank_sound_start(SHUTTERS_OPEN_SOUND, SOUND_NO_UNIT);
            break;
        case EMBLEM_LANDS_STEP:
            bank_sound_start(EMBLEM_LANDS_SOUND, SOUND_NO_UNIT);
            rumble_request_set(player_pads[0], EMBLEM_LANDS_RUMBLE,
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
            break;
        }
        // @hack redundant: level_clamp_in_place on each t but the burst's, here
        // and below, though no t leaves 0 to 1
        if (passed >= EMBLEM_IN_STEP && passed < EMBLEM_LANDS_STEP) {
            float t = (passed - EMBLEM_IN_STEP) *
                      (1.0F / (EMBLEM_LANDS_STEP - EMBLEM_IN_STEP));
            level_clamp_in_place(&t);
            emblem = t * t;
            emblem_scale = t * t * -(EMBLEM_START_SCALE - EMBLEM_LANDED_SCALE);
            emblem_scale += EMBLEM_START_SCALE;
        } else if (passed >= EMBLEM_LANDS_STEP && passed < EMBLEM_GONE_STEP) {
            float t = (passed - EMBLEM_LANDS_STEP) *
                      (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP));
            level_clamp_in_place(&t);
            emblem = 1.0F - t * t;
            emblem_scale = t * t * (EMBLEM_START_SCALE - EMBLEM_LANDED_SCALE) +
                           EMBLEM_LANDED_SCALE;
        } else {
            emblem = 0.0F;
            emblem_scale = 1.0F;
        }
        afterimage =
            passed >= EMBLEM_LANDS_STEP && passed < RANK_SETTLED_STEP
                ? 1.0F - (passed - EMBLEM_LANDS_STEP) *
                             (1.0F / (RANK_SETTLED_STEP - EMBLEM_LANDS_STEP))
                : 0.0F;
        if (passed >= EMBLEM_LANDS_STEP && passed < EMBLEM_GONE_STEP) {
            float t = (passed - EMBLEM_LANDS_STEP) *
                      (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP));
            level_clamp_in_place(&t);
            echoes = (1.0F - t * t) * 0.5F;
            spread = float_to_int(t * t * 80.0F);
        } else {
            echoes = 0.0F;
            spread = 0;
        }
        red_emblem = passed >= EMBLEM_LANDS_STEP ? 0.2F : 0.0F;
        name_alpha = passed >= RANK_NAMES_STEP ? 1.0F : 0.0F;
        if (passed >= RANK_NAMES_STEP && passed < EMBLEM_LANDS_STEP) {
            glow = 1.0F - (passed - RANK_NAMES_STEP) *
                              (1.0F / (EMBLEM_LANDS_STEP - RANK_NAMES_STEP));
        } else if (passed >= EMBLEM_LANDS_STEP && passed < RANK_SETTLED_STEP) {
            glow = 1.0F - (passed - EMBLEM_LANDS_STEP) *
                              (1.0F / (RANK_SETTLED_STEP - EMBLEM_LANDS_STEP));
        } else if (passed >= RANK_SETTLED_STEP) {
            glow =
                pulse(screen_steps, 0, 204, steps_per_second) * (1.0F / 255.0F);
        } else {
            glow = 0.0F;
        }
        if (passed >= BURST_STEP && passed < BURST_STEP + BURST_STEPS + 1) {
            float t = (passed - BURST_STEP) * (1.0F / BURST_STEPS);
            burst_width = t * 9.0F + 1.0F;
            burst = 1.0F - t;
        } else {
            burst_width = 0.01F;
            burst = 0.0F;
        }
        red_name = passed >= RANK_NAMES_STEP ? 0.5F : 0.0F;
        if (passed <= SHUTTERS_SHUT_STEP) {
            float t = passed * (1.0F / SHUTTERS_SHUT_STEP);
            level_clamp_in_place(&t);
            top = -float_to_int((1.0F - t * t) * 245.0F);
            bottom = float_to_int((1.0F - t * t) * 240.0F);
        } else if (passed <= RANK_NAMES_STEP) {
            top = 0;
            bottom = 0;
        } else if (passed <= SHUTTERS_OPEN_STEP) {
            // @hack type: take the root and hold rise in double rather
            // than float
            float t = (passed - RANK_NAMES_STEP) *
                      (1.0F / (SHUTTERS_OPEN_STEP - RANK_NAMES_STEP));
            double rise;
            level_clamp_in_place(&t);
            t = sqrt((double)t);
            rise = t * UPPER_SHUTTER_OPEN;
            top = -float_to_int((float)rise);
            bottom = float_to_int(t * LOWER_SHUTTER_OPEN);
        } else {
            top = -UPPER_SHUTTER_OPEN;
            bottom = LOWER_SHUTTER_OPEN;
        }
        prompt = passed < PROMPT_STEP
                     ? 0.0F
                     : (passed < RANK_SETTLED_STEP
                            ? (passed - PROMPT_STEP) *
                                  (1.0F / (RANK_SETTLED_STEP - PROMPT_STEP))
                            : 1.0F);
        break;
    }
    case RESULTS_RANK_WAITING:
    case RESULTS_RANK_FADING:
        backdrop = 1.0F;
        top = -UPPER_SHUTTER_OPEN;
        bottom = LOWER_SHUTTER_OPEN;
        banner = 0.7F;
        prompt = 1.0F;
        flash = 0.0F;
        second_flash = 0.0F;
        edge_pulse =
            pulse(screen_steps, 0, 179, steps_per_second * 2) * (1.0F / 255.0F);
        show_edges = 1;
        emblem_scale = 1.0F;
        emblem = 0.0F;
        afterimage = 0.0F;
        echoes = 0.0F;
        red_emblem = 0.2F;
        name_alpha = 1.0F;
        glow = pulse(screen_steps, 0, 204, steps_per_second) * (1.0F / 255.0F);
        burst = 0.0F;
        red_name = 0.5F;
        burst_width = 0.01F;
        show_bands = 1;
        break;
    }

    float level = screen_level;
    float blink =
        pulse(screen_steps, 255, 0, steps_per_second) * (1.0F / 255.0F);
    // each layer's scroll wraps after two bands, a band and its mirror
    results_band_scroll_left =
        -(screen_steps %
          (2 * present_parameters.BackBufferHeight - 2 * RANK_BAND_OVERLAP));
    results_band_scroll_right =
        float_to_int(screen_steps * (2.0F / 3.0F)) %
        (2 * present_parameters.BackBufferHeight - 2 * RANK_BAND_OVERLAP);
    // @hack spelling: the edges' clear and the left layer's black are packed
    // from Vectors instead of written as literals. the backdrop reads
    // screen_level instead of the local level
    Vector color = {0.0F, 0.0F, 0.0F, backdrop * screen_level * 255.0F};
    Panel panel;
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = color_pack(&color.x);
    panel.order = 0x1d5;
    panel_queue(&panel);
    Sprite sprite;
    sprite_init(&sprite, RANK_BANNER_IMAGE, 0, 83, 0x1d6);
    sprite.alpha = level * banner;
    sprite.scale_x = sprite.scale_y = 1.41F;
    sprite_queue(&sprite);

    if (show_edges) {
        color.x = 255.0F;
        color.y = 255.0F;
        color.z = 255.0F;
        color.w = level * edge_pulse * 179.0F;
        Vector clear = {255.0F, 255.0F, 255.0F, 0.0F};
        panel_init(&panel, 0, 83, present_parameters.BackBufferWidth, 78);
        panel.color = color_pack(&color.x);
        panel.color_top_right = color_pack(&color.x);
        panel.color_bottom_left = color_pack(&clear.x);
        panel.color_bottom_right = color_pack(&clear.x);
        panel.blended = 1;
        panel.order = 0x1e1;
        panel_queue(&panel);
        panel_init(&panel, 0, 319, present_parameters.BackBufferWidth, 78);
        panel.color = color_pack(&clear.x);
        panel.color_top_right = color_pack(&clear.x);
        panel.color_bottom_left = color_pack(&color.x);
        panel.color_bottom_right = color_pack(&color.x);
        panel.blended = 1;
        panel.order = 0x1e1;
        panel_queue(&panel);
    }
    if (show_bands) {
        color.x = 0.0F;
        color.y = 0.0F;
        color.z = 0.0F;
        color.w = 255.0F;
        int i;
        for (i = 0; i < RANK_BANDS; i++) {
            sprite_init(
                &sprite, RANK_BAND_IMAGE,
                i * (present_parameters.BackBufferHeight - RANK_BAND_OVERLAP) +
                    results_band_scroll_left,
                0, 0x1e2);
            sprite.scale_x = sprite.scale_y =
                present_parameters.BackBufferHeight / RANK_BAND_IMAGE_WIDTH;
            // @hack spelling: arithmetic picks the flip here and for the right
            // layer. (i & 1) ? SPRITE_FLIPPED : SPRITE_UNFLIPPED states the
            // choice directly
            sprite.flip_x = 1 - (i & 1) * 2;
            sprite.alpha = level;
            sprite.color = color_pack(&color.x);
            sprite_queue(&sprite);
        }
        for (i = 0; i < RANK_BANDS; i++) {
            sprite_init(
                &sprite, RANK_BAND_IMAGE,
                i * (present_parameters.BackBufferHeight - RANK_BAND_OVERLAP) +
                    results_band_scroll_right -
                    (present_parameters.BackBufferHeight - RANK_BAND_OVERLAP) *
                        2,
                0, 0x1e2);
            sprite.scale_x = sprite.scale_y =
                present_parameters.BackBufferHeight / RANK_BAND_IMAGE_WIDTH;
            sprite.flip_x = 1 - (i & 1) * 2;
            sprite.alpha = level;
            sprite.color = OPAQUE_BLACK;
            sprite_queue(&sprite);
        }
    }

    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color =
        ((unsigned int)FLOAT_WORD((level * flash * 255.0F)) << 24) | 0xffffff;
    panel.order = 0x1e4;
    panel_queue(&panel);
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color =
        ((unsigned int)FLOAT_WORD((level * second_flash * 255.0F)) << 24) |
        0xffffff;
    panel.order = 0x1e2;
    panel_queue(&panel);

    // each shutter is two rows of a half and its mirror, under a panel. the
    // panel fades from black at the screen's edge to clear
    int upper_y = top - 11;
    sprite_init(&sprite, UPPER_SHUTTER_IMAGE, 0, upper_y, 0x1e3);
    sprite.alpha = level;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.y = upper_y + 128;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite_queue(&sprite);
    sprite.x = 0;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite_queue(&sprite);
    panel_init(&panel, 0, upper_y + 11, present_parameters.BackBufferWidth,
               116);
    panel.color = OPAQUE_BLACK;
    panel.color_top_right = OPAQUE_BLACK;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = 0x1e4;
    panel_queue(&panel);
    int lower_y = bottom + SCREEN_MIDDLE_Y;
    sprite_init(&sprite, LOWER_SHUTTER_IMAGE, 0, lower_y, 0x1e4);
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    lower_y += 122;
    sprite.y = lower_y;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.x = 0;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite_queue(&sprite);
    panel_init(&panel, 0, lower_y, present_parameters.BackBufferWidth, 116);
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = OPAQUE_BLACK;
    panel.color_bottom_right = OPAQUE_BLACK;
    panel.blended = 1;
    panel.order = 0x1e5;
    panel_queue(&panel);
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, BUTTON_X_IMAGE, 542, 425, 0x1e6);
    sprite.alpha = blink * level * prompt;
    sprite_queue(&sprite);
    Label label;
    label_init(&label, PROMPT_TEXT, 565, 427, 0x1e6, FONT_OTHER);
    label.alpha = level * prompt;
    label_draw(&label);

#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::middle);
#endif
    sprite_init(&sprite, emblems[results_rank], SCREEN_MIDDLE_X,
                SCREEN_MIDDLE_Y, 0x1e5);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = level * emblem;
    sprite.scale_x = sprite.scale_y = emblem_scale;
    sprite_queue(&sprite);
    sprite.alpha = level * afterimage;
    sprite.scale_x = sprite.scale_y = EMBLEM_LANDED_SCALE;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X - spread;
    sprite.alpha = level * echoes;
    sprite.scale_x = sprite.scale_y = EMBLEM_LANDED_SCALE;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X + spread;
    sprite_queue(&sprite);
    sprite.alpha = level * red_emblem;
    sprite.x = SCREEN_MIDDLE_X;
    sprite.color = 0xffff0000;
    sprite.scale_x = sprite.scale_y = EMBLEM_LANDED_SCALE;
    sprite.order = 0x1e3;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);

    // @hack redundant: x and y are read again from rank_x and rank_y before
    // each glow instead of once
    short x = rank_x[results_rank];
    short y = rank_y[results_rank];
    sprite_init(&sprite, rank_names[results_rank], x, y, 0x1e5);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = level * name_alpha;
    sprite_queue(&sprite);
    if (results_rank < RANK_LOWEST) {
        sprite_init(&sprite, RANK_SUFFIX_IMAGE, suffix_x[results_rank], y + 2,
                    0x1e5);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = level * name_alpha;
        sprite_queue(&sprite);
    }
    x = rank_x[results_rank];
    y = rank_y[results_rank];
    sprite_init(&sprite, rank_glows[results_rank], x, y, 0x1e6);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = level * glow;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite_queue(&sprite);
    if (results_rank < RANK_LOWEST) {
        sprite_init(&sprite, RANK_SUFFIX_GLOW_IMAGE, suffix_x[results_rank],
                    y + 2, 0x1e6);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = level * glow;
        sprite.scale_x = sprite.scale_y = 2.0F;
        sprite_queue(&sprite);
    }
    x = rank_x[results_rank];
    y = rank_y[results_rank];
    sprite_init(&sprite, rank_glows[results_rank], x, y, 0x1e7);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = level * burst;
    sprite.scale_x = burst_width * 2.0F;
    sprite.scale_y = 2.0F;
    sprite_queue(&sprite);
    if (results_rank < RANK_LOWEST) {
        sprite_init(&sprite, RANK_SUFFIX_GLOW_IMAGE, suffix_x[results_rank],
                    y + 2, 0x1e7);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = level * burst;
        sprite.scale_x = burst_width * 2.0F;
        sprite.scale_y = 2.0F;
        sprite_queue(&sprite);
    }
    x = rank_x[results_rank];
    y = rank_y[results_rank];
    sprite_init(&sprite, rank_glows[results_rank], x, y, 0x1e4);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = level * red_name;
    sprite.color = 0xffff0000;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    if (results_rank < RANK_LOWEST) {
        sprite_init(&sprite, RANK_SUFFIX_GLOW_IMAGE, suffix_x[results_rank],
                    y + 2, 0x1e4);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = level * red_name;
        sprite.color = 0xffff0000;
        sprite.scale_x = sprite.scale_y = 2.0F;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite_queue(&sprite);
    }
}
