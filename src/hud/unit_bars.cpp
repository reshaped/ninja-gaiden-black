// handles map script event requests for the three unit bars at the bottom of
// the screen, and draws each bar with its trail

#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/info.h"
#include "game/frame.h"
#include "game/play.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "hud/unit_bars.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float.h"
#include "math/scalar.h"
#include "render/color.h"
#include "text/font.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "unit/unit.h"
#include "hud/unit_bars/text.inc"
#include "hud/unit_bars/values.inc"

#define BAR_FRAME_END_IMAGE 0x114
#define BAR_FRAME_MIDDLE_IMAGE 0x115
#define BAR_FRAME_Y 422 // the first bar's frame, down the screen
#define BAR_SPACING 21 // from each bar up to the next, in pixels
// bars with less than 100 max life use the 100-point scale
#define BAR_X 79.0F
#define BAR_HEIGHT 9.0F
#define BAR_WIDTH 562.0F
// the wait before a trail moves, in 60ths of a second
#define TRAIL_LOSS_DELAY 60
#define TRAIL_GAIN_DELAY 30

// the left of the label over each bar, which only MAP_MISSION_59 shows
int unit_bar_label_x = UNIT_BAR_LABEL_X_INITIAL;

void unit_bar_set(Unit *unit, unsigned int request, unsigned char part)
{
    if (unit == 0) {
        return;
    }
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    if (request >= UNIT_BAR_REQUESTS) {
        return;
    }
    UnitBar *bar;
    int i;
    if (request == UNIT_BAR_TAKE) {
        for (i = 0, bar = unit_bars; i < UNIT_BARS; i++, bar++) {
            if (bar->state != UNIT_BAR_FREE && bar->unit == unit) {
                return;
            }
        }
        for (i = 0, bar = unit_bars; i < UNIT_BARS; i++, bar++) {
            if (bar->state == UNIT_BAR_FREE) {
                bar->unit = unit;
                goto found;
            }
        }
        return;
    } else {
        for (i = 0, bar = unit_bars; i < UNIT_BARS; i++, bar++) {
            if (bar->state != UNIT_BAR_FREE && bar->unit == unit) {
                bar->unit = unit;
                goto found;
            }
        }
        return;
    }
found:
    bar->part = part;
    switch (request) {
    case UNIT_BAR_TAKE:
    case UNIT_BAR_SET_PART:
        bar->state = UNIT_BAR_SHOWN;
        break;
    case UNIT_BAR_CLEAR:
        unit_bar_clear(bar);
        break;
    default:
        bar->state = request;
        break;
    }
}

unsigned short unit_bars_count(void)
{
    int count = 0;
    for (int i = 0; i < UNIT_BARS; i++) {
        if (unit_bars[i].state != UNIT_BAR_FREE && unit_bars[i].unit != 0) {
            count++;
        }
    }
    return count;
}

void unit_bars_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    if (message_strip_state == MESSAGE_OPEN) {
        return;
    }
    UnitBar *bar = unit_bars;
    for (int i = 0; i < UNIT_BARS; i++, bar++) {
        if (bar->state == UNIT_BAR_FREE) {
            continue;
        }
        short y = BAR_FRAME_Y - BAR_SPACING * i;
        short top = y + 6;
        float fade = 1.0F - message_strip_level;
        Sprite sprite;
        // mirror the left half of the frame about x = 360
        sprite_init(&sprite, BAR_FRAME_END_IMAGE, 56, y, 0x1c4);
        sprite.alpha = hud_level * fade;
        sprite_queue(&sprite);
        sprite_init(&sprite, BAR_FRAME_MIDDLE_IMAGE, 88, y, 0x1c4);
        sprite.scale_x = 272.0F / 31.0F;
        sprite.alpha = hud_level * fade;
        sprite_queue(&sprite);
        sprite_init(&sprite, BAR_FRAME_MIDDLE_IMAGE, 360, y, 0x1c4);
        sprite.scale_x = 272.0F / 31.0F;
        sprite.alpha = hud_level * fade;
        sprite.flip_x = SPRITE_FLIPPED;
        sprite_queue(&sprite);
        sprite_init(&sprite, BAR_FRAME_END_IMAGE, 632, y, 0x1c4);
        sprite.alpha = hud_level * fade;
        sprite.flip_x = SPRITE_FLIPPED;
        sprite_queue(&sprite);
        if (map_current == MAP_MISSION_59) {
            Label label;
            label_init(&label, UNIT_BAR_LABEL_TEXT, unit_bar_label_x, y + 4,
                       0x1c4, FONT_OTHER);
            label.scale_x = label.scale_y = 0.8F;
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
            label.alpha = hud_level * fade;
            label_draw(&label);
        }
        float trail_width = 0.0F;
        // @hack spelling: convert the bar dimensions and left edge at runtime
        Panel panel;
        panel_init(&panel, float_to_int(BAR_X), top, float_to_int(BAR_WIDTH),
                   float_to_int(BAR_HEIGHT));
        panel.colors[0] = 0xbf000000;
        panel.order = 0x1c2;
        panel_set_alpha(&panel, hud_level * fade);
        panel_queue(&panel);
        if (!bar->unit || bar->unit->family != UNIT_CHARACTER) {
            continue;
        }
        CharacterInfo *info = &character_infos[bar->unit->record];
        unsigned short max, life;
        if (bar->part >= UNIT_BAR_LIFE) {
            max = info->health_max_total;
            life = info->health_total;
        } else {
            max = info->health_max[bar->part];
            life = info->health[bar->part];
        }
        float whole = max;
        // pixels per point of life
        float scale = whole > 100.0F ? BAR_WIDTH / whole : BAR_WIDTH / 100.0F;
        unsigned short missing = max - life;
        if (bar->missing != missing) {
            int change = missing - bar->missing_shown;
            bar->missing = missing;
            bar->trail_total = bar->trail_left = change;
            bar->gain = change < 0 ? change : 0;
            if (change > 0) {
                bar->delay = SIXTIETHS_IN_STEPS(TRAIL_LOSS_DELAY);
            } else {
                bar->delay = SIXTIETHS_IN_STEPS(TRAIL_GAIN_DELAY);
            }
        }
        unsigned int trail_color;
        unsigned short shown = life;
        if (bar->trail_left > 0) {
            trail_width = ceil(bar->trail_left * scale);
            trail_color = 0xffff0000;
        } else if (bar->trail_left < 0) {
            trail_width = ceil((bar->trail_left - bar->gain) * scale);
            trail_color = 0xff00a8ff;
            shown = life + bar->gain;
        }
        float shown_life = shown;
        float width = ceil(shown_life * scale);
        ceil((max - shown) * scale);
        if (world_paused != 1) {
            if (bar->delay > 0) {
                --bar->delay;
            }
            // each full 100 points of change adds 0.1% of max life per
            // step. only losses hit the 0.4% cap. a step that rounds
            // to zero still moves one point
            else if (bar->trail_left) {
                float increment = whole * 0.001F;
                short step = float_to_int((bar->trail_total / 100) * increment);
                if (step > float_to_int(increment * 4.0F)) {
                    step = float_to_int(increment * 4.0F);
                }
                if (step) {
                    if (ABS(step) > ABS(bar->trail_left)) {
                        step = bar->trail_left;
                    }
                } else {
                    step = bar->trail_total > 0 ? 1 : -1;
                }
                bar->trail_left -= step;
                bar->missing_shown += step;
            }
        }
        if (trail_width > 0.0F) {
            panel_init(&panel, float_to_int(width + BAR_X), top,
                       float_to_int(trail_width), float_to_int(BAR_HEIGHT));
            panel.colors[0] = trail_color;
            panel.order = 0x1c3;
            panel_set_alpha(&panel, hud_level * fade);
            panel_queue(&panel);
        }
        if (!(width > 0.0F)) {
            continue;
        }
        // blend from purple to red as life drops. pulse at 15% or less
        unsigned int colors[4];
        float share = shown_life / whole;
        float t;
        if (share >= 0.7F) {
            t = (1.0F - share) * (1.0F / 0.3F);
            bar_colors_blend(colors, 0xff9063d7, 0xffa779d7, 0xffbf71a0, t);
        } else if (share >= 0.5F) {
            t = (0.7F - share) * (1.0F / (0.7F - 0.5F));
            bar_colors_blend(colors, 0xffa779d7, 0xffbf71a0, 0xffffa44a, t);
        } else if (share >= 0.3F) {
            t = (0.5F - share) * (1.0F / (0.5F - 0.3F));
            bar_colors_blend(colors, 0xffbf71a0, 0xffffa44a, 0xffff3f3b, t);
        } else {
            t = (0.3F - share) * (1.0F / 0.3F);
            bar_colors_blend(colors, 0xffffa44a, 0xffff3f3b, 0xffff3f3b, t);
        }
        if (share <= 0.15F) {
            if (world_paused != 1) {
                ++bar->pulse_steps;
            }
            float light =
                pulse(bar->pulse_steps, 230, 64, steps_per_second / 3) *
                (1.0F / 256.0F);
            for (int j = 0; j < 4; j++) {
                colors[j] = color_scale(colors[j], light, 1.0F);
            }
        } else {
            bar->pulse_steps = 0;
        }
        panel_init(&panel, float_to_int(BAR_X), top, float_to_int(width),
                   float_to_int(BAR_HEIGHT));
        panel.colors[0] = colors[0];
        panel.colors[1] = colors[1];
        panel.colors[2] = colors[2];
        panel.colors[3] = colors[3];
        panel.blended = 1;
        panel.order = 0x1c3;
        panel_set_alpha(&panel, hud_level * fade);
        panel_queue(&panel);
    }
}
