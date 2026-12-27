// the banner down the screen's right edge

#include <xbox.h>
#include "math/angle.h"
#include "render/graphics.h"
#include "system/main.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"

// where the banner's two images meet across, in pixels
#define BANNER_X 599
#define BANNER_RIGHT_X 659 // on a narrow display, with right set
#define BANNER_WIDE_X 540 // in a wide back buffer
#define BANNER_SCALE 1.174F
#define NARROW_DISPLAY_WIDTH_SCALE 1.25F // on top of BANNER_SCALE
#define SCREEN_BOTTOM 480

// @hack link: __forceinline replaces inline to keep this body in the two
// functions below and keep those two out of their callers
static __forceinline void side_banner_images_queue(int image, float alpha,
                                                   short order, short x,
                                                   float width_scale)
{
    Sprite sprite;
    sprite_init(&sprite, image, x, 0, order);
    sprite.scale_x = width_scale * BANNER_SCALE;
    sprite.scale_y = BANNER_SCALE;
    sprite.alpha = alpha;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite_queue(&sprite);
    sprite_init(&sprite, image + 1, x, SCREEN_BOTTOM, order);
    sprite.scale_x = BANNER_SCALE;
    sprite.scale_y = width_scale * BANNER_SCALE;
    sprite.angle = QUARTER_TURN_RADIANS;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
}

void side_banner_queue(int image, float alpha, short order, int right)
{
    short x = BANNER_X;
    float width_scale = 1.0F;
    if (!(system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
        width_scale = NARROW_DISPLAY_WIDTH_SCALE;
        if (right) {
            x = BANNER_RIGHT_X;
        }
    }
    side_banner_images_queue(image, alpha, order, x, width_scale);
}

void side_banner_queue_wide(int image, float alpha, short order, int right)
{
    short x = BANNER_X;
    float width_scale =
        (present_parameters.Flags >> 4) & 1 ? WIDE_BUFFER_WIDTH_SCALE : 1.0F;
    if ((present_parameters.Flags >> 4) & 1) {
        x = BANNER_WIDE_X;
    }
    if (!(system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
        width_scale = NARROW_DISPLAY_WIDTH_SCALE;
        if (right) {
            x = BANNER_RIGHT_X;
        }
    }
    side_banner_images_queue(image, alpha, order, x, width_scale);
}
