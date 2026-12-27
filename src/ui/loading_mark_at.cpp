// the chapter screen's loading mark, which the install screen draws too

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/mode.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/quad.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/loading_mark.h"
#include "ui/sprite.h"

// the fourth image, in each set, and its order. the first three images take the
// next three numbers, and orders above it, so it pulses under them
#define MARK_IMAGE 0x2e5
#define MARK_IMAGE_MISSION 0x800
#define MARK_ORDER 0x1cc
#define TEXT_WIDTH 166.0F // a wider text is narrowed to this, in pixels

void loading_mark_draw_at(float alpha, int x, int y, unsigned int steps)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    int images[4] = {MARK_IMAGE + 1, MARK_IMAGE + 2, MARK_IMAGE + 3,
                     MARK_IMAGE};
    int images_mission[4] = {MARK_IMAGE_MISSION + 1, MARK_IMAGE_MISSION + 2,
                             MARK_IMAGE_MISSION + 3, MARK_IMAGE_MISSION};
    int *set;
    if (game_mode_running == MODE_MISSION_PLAY) {
        set = images_mission;
    } else {
        set = images;
    }
    float pulse_level =
        pulse(steps, LOADING_MARK_PULSE_LEVEL, 0, LOADING_MARK_PULSE_STEPS) *
        (1.0F / 255.0F);
    int left = x + LOADING_MARK_X;
    int top = y + LOADING_MARK_Y;
    Sprite sprite;
    sprite.image = set[0];
    sprite.x = left;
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
    sprite.image = set[1];
    sprite.x = left;
    sprite.y = top;
    sprite.order = MARK_ORDER + 2;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.alpha = alpha;
    sprite.angle = steps * LOADING_MARK_TURN;
    sprite.scale_y = LOADING_MARK_SCALE;
    sprite.scale_x = LOADING_MARK_SCALE;
    sprite_queue(&sprite);
    int third_left = float_to_int(LOADING_MARK_THIRD_LEFT * LOADING_MARK_SCALE);
    int third_down = float_to_int(LOADING_MARK_THIRD_DOWN * LOADING_MARK_SCALE);
    sprite.image = set[2];
    sprite.x = left - third_left;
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
    sprite.image = set[3];
    sprite.x = left - fourth_left;
    sprite.y = fourth_down + top;
    sprite.order = MARK_ORDER;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.alpha = pulse_level * alpha;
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
        label.alpha = pulse_level * alpha;
        Vector box;
        label_measure(&box, &label);
        if (box.z > TEXT_WIDTH) {
            label.scale_x = (TEXT_WIDTH / box.z) * label.scale_x;
        }
        label_draw(&label);
    }
}
