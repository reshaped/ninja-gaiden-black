// texture stages and hooks for one mesh part. see model/material.h for the rest
// of the material
#ifndef RENDER_MESH_PASS_H
#define RENDER_MESH_PASS_H

struct D3DTexture;
struct Material;
struct PixelShader;
struct StateCommand;

struct TextureStage {
    int unk_0;
    // before model_file_xpr_bind this holds the XPR texture index or a negative
    // value for none. after binding it can be null
#ifdef NGB_ARM64
    union {
        int texture_index;
        D3DTexture *texture;
    };
#else
    D3DTexture *texture;
#endif
    char unk_8[8];
    unsigned int color_op;
    unsigned int color_args[3]; // D3DTSS_COLORARG0, 1 and 2
    unsigned int alpha_op;
    unsigned int alpha_args[3]; // D3DTSS_ALPHAARG0, 1 and 2
    unsigned int lod_bias; // D3DTSS_MIPMAPLODBIAS, as a float's bits
    unsigned int unk_34;
    unsigned int transform_flags; // D3DTSS_TEXTURETRANSFORMFLAGS
    // for a nonzero D3DTSS_TEXCOORDINDEX the texture transform maps x and y
    // from [-1, 1] to [0, 1] with v increasing downward
    unsigned int texcoord_index;
};

// extra state changes around the material draw
enum MaterialHook {
    MATERIAL_HOOKS_END,
    MATERIAL_HOOK_WIREFRAME,
    // subtract source from destination when blending
    MATERIAL_HOOK_SUBTRACT,
    // leaves states alone. model_file_xpr_bind marks the mesh so mesh_queue
    // queues its far items twice
    MATERIAL_HOOK_FAR_DEPTH,
    MATERIAL_HOOK_BUMP // stage 1's texture bends stage 2's
};

// material_draw runs these commands in order
struct PassDrawStates {
    StateCommand *before; // ahead of the material's own states
    StateCommand *draw; // after them, ahead of the strip
    StateCommand *after; // after the strip
};

// commands that supply their own material inherit this alpha. -1 between draws
extern float material_alpha;
extern PixelShader *bump_pixel_shader;

// skip alpha <= 0 and fade below 1. an unlit material that blends by alpha
// needs one free texture stage for the fade
void material_draw(Material *material, PassDrawStates *states, float alpha);
// emit triangles without changing render state
void material_strip_draw(Material *material);
void bump_pixel_shader_create(void);

// each _end restores defaults regardless of the previous state.
// material_bump_end leaves D3DTSS_MIPMAPLODBIAS at 4 on the bumped stage
void material_wireframe_begin(Material *material);
void material_wireframe_end(Material *material);
void material_subtract_begin(Material *material);
void material_subtract_end(Material *material);
void material_far_depth_begin(Material *material);
void material_far_depth_end(Material *material);
void material_bump_begin(Material *material);
void material_bump_end(Material *material);

#endif
