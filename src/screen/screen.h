// shared flags and full-screen fills and quads
#ifndef SCREEN_SCREEN_H
#define SCREEN_SCREEN_H
#include "render/color.h"
#include "render/vertex.h"

struct D3DTexture;

// the bits of screen_flags
#define SCREEN_DISSOLVING 0x1 // the dissolve runs
#define SCREEN_FLAG_2 0x2 // nothing sets it
#define SCREEN_OVERLAID 0x4 // the overlay runs
#define SCREEN_TINTED 0x8 // the tints are drawn
// nothing sets it. with it, buffer 0 would take each frame at 256 by 256
#define SCREEN_CAPTURING_SMALL 0x10
// the fill: screen buffer 0 keeps the last frame shown, for screen_fill_queue.
// a dissolve's start and screen_effects_clear_all end it
#define SCREEN_FILLED 0x40
// the freeze, the spin or the grid keeps a frame in screen buffer 0. no
// dissolve, overlay or tint starts while it is set
#define SCREEN_CAPTURED 0x80

// screen_freeze_steps, screen_spin_ticks or screen_grid_ticks while stopped
#define SCREEN_CLOCK_STOPPED (-1)

// the render target's size in pixels, and the bytes of a row and of a pixel
#define SCREEN_TARGET_WIDTH 720
#define SCREEN_TARGET_HEIGHT 480
#define SCREEN_TARGET_PITCH 3072
#define SCREEN_TARGET_PIXEL_BYTES 4
// replace the tightly packed Size field in each linear texture header with one
// that uses SCREEN_TARGET_PITCH
#define SCREEN_TARGET_SIZE                                                     \
    ((SCREEN_TARGET_PITCH / 64 - 1) << 24 | (SCREEN_TARGET_HEIGHT - 1) << 12 | \
     (SCREEN_TARGET_WIDTH - 1))
#define SCREEN_MIDDLE_X (SCREEN_TARGET_WIDTH / 2)
#define SCREEN_MIDDLE_Y (SCREEN_TARGET_HEIGHT / 2)

enum ScreenQuadBlend {
    SCREEN_QUAD_FADED, // blended by the alpha of the factor given
    // the picture times its own alpha, with nothing kept of what is beneath
    SCREEN_QUAD_REPLACING
};

extern int screen_flags;
extern QuadVertex screen_quad[4]; // each draw of the overlay sets it up
// set it to clear screen buffer 0 to screen_clear_color at its next capture.
// the clear waits while screen_flags is 0, and while the overlay takes the
// captures
extern unsigned char screen_clear_pending;
extern FloatColor screen_clear_color;

// make the dissolve, the tints, the overlay and the distortions ready. call it
// once, after the device is made
void screen_effects_init(void);
// stop the dissolve, the overlay and the tints, and clear screen_flags
void screen_effects_clear_all(void);
// stop the dissolve, the overlay and the tints, but not the fill or a captured
// frame. SCREEN_DISSOLVING stays set until screens_task's next step
void screen_effects_clear(void);
// the same for some of the three. effects is any of SCREEN_DISSOLVING,
// SCREEN_OVERLAID and SCREEN_TINTED
void screen_effects_clear_parts(int effects);

// set the states of a ScreenColorVertex quad with no texture, blended by its
// alpha. the depth and alpha tests, the pixel shader and stage 0's colour
// operation are left as they are
void screen_states_untextured_set(void);

// the two below take a quad's corners in the order top left, top right, bottom
// left, bottom right

// draw the quad with texture, blended by its corners' alpha times texture's
void screen_quad_draw(D3DTexture *texture, const QuadVertex *corners);
// draw the quad in texture's colour alone. blend is a ScreenQuadBlend, and
// SCREEN_QUAD_FADED takes the alpha of *factor, a D3DCOLOR. it returns 1, or 0
// for any other blend, which draws nothing
int screen_quad_draw_blended(D3DTexture *texture, const QuadVertex *corners,
                             int blend, const unsigned int *factor);

// stop the overlay, and have screen buffer 0 take the last frame shown. while
// SCREEN_CAPTURED is set, the buffer keeps the captured frame instead
void screen_fill_begin(void);
// draw screen buffer 0 over a pixel rectangle in DRAW_LAST. multiply by color.
// alpha blends only if the previous draw left blending enabled
//
// all calls in a frame share one rectangle. a later dissolve covers the last
// rectangle
void screen_fill_queue(int order, const float *rect, const float *color);

#endif
