// effect geometry for triangle strips and point sprites
#ifndef RENDER_VERTEX_DRAW_H
#define RENDER_VERTEX_DRAW_H
#include <d3d8types.h>

struct D3DTexture;
struct Matrix;

struct EffectVertex {
    union {
        float position[3];
        struct {
            float x;
            float y;
            float z;
        };
    };
    D3DCOLOR color;
    float u;
    float v;
    float u1;
    float v1;
};

struct VertexDraw {
    EffectVertex *vertices;
    int unk_4;
    D3DTexture *texture;
    D3DTexture *alpha_texture; // alpha mask for strips only
    const Matrix *matrix; // world transform
    int count; // triangles for strips, points for sprites
    int blend_mode; // a BlendModeIndex
    int combiner; // a CombinerIndex
    int blend_op; // a BlendOpIndex
    int depth_test; // zero disables depth testing. nonzero preserves it
};

// both draws run on the final step with lighting and depth writes off. they
// restore the game's defaults for most states and leave lighting off and the
// stencil test on

// draw count + 2 vertices. leave alpha blending on, fog and culling off
void vertex_strip_draw(VertexDraw *draw);
// draw count sprites of equal world size. leave fog, light 0 and D3DCULL_CW on
// and blending off
void vertex_point_sprites_draw(VertexDraw *draw);

#endif
