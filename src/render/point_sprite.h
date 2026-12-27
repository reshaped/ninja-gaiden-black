// the GPU can still be reading one vertex buffer while the CPU fills the next
// in the ring
#ifndef RENDER_POINT_SPRITE_H
#define RENDER_POINT_SPRITE_H
#include <d3d8types.h>

#ifdef NGB_ARM64
typedef __UINTPTR_TYPE__ PointBufferAddress;
#else
typedef unsigned int PointBufferAddress;
#endif

struct D3DResource;
struct D3DTexture;
struct Matrix;

#define POINT_BUFFERS 8
#define POINT_BUFFER_SIZE 0x4000 // in bytes, for 0x400 points

// D3DFVF_XYZ | D3DFVF_DIFFUSE
struct PointSpriteVertex {
    float x;
    float y;
    float z;
    D3DCOLOR color;
};

// the ring. a buffer that couldn't be allocated is null
extern D3DResource *point_buffers[POINT_BUFFERS];
extern unsigned int point_buffer_index; // point_buffer index in the ring
extern D3DResource *point_buffer; // the buffer in use
extern PointBufferAddress point_buffer_address; // where its points are written
extern int unread_c06140; // only 0 is written to it

// create the ring buffers, disable fog and culling and multiply stage 0 texture
// alpha by diffuse alpha
void point_buffers_create(void);
// move on to the next buffer, which must not be null, and return the address to
// write its points to. it waits until the graphics chip is done with the buffer
PointBufferAddress point_buffer_next(void);

// the three below do nothing before a frame's last step

// set the states of point sprites. alphas below 8 are dropped, and depth is
// tested and written. stencil, culling, fog, lighting and light 0 are off, and
// every stage clamps
void point_sprites_begin(int unused);
// turn point sprites, their stage and blending off, and turn fog, light 0,
// D3DCULL_CW and wrapping on. the alpha test stays on, and lighting off
void point_sprites_end(int unused);
// draw the first count points as sprites. a, b and c set distance scaling as in
// D3DRS_POINTSCALE_A through C. a null matrix uses world space. return 0 if
// nothing draws
int point_sprites_draw(const Matrix *matrix, D3DTexture *texture, int count,
                       float size, float a, float b, float c, int blend);

#endif
