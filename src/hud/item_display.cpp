#include <stdlib.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/actions.h"
#include "character/info.h"
#include "character/move.h"
#include "game/frame.h"
#include "hud/air_gauge.h"
#include "hud/hud.h"
#include "hud/item_display.h"
#include "item/inventory.h"
#include "item/table.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/quad.h"
#include "ui/digits.h"
#include "ui/sprite.h"
#include "unit/unit.h"

HudFader item_display;

static inline bool class_hides_display(unsigned char move_class)
{
    return move_class == MOVE_CLASS_UNDERWATER ||
           move_class == MOVE_CLASS_AFLOAT;
}

static inline bool player_move_keeps_fade(void)
{
    Move *move = unit_move(&units[0], units[0].move);
    return move && move->action == ACTION_STEER_EARLY;
}

void item_display_reset(void)
{
    item_display.level = 0.0F;
    item_display.steps_left = 0;
    item_display.steps = 0;
    item_display.random = rand();
    item_display.state = HUD_FADER_HIDDEN;
}

void item_display_step(void)
{
    if (class_hides_display(units[0].move_class) &&
        !class_hides_display(units[0].move_class_before) &&
        !player_move_keeps_fade()) {
        if (item_display.state == HUD_FADER_SHOWN ||
            item_display.state == HUD_FADER_RISING) {
            item_display.state = HUD_FADER_FALLING;
            item_display.steps_left = HUD_FADER_STEPS;
        }
    } else if ((!class_hides_display(units[0].move_class) &&
                class_hides_display(units[0].move_class_before) &&
                !player_move_keeps_fade()) ||
               units[0].move_class == MOVE_CLASS_GROUND) {
        if (item_display.state == HUD_FADER_HIDDEN ||
            item_display.state == HUD_FADER_FALLING) {
            item_display.state = HUD_FADER_RISING;
            item_display.steps_left = HUD_FADER_STEPS;
        }
    }
    switch (item_display.state) {
    case HUD_FADER_RISING:
        item_display.level =
            1.0F - (1.0F / HUD_FADER_STEPS) * item_display.steps_left;
        break;
    case HUD_FADER_FALLING:
        item_display.level = (1.0F / HUD_FADER_STEPS) * item_display.steps_left;
        break;
    }
    item_display.steps++;
    if (item_display.steps_left > 0) {
        item_display.steps_left--;
        if (!item_display.steps_left) {
            if (item_display.state == HUD_FADER_RISING) {
                item_display.state = HUD_FADER_SHOWN;
                item_display.steps_left = 0;
                item_display.level = 1.0F;
            } else if (item_display.state == HUD_FADER_FALLING) {
                item_display_reset();
            }
        }
    }
}

#define SHOWN_SLOT 1
#define DISPLAY_SCALE 0.85F
// icon position in pixels
#define DISPLAY_X 604
#define DISPLAY_Y 36
#define SMOKEBOM_IMAGE 0x12b
#define LISTED_IMAGE 0x125
#define ARW01_GLOW_IMAGE 0x128
#define ARW03_IMAGE 0x126
#define ARW03_GLOW_IMAGE 0x127
#define EX_SYURI_IMAGE 0x129
#define EX_SYURI_GLOW_IMAGE 0x12a
// the counter has two digits
#define COUNT_MOST 99

void item_display_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    Vector count_color = {0.0F, 170.0F, 255.0F, 255.0F};
    if (hud_shown != 1) {
        return;
    }
    unsigned short id = character_infos[units[0].record].slot_items[SHOWN_SLOT];
    unsigned short shown;
    if (id == ITEM_EX_SYURI || id == ITEM_SMOKEBOM) {
        shown = id;
    } else {
        if (item_category(id) != ITEM_CATEGORY_BOW) {
            return;
        }
        unsigned short list[2];
        // @bug uninitialized: an empty bow list leaves list[0] unset.
        // the display uses it as an item ID without checking the count
        item_list_first_two(id, list);
        shown = list[0];
    }
    unsigned short count = inventory_count(shown);
    float alpha = hud_level * item_display.level;
    Sprite sprite;
    if (id == ITEM_SMOKEBOM) {
        sprite_init(&sprite, SMOKEBOM_IMAGE, DISPLAY_X, DISPLAY_Y, 0x1b0);
        sprite.alpha = alpha;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
    } else if (id != ITEM_EX_SYURI && shown != ITEM_ARW03) {
        sprite_init(&sprite, LISTED_IMAGE, DISPLAY_X, DISPLAY_Y, 0x1af);
        sprite.alpha = alpha;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
        if (shown == ITEM_ARW01) {
            sprite_init(&sprite, ARW01_GLOW_IMAGE, 605, 46, 0x1b0);
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.alpha = alpha * 0.5F;
            sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
            sprite_queue(&sprite);
        }
    } else if (id != ITEM_EX_SYURI) {
        sprite_init(&sprite, ARW03_IMAGE, DISPLAY_X, DISPLAY_Y, 0x1af);
        sprite.alpha = alpha;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
        sprite_init(&sprite, ARW03_GLOW_IMAGE, 585, 36, 0x1b0);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.alpha = alpha * 0.5F;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, EX_SYURI_IMAGE, DISPLAY_X, DISPLAY_Y, 0x1b0);
        sprite.alpha = alpha;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
        sprite_init(&sprite, EX_SYURI_GLOW_IMAGE, 599, 36, 0x1af);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.alpha = alpha * 0.5F;
        sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
        sprite_queue(&sprite);
    }
    if (count == INVENTORY_COUNT_FIXED) {
        return;
    }
    if (id < ITEM_NONE) {
        Item *item = item_for(id);
        if (item && item->inventory_list == INVENTORY_LIST_SLOT_1 &&
            !item_uses_stock(shown)) {
            return;
        }
    }
    count = count > COUNT_MOST ? COUNT_MOST : count;
    sprite_init(&sprite, DIGITS_IMAGE, 628, 72, 0x1b1);
    sprite.scale_x = sprite.scale_y = DISPLAY_SCALE;
    sprite.alpha = alpha;
    number_digits_queue(&sprite, count, 2, color_pack(&count_color.x), 0);
}
