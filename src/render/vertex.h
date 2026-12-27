// D3DFVF_XYZRHW vertices use pixel coordinates. PatchVertex uses local patch
// coordinates
#ifndef RENDER_VERTEX_H
#define RENDER_VERTEX_H
#include <d3d8types.h>
#include "math/vector.h"

struct ScreenPosition {
    float x;
    float y;
    float z;
    float w; // the reciprocal of the depth
    ScreenPosition()
    {
    }
    ScreenPosition(float x_, float y_, float z_, float w_)
    {
        x = x_;
        y = y_;
        z = z_;
        w = w_;
    }
};

// D3DFVF_XYZRHW | D3DFVF_TEX1
struct ScreenVertex {
    ScreenPosition position;
    float u;
    float v;
};

// D3DFVF_XYZRHW | D3DFVF_DIFFUSE
struct ScreenColorVertex {
    ScreenPosition position;
    D3DCOLOR color;
};

// D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1
struct QuadVertex {
    float x;
    float y;
    float z;
    float w; // the reciprocal of the depth
    D3DCOLOR color;
    float u;
    float v;
};

// a corner of the quad that draws the screen, warped by noise, into a texture.
// PatchVertex's quads then show that texture
struct WarpVertex {
    Vector position; // w is the reciprocal of the depth
    float u0; // the noise
    float v0;
    float texcoords_1[3]; // WARP_REACH_ACROSS, 0, and the column read
    float texcoords_2[3]; // 0, WARP_REACH_DOWN, and the row read
    float u3;
    float v3;
    unsigned int pad_38[2];
};
#define WARP_VERTEX_FORMAT                                                     \
    (D3DFVF_XYZRHW | D3DFVF_TEX4 | D3DFVF_TEXCOORDSIZE3(1) |                   \
     D3DFVF_TEXCOORDSIZE3(2))
#define WARP_SCREEN_WIDTH 720.0F
#define WARP_SCREEN_HEIGHT 480.0F
#define WARP_REACH 12.0F
// the farthest the noise moves the pixel read, in pixels
#define WARP_REACH_ACROSS (0.9F * WARP_REACH)
#define WARP_REACH_DOWN (0.6F * WARP_REACH)
// how much of the noise texture the quad spans, across and down
#define WARP_NOISE_SPAN 0.75F

struct PatchVertex {
    float position[3];
    float texcoords_0[3];
    float u1;
    float v1;
};
#define PATCH_VERTEX_FORMAT (D3DFVF_XYZ | D3DFVF_TEX2 | D3DFVF_TEXCOORDSIZE3(0))

#endif
