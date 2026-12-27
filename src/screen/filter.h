// blur an image and add it back to the frame with a tint
#ifndef SCREEN_FILTER_H
#define SCREEN_FILTER_H
#include "math/vector.h"

struct D3DTexture;
struct Model;
struct PassStates;

// the picture that is blurred
enum ScreenFilterMode {
    SCREEN_FILTER_OFF,
    SCREEN_FILTER_BLUR, // the meshes given to screen_filter_states_queue
    // the frame's light in one colour, keeping the part above half brightness.
    // the frame itself is replaced by its light in that colour
    SCREEN_FILTER_GLOW,
    // add screen_filter_constant_0 to the frame and expand each channel around
    // half brightness
    SCREEN_FILTER_SHADE
};

// a stage sets the mode, the textures and the colours. while the shade shows,
// screen_shade_step writes over them all, and doesn't put them back

extern int screen_filter_mode; // a ScreenFilterMode
// blur draws meshes into this texture after screen_filter_texture_prepare. glow
// captures the frame into it and requires swizzled storage. both skip the draw
// if the texture is null
extern D3DTexture *screen_filter_texture;
// blur requires work_a at least 360 x 480 and work_b at 512 x 256. other modes
// require all three textures. work_b has half the height of work_a and work_c
// half the width of work_b
extern D3DTexture *screen_filter_work_a;
extern D3DTexture *screen_filter_work_b;
extern D3DTexture *screen_filter_work_c;
// red, green and blue, from 0 to 1. the glow weighs the frame's channels by it,
// and the shade adds it to them
extern Vector screen_filter_constant_0;
// red, green and blue, from 0 to 1. the blur is added at twice this colour
extern Vector screen_filter_tint;

// turn the filter off, its textures null and its colours at their defaults
void screen_filter_reset(void);
// make the pixel shaders, unless they are made. call it before any draw
void screen_filter_shaders_create(void);
// reuse the texture memory for a linear copy of the render target. the first
// level needs SCREEN_TARGET_PIXEL_BYTES per target pixel. each call leaks a
// surface and a render target reference
void screen_filter_texture_prepare(void);
// append commands to draw into screen_filter_texture. the first call clears it.
// return null outside SCREEN_FILTER_BLUR, before the final step, or without a
// texture, even if states was supplied
//
// exhausting either pool sends the remaining parts to the frame. one remaining
// command slot can cause an overrun
PassStates *screen_filter_states_queue(Model *model, PassStates *states,
                                       int index);
// blur the mode's picture and add it to the frame, on a frame's last step. call
// it from a queued draw. it returns 0
int screen_filter_draw(void);

#endif
