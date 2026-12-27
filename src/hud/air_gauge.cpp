// the air gauge and the air icon: their fades, and their draws at the
// screen's left and top right

#include <stdlib.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/move.h"
#include "game/frame.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/air_gauge.h"
#include "hud/hud.h"
#include "item/use.h"
#include "math/float.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/tween.h"
#include "render/color.h"
#include "save/saved_game.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"
#include "unit/unit.h"

// each icon has a pulsing blue copy one draw order behind it
#define AIR_GAUGE_ICON_IMAGE 0x12c
#define AIR_GAUGE_ICON_COPY_IMAGE 0x12d
#define AIR_ICON_IMAGE 0x12e
#define AIR_ICON_COPY_IMAGE 0x12f
#define AIR_FRAME_TOP_IMAGE 0x121
#define AIR_FRAME_MIDDLE_IMAGE 0x122
#define AIR_FRAME_FOOT_IMAGE 0x123

// the place of either icon and its copy, in pixels
#define AIR_ICON_X 604
#define AIR_ICON_Y 36

// the bar's place and its size at full air, in pixels
#define AIR_BAR_X 65
#define AIR_BAR_TOP 160
#define AIR_BAR_WIDTH 8
#define AIR_BAR_HEIGHT 200.0F
// the share of the air left at which the bar pulses
#define AIR_LOW 0.3F

// unpaused draws of the bar since it last showed more than AIR_LOW
int air_bar_pulse_steps = 0;

void air_gauge_reset(void)
{
    air_gauge.fader.level = 0.0F;
    air_gauge.fader.steps_left = 0;
    air_gauge.fader.steps = 0;
    air_gauge.fader.random = rand();
    air_gauge.fader.state = HUD_FADER_HIDDEN;
    air_gauge.used = 0;
    air_gauge.pending = 0.0F;
    air_gauge.shown = 0.0F;
}

void air_gauge_start(void)
{
    air_gauge_reset();
    if (units[0].move_class == MOVE_CLASS_UNDERWATER) {
        air_gauge.fader.state = HUD_FADER_SHOWN;
        air_gauge.fader.level = 1.0F;
    }
}

void air_gauge_step(void)
{
    Unit *player = &units[0];
    if (player->move_class == MOVE_CLASS_UNDERWATER &&
        player->move_class_before != MOVE_CLASS_UNDERWATER) {
        air_gauge.fader.state = HUD_FADER_RISING;
        air_gauge.fader.steps_left = HUD_FADER_STEPS;
    } else if (player->move_class != MOVE_CLASS_UNDERWATER &&
               player->move_class_before == MOVE_CLASS_UNDERWATER) {
        air_gauge.fader.state = HUD_FADER_FALLING;
        air_gauge.fader.steps_left = HUD_FADER_STEPS;
    }
    switch (air_gauge.fader.state) {
    case HUD_FADER_RISING:
        air_gauge.fader.level =
            1.0F - (1.0F / HUD_FADER_STEPS) * air_gauge.fader.steps_left;
        break;
    case HUD_FADER_FALLING:
        air_gauge.fader.level =
            (1.0F / HUD_FADER_STEPS) * air_gauge.fader.steps_left;
        break;
    }
    air_gauge.fader.steps++;
    if (air_gauge.fader.steps_left > 0) {
        air_gauge.fader.steps_left--;
        if (!air_gauge.fader.steps_left) {
            if (air_gauge.fader.state == HUD_FADER_RISING) {
                air_gauge.fader.state = HUD_FADER_SHOWN;
                air_gauge.fader.steps_left = 0;
                air_gauge.fader.level = 1.0F;
            } else if (air_gauge.fader.state == HUD_FADER_FALLING) {
                air_gauge_reset();
            }
        }
    }
}

void air_gauge_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    if (air_gauge.fader.state == HUD_FADER_HIDDEN) {
        return;
    }
    float pulse_scale;
    Sprite sprite;
    if (inventory_has_use(ITEM_USE_AIR)) {
        // @hack spelling: both icon draws split pulse(steps, 77, 25, half)
        // around the first sprite
        int half = steps_per_second / 2;
        int phase = air_gauge.fader.steps % (half * 2);
        pulse_scale = 52.0F / half;
        int distance = ABS(phase - half);
        Vector blue = {0.0F, 126.0F, 255.0F, 255.0F};
        // the icon, then its blue copy, whose alpha falls from 77/255 to
        // 25/255 and back once a second
        sprite_init(&sprite, AIR_GAUGE_ICON_IMAGE, AIR_ICON_X, AIR_ICON_Y,
                    0x1cd);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite.alpha = hud_level * air_gauge.fader.level;
        sprite_queue(&sprite);
        sprite_init(&sprite, AIR_GAUGE_ICON_COPY_IMAGE, AIR_ICON_X, AIR_ICON_Y,
                    0x1cc);
        float pulse_level =
            float_round(distance * pulse_scale + 25.0F) * (1.0F / 255.0F);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite.alpha = pulse_level * air_gauge.fader.level * hud_level;
        sprite.color = color_pack(&blue.x);
        sprite_queue(&sprite);
        return;
    }
    sprite_init(&sprite, AIR_FRAME_TOP_IMAGE, 63, 150, 0x1cd);
    sprite.alpha = air_gauge.fader.level * hud_level;
    sprite_queue(&sprite);
    sprite_init(&sprite, AIR_FRAME_MIDDLE_IMAGE, 63, 161, 0x1cd);
    sprite.alpha = air_gauge.fader.level * hud_level;
    sprite.scale_y = 5.1F;
    sprite_queue(&sprite);
    sprite_init(&sprite, AIR_FRAME_FOOT_IMAGE, 63, 359, 0x1cd);
    sprite.alpha = air_gauge.fader.level * hud_level;
    sprite_queue(&sprite);

    short used = AIR_FULL - saved_game.air;
    if (used != air_gauge.used) {
        air_gauge.pending = used - air_gauge.shown;
        air_gauge.used = used;
    }
    if (air_gauge.pending != 0.0F) {
        if (float_abs(air_gauge.pending) >= 0.5F) {
            if (air_gauge.pending > 0.0F) {
                air_gauge.pending -= 0.5F;
                air_gauge.shown += 0.5F;
            } else {
                air_gauge.pending += 0.5F;
                air_gauge.shown -= 0.5F;
            }
        }
        // used is an integer and shown moves in half units. any nonzero
        // difference is at least half a unit, so neither branch below runs
        else if (air_gauge.pending > 0.0F) {
            air_gauge.shown += air_gauge.pending;
            air_gauge.pending = 0.0F;
        } else {
            air_gauge.shown -= air_gauge.pending;
            air_gauge.pending *= 2.0F;
        }
    }
    // left stays between 0 and 1, so one of the two gradients always applies
    float left = (AIR_FULL - air_gauge.shown) * (1.0F / AIR_FULL);
    unsigned int colors[4];
    if (left >= 0.5F) {
        float t = (1.0F - left) * 2.0F;
        colors[1] = colors[0] = color_blend(0xff002cff, 0xffffd300, t);
        colors[3] = colors[2] = color_blend(0xff00ffff, 0xffff0000, t);
    } else if (left >= 0.0F) {
        float t = (0.5F - left) * 2.0F;
        colors[1] = colors[0] = color_blend(0xffffd300, 0xffff0000, t);
        colors[3] = colors[2] = color_blend(0xffff0000, 0xffff0000, t);
    }
    if (left <= AIR_LOW) {
        if (world_paused != 1) {
            ++air_bar_pulse_steps;
        }
        pulse_scale =
            pulse_between(air_bar_pulse_steps, steps_per_second / 3, 64, 230);
        for (int i = 0; i < 4; ++i) {
            colors[i] = color_scale(colors[i], pulse_scale, 1.0F);
        }
    } else {
        air_bar_pulse_steps = 0;
    }
    int y = AIR_BAR_TOP + float_to_int((1.0F - left) * AIR_BAR_HEIGHT);
    int height = float_to_int(left * AIR_BAR_HEIGHT);
    // @hack redundant: panel_set_alpha overwrites all four corner alphas
    for (int i = 0; i < 4; ++i) {
        colors[i] = color_scale(colors[i], 1.0F, air_gauge.fader.level);
    }
    Panel bar;
    panel_init(&bar, AIR_BAR_X, y, AIR_BAR_WIDTH, height);
    bar.color = colors[0];
    bar.color_top_right = colors[1];
    bar.color_bottom_left = colors[2];
    bar.color_bottom_right = colors[3];
    bar.blended = 1;
    panel_set_alpha(&bar, (air_gauge.fader.level * hud_level));
    bar.order = 0x1cc;
    panel_queue(&bar);
}

void air_icon_reset(void)
{
    air_icon.level = 0.0F;
    air_icon.steps_left = 0;
    air_icon.steps = 0;
    air_icon.random = rand();
    air_icon.state = HUD_FADER_HIDDEN;
}

void air_icon_start(void)
{
    air_icon_reset();
    if (!inventory_has_use(ITEM_USE_AIR) &&
        inventory_has_use(ITEM_USE_AIR_ICON)) {
        // @bug logic: this marks the gauge as shown and leaves the icon
        // hidden. starting underwater makes the icon fade in. on land
        // the gauge stays marked as shown with zero opacity
        air_gauge.fader.state = HUD_FADER_SHOWN;
        air_icon.level = 1.0F;
    }
}

void air_icon_step(void)
{
    Unit *player = &units[0];
    if (inventory_has_use(ITEM_USE_AIR_ICON) &&
        air_icon.state == HUD_FADER_HIDDEN) {
        if (player->move_class == MOVE_CLASS_UNDERWATER &&
            !inventory_has_use(ITEM_USE_AIR)) {
            air_icon.state = HUD_FADER_RISING;
            air_icon.steps_left = HUD_FADER_STEPS;
        }
    } else if (air_icon.state == HUD_FADER_SHOWN) {
        if (!inventory_has_use(ITEM_USE_AIR_ICON) ||
            player->move_class != MOVE_CLASS_UNDERWATER ||
            inventory_has_use(ITEM_USE_AIR)) {
            air_icon.state = HUD_FADER_FALLING;
            air_icon.steps_left = HUD_FADER_STEPS;
        }
    }
    switch (air_icon.state) {
    case HUD_FADER_RISING:
        air_icon.level = 1.0F - (1.0F / HUD_FADER_STEPS) * air_icon.steps_left;
        break;
    case HUD_FADER_FALLING:
        air_icon.level = (1.0F / HUD_FADER_STEPS) * air_icon.steps_left;
        break;
    }
    air_icon.steps++;
    if (air_icon.steps_left > 0) {
        air_icon.steps_left--;
        if (!air_icon.steps_left) {
            if (air_icon.state == HUD_FADER_RISING) {
                air_icon.state = HUD_FADER_SHOWN;
                air_icon.steps_left = 0;
                air_icon.level = 1.0F;
            } else if (air_icon.state == HUD_FADER_FALLING) {
                air_icon_reset();
            }
        }
    }
}

void air_icon_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    if (air_icon.state == HUD_FADER_HIDDEN) {
        return;
    }
    if (!inventory_has_use(ITEM_USE_AIR_ICON)) {
        return;
    }
    int half = steps_per_second / 2;
    int phase = air_icon.steps % (half * 2);
    float rate = 52.0F / half;
    int distance = ABS(phase - half);
    Vector blue = {0.0F, 126.0F, 255.0F, 255.0F};
    Sprite sprite;
    sprite_init(&sprite, AIR_ICON_IMAGE, AIR_ICON_X, AIR_ICON_Y, 0x1cd);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = hud_level * air_icon.level;
    sprite_queue(&sprite);
    sprite_init(&sprite, AIR_ICON_COPY_IMAGE, AIR_ICON_X, AIR_ICON_Y, 0x1cc);
    float pulse = float_round(distance * rate + 25.0F) * (1.0F / 255.0F);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = pulse * air_icon.level * hud_level;
    sprite.color = color_pack(&blue.x);
    sprite_queue(&sprite);
}
