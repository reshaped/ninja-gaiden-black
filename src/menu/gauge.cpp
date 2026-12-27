// the options gauge: a bar with its value printed over its middle and its range
// at the ends

#include <math.h>
#include <stdio.h>
#include "math/float.h"
#include "math/vector.h"
#include "menu/options.h"
#include "render/color.h"
#include "render/quad.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"

// offsets in pixels from base. only the horizontal ones scale with the gauge
#define BAR_LEFT 12.0F
#define BAR_TOP 3
#define BAR_LENGTH 134.0F // for a value at high
#define BAR_HEIGHT 12
#define BAR_ALPHA 128.0F // the bar's, of 255, at base's alpha of 1
// distances to the right edge of the low label, the left edge of the high
// label and the centre of the value
#define LOW_GAP 4.0F
#define HIGH_X 160.0F
#define VALUE_X 80.0F
#define ENDS_Y 4
#define VALUE_Y 5
#define ENDS_SCALE 0.8F
#define VALUE_SCALE 0.6F

void options_gauge_draw(const Sprite *base, float low, float high, float value,
                        const char *format, float scale)
{
    Vector bar_color = {255.0F, 0.0F, 0.0F, base->alpha * BAR_ALPHA};
    Vector value_color = {0.0F, 170.0F, 255.0F, 255.0F};
    char text[256];
    Sprite gauge = *base;
    short x = base->x;
    short y = base->y;
    gauge.image = OPTIONS_GAUGE_IMAGE;
    gauge.scale_x = scale;
    sprite_queue(&gauge);
    float fraction = (value - low) / (high - low);
    float reach = fraction * BAR_LENGTH;
    short length = float_to_int(ceilf(reach));
    short width = float_to_int(ceilf(length * scale));
    short left = float_to_int(ceilf(scale * BAR_LEFT));
    Panel bar;
    bar.color_top_right = bar.color_bottom_left = bar.color_bottom_right =
        OPAQUE_BLACK;
    bar.x = x + left;
    bar.y = y + BAR_TOP;
    bar.width = width;
    bar.height = BAR_HEIGHT;
    bar.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    bar.blend = QUAD_BLEND_ALPHA;
    bar.blended = 0;
    bar.outline = 0;
    bar.color = color_from_vector(&bar_color);
    bar.order = base->order - 1;
    panel_queue(&bar);
    Label label;
    short offset = float_to_int(ceilf(scale * LOW_GAP));
    short low_x = base->x - offset;
    short low_y = base->y + ENDS_Y;
    sprintf(text, format, low);
    label_init(&label, text, low_x, low_y, base->order + 1, OPTIONS_FONT);
    label.scale_y = ENDS_SCALE;
    label.scale_x = ENDS_SCALE;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    label.alpha = base->alpha;
    label_draw(&label);
    offset = float_to_int(floorf(scale * HIGH_X));
    short high_x = base->x + offset;
    short high_y = base->y + ENDS_Y;
    sprintf(text, format, high);
    label_init(&label, text, high_x, high_y, base->order + 1, OPTIONS_FONT);
    label.scale_y = ENDS_SCALE;
    label.scale_x = ENDS_SCALE;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.alpha = base->alpha;
    label_draw(&label);
    offset = float_to_int(floorf(scale * VALUE_X));
    short value_x = base->x + offset;
    short value_y = base->y + VALUE_Y;
    vector_copy(&label_color, &value_color);
    sprintf(text, format, value);
    label_init(&label, text, value_x, value_y, base->order + 1, OPTIONS_FONT);
    label.scale_y = VALUE_SCALE;
    label.scale_x = VALUE_SCALE;
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
    label.alpha = base->alpha;
    label_draw(&label);
    label_color_reset();
}
