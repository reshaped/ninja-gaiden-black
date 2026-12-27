// the HUD's loading mark, which slides in and out while play loads

#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "math/float.h"
#include "math/scalar.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/quad.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/loading_mark.h"
#include "ui/sprite.h"

// the fourth image, and its order. the first three images take the next three
// numbers, and orders above it, so it pulses under them
#define MARK_IMAGE 0x13f
#define MARK_ORDER 0x1e0

unsigned short loading_mark_state;

int loading_mark_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    if (loading_mark_state == LOADING_MARK_OFF) {
        return 0;
    }
    float pulse_level = pulse(loading_mark_steps, 0, LOADING_MARK_PULSE_LEVEL,
                              LOADING_MARK_PULSE_STEPS) *
                        (1.0F / 255.0F);
    loading_mark_steps++;
    float alpha;
    int x;
    int y;
    // @hack type: casts make loading_mark_slide and loading_mark_steps unsigned
    // int, here and after the switch. declaring both that way removes the casts
    switch (loading_mark_state) {
    case LOADING_MARK_SHOWN:
        alpha = 1.0F;
        y = 0;
        x = 0;
        break;
    case LOADING_MARK_SLIDING_IN: {
        float left = (unsigned int)loading_mark_slide *
                     (1.0F / LOADING_MARK_SLIDE_STEPS);
        alpha = left;
        left = level_clamp(1.0F - left);
        left *= left;
        x = float_to_int(ceil(left * LOADING_MARK_SLIDE_DISTANCE));
        y = float_to_int(ceil(left * -LOADING_MARK_SLIDE_DISTANCE));
        if ((unsigned int)loading_mark_slide >= LOADING_MARK_SLIDE_STEPS) {
            loading_mark_slide = 0;
            loading_mark_state = LOADING_MARK_SHOWN;
        } else {
            loading_mark_slide++;
        }
        break;
    }
    case LOADING_MARK_SLIDING_OUT: {
        float gone = (unsigned int)loading_mark_slide *
                     (1.0F / LOADING_MARK_SLIDE_STEPS);
        alpha = 1.0F - gone;
        // @hack spelling: level_clamp written out
        if (gone > 1.0F) {
            gone = 1.0F;
        } else if (gone < 0.0F) {
            gone = 0.0F;
        }
        gone *= gone;
        x = float_to_int(ceil(gone * -LOADING_MARK_SLIDE_DISTANCE));
        y = float_to_int(ceil(gone * LOADING_MARK_SLIDE_DISTANCE));
        if ((unsigned int)loading_mark_slide >= LOADING_MARK_SLIDE_STEPS) {
            loading_mark_steps = 0;
            loading_mark_slide = 0;
            loading_mark_state = LOADING_MARK_OFF;
        } else {
            loading_mark_slide++;
        }
        break;
    }
    }
    x += LOADING_MARK_X;
    int top = y + LOADING_MARK_Y;
    float turn = (unsigned int)loading_mark_steps * LOADING_MARK_TURN;
    Sprite sprite;
    sprite.image = MARK_IMAGE + 1;
    sprite.x = x;
    sprite.y = top;
    sprite.order = MARK_ORDER + 3;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.alpha = alpha;
    sprite.scale_y = LOADING_MARK_SCALE;
    sprite.scale_x = LOADING_MARK_SCALE;
    sprite_queue(&sprite);
    sprite.image = MARK_IMAGE + 2;
    sprite.x = x;
    sprite.y = top;
    sprite.order = MARK_ORDER + 2;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.alpha = alpha;
    sprite.angle = turn;
    sprite.scale_y = LOADING_MARK_SCALE;
    sprite.scale_x = LOADING_MARK_SCALE;
    sprite_queue(&sprite);
    int third_left = float_to_int(LOADING_MARK_THIRD_LEFT * LOADING_MARK_SCALE);
    int third_down = float_to_int(LOADING_MARK_THIRD_DOWN * LOADING_MARK_SCALE);
    sprite.image = MARK_IMAGE + 3;
    sprite.x = x - third_left;
    sprite.y = third_down + top;
    sprite.order = MARK_ORDER + 1;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.alpha = alpha;
    sprite.scale_y = LOADING_MARK_SCALE;
    sprite.scale_x = LOADING_MARK_SCALE;
    sprite_queue(&sprite);
    int fourth_left =
        float_to_int(LOADING_MARK_FOURTH_LEFT * LOADING_MARK_SCALE);
    int fourth_down =
        float_to_int(LOADING_MARK_FOURTH_DOWN * LOADING_MARK_SCALE);
    sprite.image = MARK_IMAGE;
    sprite.x = x - fourth_left;
    sprite.y = fourth_down + top;
    sprite.order = MARK_ORDER;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.alpha = alpha * pulse_level;
    sprite.scale_y = LOADING_MARK_SCALE;
    sprite.scale_x = LOADING_MARK_SCALE;
    sprite_queue(&sprite);
    const char *text = text_for(LOADING_TEXT_ID, text_language);
    if (text) {
        Label label;
        // @hack type: narrow the text offsets from int to short
        short text_left =
            float_to_int(LOADING_MARK_TEXT_LEFT * LOADING_MARK_SCALE);
        short text_down =
            float_to_int(LOADING_MARK_TEXT_DOWN * LOADING_MARK_SCALE);
        label_init(&label, text, LOADING_MARK_X - text_left,
                   text_down + LOADING_MARK_Y, MARK_ORDER + 1, FONT_OTHER);
        // @hack redundant: the scales set to the 1 label_init gives them
        label.scale_y = 1.0F;
        label.scale_x = 1.0F;
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        label.alpha = alpha * pulse_level;
        label_draw(&label);
    }
    return 0;
}
