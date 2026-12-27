// the glow the score panel lays over its total, amounts and a tally's value

#include "hud/score_panel.h"
#include "render/quad.h"
#include "ui/sprite.h"

#define MARK_IMAGE 0x27
#define MARK_ORDER 0x1ee

void score_mark_queue(short x, short y, float scale_x, float scale_y,
                      float alpha)
{
    Sprite mark;
    sprite_init(&mark, MARK_IMAGE, x, y, MARK_ORDER);
    mark.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    mark.blend = QUAD_BLEND_ADD_ALPHA;
    mark.scale_x = scale_x;
    mark.scale_y = scale_y;
    mark.alpha = alpha;
    sprite_queue(&mark);
}
