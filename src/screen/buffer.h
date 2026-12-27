// buffer 0 captures the frame for screen effects. distortion and ripples sample
// buffer 1
#ifndef SCREEN_BUFFER_H
#define SCREEN_BUFFER_H
#include "render/vertex.h"

struct D3DTexture;

#define SCREEN_BUFFERS 2

struct ScreenBuffer {
    // buffer 0's is 512 by 512, and buffer 1's is 256 by 256
    D3DTexture *texture;
    // the quad that draws the picture over the screen. buffer 1's isn't used
    QuadVertex vertices[4];
    int unk_74;
};
extern ScreenBuffer screen_buffers[SCREEN_BUFFERS];

// make the textures, and keep the render target and depth buffer that each
// capture sets again. a texture is null if there is no memory for it, and the
// captures don't test for that
void screen_buffers_create(void);

// DRAW_MIDDLE order for buffer 1. distortion draws must follow this capture
#define SCREEN_BUFFER_1_ORDER 127
// on the frame's last step, capture buffer 1. capture buffer 0 for
// SCREEN_OVERLAID, for a dissolve or a fill with screen_dissolve.capture set,
// or for SCREEN_CAPTURING_SMALL. other flags queue a draw that only does a
// pending clear. during SCREEN_CAPTURED, only queue a clear if
// screen_clear_pending is set
void screen_captures_queue(void);

// 0 keeps the buffer pass from drawing. effect_systems_end sets it back to 1
extern int buffer_pass_on;
// on the frame's last step, queue DRAW_GROUP_BUFFER over the captured frame in
// buffer 1
void buffer_pass_queue(void);

#endif
