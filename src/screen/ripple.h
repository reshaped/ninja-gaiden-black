// ripple rings distort screen buffer 1 around a point in world space
#ifndef SCREEN_RIPPLE_H
#define SCREEN_RIPPLE_H

#include "math/matrix.h"

struct D3DTexture;
struct D3DResource;
struct PixelShader;
struct EffectVertex;

#define RIPPLES 4
#define RIPPLE_FREE (-1)
#define RIPPLE_LONG_STEPS 120
#define RIPPLE_SHORT_STEPS 60
// the frames that must pass since the last start of either kind
#define RIPPLE_LONG_WAIT 120
#define RIPPLE_SHORT_WAIT 30
#define RIPPLE_STRIP_VERTICES 46
#define RIPPLE_ORDER 1001 // in DRAW_MIDDLE, after SCREEN_BUFFER_1_ORDER

struct Ripple {
    int steps_left; // or RIPPLE_FREE
    char pad_4[0xc];
    Matrix matrix; // world matrix for the strip
    D3DResource *buffers[2]; // the strip's vertices, drawn from by turns
    int buffer; // the index of the one drawn last
    char pad_5c[4];
};

extern Ripple screen_ripples[RIPPLES];
extern PixelShader *ripple_pixel_shader;
extern const EffectVertex ripple_strip_vertices[RIPPLE_STRIP_VERTICES];

#define RIPPLE_TEXTURES 10
// 128 by 128 bump maps of a ripple's slopes, one for each phase of its wave
extern D3DTexture *ripple_textures[RIPPLE_TEXTURES];

// allocate the buffers, textures and shader once. even failed buffer
// allocations return 1, leaving a null pointer for the draw to lock
int ripples_init(void);
// start a 120-step ripple at the world matrix. at most four run together.
// suppress starts for 120 frames after initialization or either kind of ripple.
// scene_command_random_seed resets the clock but leaves the last start time
// intact. always returns 1
int ripple_start_long(const Matrix *matrix);
// the same with a ripple of 60 steps and a wait of 30 frames
int ripple_start_short(const Matrix *matrix);
// step the ripples. a long one must step before it is drawn. it returns 1
int ripples_step(void);
// queue the ripples' draws in DRAW_MIDDLE, after screen buffer 1's capture. it
// returns 1, or 0 if no projection is set
int ripples_queue(void);

#endif
