#include "render/color.h"
#include "render/distortion.h"
#include "render/graphics.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/tint.h"

// shift the full-screen corners half a pixel up and left to align with pixel
// edges
static inline void screen_corners_place(QuadVertex *corners)
{
    float width = (float)present_parameters.BackBufferWidth;
    corners[0].x = -0.5F;
    corners[1].x = width - 0.5F;
    corners[2].x = -0.5F;
    corners[3].x = width - 0.5F;
    corners[0].y = -0.5F;
    corners[1].y = -0.5F;
    float bottom = (float)present_parameters.BackBufferHeight - 0.5F;
    corners[2].y = bottom;
    corners[3].y = bottom;
    for (int i = 0; i < 4; i++) {
        corners[i].z = 0.0F;
    }
    for (int i = 0; i < 4; i++) {
        corners[i].w = 1.0F;
    }
    for (int i = 0; i < 4; i++) {
        corners[i].color = OPAQUE_WHITE;
    }
    corners[0].u = 0.0F;
    corners[0].v = 0.0F;
    corners[1].u = 1.0F;
    corners[1].v = 0.0F;
    corners[2].u = 0.0F;
    corners[2].v = 1.0F;
    corners[3].u = 1.0F;
    corners[3].v = 1.0F;
}

// SCREEN_DISSOLVING is left for the dissolve's next step to clear
static inline void screen_dissolve_reset(void)
{
    screen_dissolve.steps_left = 0;
    screen_dissolve.steps = 0;
    screen_dissolve.unk_8 = 0;
    screen_dissolve.capture = 0;
    screen_dissolve.counted = 0;
    screen_dissolve.from = 1.0F;
    screen_dissolve.target = 0.0F;
    screen_dissolve.alpha = 1.0F;
    screen_dissolve.held = 0;
    screen_dissolve.order = SCREEN_DISSOLVE_ORDER;
}

QuadVertex screen_quad[4];

void screen_effects_init(void)
{
    screen_dissolve_reset();
    screen_tints_reset();
    screen_overlay_init(&screen_overlay);
    distortions_init();
    float width = (float)present_parameters.BackBufferWidth;
    screen_corners_place(screen_quad);
    screen_tint_quad[0].position.x = 0.0F;
    screen_tint_quad[0].position.y = 0.0F;
    screen_tint_quad[0].position.z = 0.0F;
    screen_tint_quad[0].position.w = 1.0F;
    // @hack spelling: width is converted through a conditional with an unused
    // double arm, though the cast can take width alone
    screen_tint_quad[1].position.x = (float)(true ? width : 0.0);
    screen_tint_quad[1].position.y = 0.0F;
    screen_tint_quad[1].position.z = 0.0F;
    screen_tint_quad[1].position.w = 1.0F;
    screen_tint_quad[2].position.x = 0.0F;
    screen_tint_quad[2].position.y = (float)present_parameters.BackBufferHeight;
    screen_tint_quad[2].position.z = 0.0F;
    screen_tint_quad[2].position.w = 1.0F;
    screen_tint_quad[3].position.x = screen_tint_quad[1].position.x;
    screen_tint_quad[3].position.y = screen_tint_quad[2].position.y;
    screen_tint_quad[3].position.z = 0.0F;
    screen_tint_quad[3].position.w = 1.0F;
    for (int i = 0; i < 4; i++) {
        screen_tint_quad[i].color = OPAQUE_WHITE;
    }
    screen_corners_place(screen_buffers[0].vertices);
    screen_corners_place(screen_buffers[1].vertices);
}

void screen_effects_clear_all(void)
{
    screen_tint_stop(0);
    screen_tint_stop(1);
    screen_tint_stop(2);
    screen_dissolve_reset();
    screen_overlay_defaults_set();
    screen_flags = 0;
}

void screen_effects_clear(void)
{
    screen_dissolve_reset();
    screen_overlay_reset();
    screen_tint_stop(0);
    screen_tint_stop(1);
    screen_tint_stop(2);
}

void screen_effects_clear_parts(int effects)
{
    if (effects & SCREEN_DISSOLVING) {
        screen_dissolve_reset();
    }
    if (effects & SCREEN_OVERLAID) {
        screen_overlay_reset();
    }
    if (effects & SCREEN_TINTED) {
        screen_tint_stop(0);
        screen_tint_stop(1);
        screen_tint_stop(2);
    }
}
