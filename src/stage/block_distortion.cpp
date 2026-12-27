// the parts of BLOCK_DISTORTION, and the draw it queues

#include <d3d8.h>
#include <d3d8types.h>
#include <stdlib.h>
#include <xgraphics.h>
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/state.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/room.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/linear_texture.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "stage/block.h"
#include "stage/stage.h"
#include "unit/unit.h"
#include "stage/block_distortion/values.inc"

#define PATCH_HIDDEN 0
#define PATCH_SHOWN 1
#define PATCH_UNSETTLED (-1)

struct DistortionPatch {
    Vector position; // in the space of the stage's MapFrame
    float alpha; // base alpha before the camera distance fade
    char unk_14[4];
    float radius; // it fades out as the camera comes this near
    short room; // negative skips the room readiness check
    short shown; // PATCH_ visibility recalculated each draw
};

// a texture stage state and its value on each texture stage
struct SavedStageState {
    int state;
    unsigned int values[D3DTSS_MAXSTAGES];
};

D3DPIXELSHADERDEF distortion_shader_program = {
#include "stage/block_distortion/distortion_shader_program.inc"
};

// the view's middle in the target, for the patches. nothing writes either
float distortion_offset_v = DISTORTION_OFFSET_V_INITIAL;
float distortion_offset_u = DISTORTION_OFFSET_U_INITIAL;

PatchVertex distortion_patch_quad[4] = {
#include "stage/block_distortion/distortion_patch_quad.inc"
};

// upload pixel shader constant 0 before clamping its first component to [0, 1].
// subsequent draws use the clamped value for all four components
float distortion_shader_constant[4] = {
#include "stage/block_distortion/distortion_shader_constant.inc"
};

#define SAVED_RENDER_STATES 14
#define SAVED_STAGE_STATES 15
// warp the screen into a texture. each patch samples that texture at its
// screen position with alpha = 2 * texture alpha * patch alpha.
//
// restore the render target, render states, shaders and textures. transforms
// and pixel shader constant 0 stay changed. the viewport covers the full target
void distortion_block_draw(DistortionDraw *draw)
{
    DistortionBlock *block = draw->block;
    DistortionPatch *patches =
        (DistortionPatch *)((char *)block + block->patches_offset);
    Stage *stage = draw->stage;
    for (unsigned int i = 0; i < block->count; i++) {
        patches[i].shown = PATCH_UNSETTLED;
    }
    // check each room once at its first patch
    //
    // @hack spelling: both branches walk the remaining patches to propagate
    // the room's visibility
    for (unsigned int i = 0; i < block->count; i++) {
        if (patches[i].shown != PATCH_UNSETTLED) {
            continue;
        }
        if (patches[i].room < 0) {
            patches[i].shown = PATCH_SHOWN;
        } else if (room_is_ready(patches[i].room)) {
            patches[i].shown = PATCH_SHOWN;
            for (unsigned int j = i + 1; j < block->count; j++) {
                if (patches[j].room == patches[i].room) {
                    patches[j].shown = PATCH_SHOWN;
                }
            }
        } else {
            patches[i].shown = PATCH_HIDDEN;
            for (unsigned int j = i + 1; j < block->count; j++) {
                if (patches[j].room == patches[i].room) {
                    patches[j].shown = PATCH_HIDDEN;
                }
            }
        }
    }
    short unit = -1; // the block's unit, or -1 for none
    if (block->unit_family >= 0) {
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == block->unit_family &&
                units[i].kind == block->unit_kind) {
                unit = i;
                break;
            }
        }
    }
    __declspec(align(16)) Matrix to_world;
    matrix_copy_inline(&to_world, &map_frames[stage->map_frame].to_world);
    D3DTexture *noise = model_file_texture_inline(draw->file, block->noise);

    D3DSurface *render_target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    StateValue saved[SAVED_RENDER_STATES] = {
        {D3DRS_CULLMODE, 0},         {D3DRS_ZENABLE, 0},
        {D3DRS_ZWRITEENABLE, 0},     {D3DRS_STENCILENABLE, 0},
        {D3DRS_ALPHABLENDENABLE, 0}, {D3DRS_ALPHATESTENABLE, 0},
        {D3DRS_COLORWRITEENABLE, 0}, {D3DRS_BLENDOP, 0},
        {D3DRS_SRCBLEND, 0},         {D3DRS_DESTBLEND, 0},
        {D3DRS_LIGHTING, 0},         {D3DRS_VERTEXBLEND, 0},
        {D3DRS_TEXTUREFACTOR, 0},    {D3DRS_FOGENABLE, 0},
    };
    for (unsigned int i = 0; i < SAVED_RENDER_STATES; i++) {
        saved[i].value = state_cache.render_states[saved[i].state];
    }
    VertexShaderHandle saved_vertex_shader = state_cache.vertex_shader;
    PixelShader *saved_pixel_shader = state_cache.pixel_shader;
    D3DTexture *saved_textures[D3DTSS_MAXSTAGES];
    for (int t = 0; t < D3DTSS_MAXSTAGES; t++) {
        saved_textures[t] = state_cache.textures[t];
    }
    SavedStageState saved_stage_states[SAVED_STAGE_STATES] = {
        {D3DTSS_ADDRESSU},
        {D3DTSS_ADDRESSV},
        {D3DTSS_ADDRESSW},
        {D3DTSS_COLOROP},
        {D3DTSS_COLORARG0},
        {D3DTSS_COLORARG1},
        {D3DTSS_COLORARG2},
        {D3DTSS_ALPHAOP},
        {D3DTSS_ALPHAARG0},
        {D3DTSS_ALPHAARG1},
        {D3DTSS_ALPHAARG2},
        // @hack redundant: a state the draw never sets, kept and put back
        {D3DTSS_RESULTARG},
        {D3DTSS_TEXTURETRANSFORMFLAGS},
        {D3DTSS_TEXCOORDINDEX},
        {D3DTSS_ALPHAKILL},
    };
    for (unsigned int i = 0; i < SAVED_STAGE_STATES; i++) {
        for (int t = 0; t < D3DTSS_MAXSTAGES; t++) {
            saved_stage_states[i].values[t] =
                state_cache
                    .texture_stage_states[t][saved_stage_states[i].state];
        }
    }

    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached(D3DRS_FOGENABLE, 0);

    D3DTexture *target = model_file_texture_inline(draw->file, block->target);
    // @bug memory: if the heap is full, D3DSurface_GetDesc receives a null
    // surface
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2(target, 0);
    D3DDevice_SetRenderTarget(surface, NULL);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(surface, &description);
    float width = (float)description.Width;
    float height = (float)description.Height;
    D3DSurface_GetDesc(render_target, &description);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &block->textures[block->current],
                       render_target->Data,
                       linear_pitch(description.Format, description.Width));

    // texture coordinate sets 1 and 2 store the source column and row in z.
    // the top corners sample the bottom row, flipping the image vertically
    WarpVertex quad[4] = {
        {{-0.5F, height - 1.5F, 0.0F, 1.0F},
         0.0F,
         block->phase,
         {WARP_REACH_ACROSS, 0.0F, 0.0F},
         {0.0F, WARP_REACH_DOWN, 0.0F},
         0.0F,
         0.0F},
        {{width - 1.5F, height - 1.5F, 0.0F, 1.0F},
         WARP_NOISE_SPAN,
         block->phase,
         {WARP_REACH_ACROSS, 0.0F, WARP_SCREEN_WIDTH},
         {0.0F, WARP_REACH_DOWN, 0.0F},
         1.0F,
         0.0F},
        {{-0.5F, -0.5F, 0.0F, 1.0F},
         0.0F,
         block->phase + WARP_NOISE_SPAN,
         {WARP_REACH_ACROSS, 0.0F, 0.0F},
         {0.0F, WARP_REACH_DOWN, WARP_SCREEN_HEIGHT},
         0.0F,
         1.0F},
        {{width - 1.5F, -0.5F, 0.0F, 1.0F},
         WARP_NOISE_SPAN,
         block->phase + WARP_NOISE_SPAN,
         {WARP_REACH_ACROSS, 0.0F, WARP_SCREEN_WIDTH},
         {0.0F, WARP_REACH_DOWN, WARP_SCREEN_HEIGHT},
         1.0F,
         1.0F},
    };
    vertex_shader_set_cached_inline(WARP_VERTEX_FORMAT);
    pixel_shader_set_cached(block->shader);
    // @hack redundant: two states given again the values set above
    render_state_set_cached(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    texture_set_cached(0, noise);
    texture_set_cached(1, noise);
    texture_set_cached(2, &block->textures[block->current]);
    texture_set_cached(3, NULL);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    texture_stage_state_set_cached(2, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_TEXCOORDINDEX, 2);
    texture_stage_state_set_cached(3, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(3, D3DTSS_TEXCOORDINDEX, 3);
    D3DDevice_SetPixelShaderConstant(0, distortion_shader_constant, 1);
    if (distortion_shader_constant[0] > 1.0F) {
        distortion_shader_constant[0] = 1.0F;
    } else if (distortion_shader_constant[0] < 0.0F) {
        distortion_shader_constant[0] = 0.0F;
    }
    distortion_shader_constant[1] = distortion_shader_constant[2] =
        distortion_shader_constant[3] = distortion_shader_constant[0];
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, quad, sizeof(WarpVertex));
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(render_target, depth);
    D3DResource_Release(render_target);
    D3DResource_Release(depth);

    // @hack redundant: states set again to the values they hold, from here to
    // the patches' loop, such as D3DRS_BLENDOP
    vertex_shader_set_cached_inline(PATCH_VERTEX_FORMAT);
    pixel_shader_set_cached(saved_pixel_shader);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    texture_set_cached(0, target);
    texture_set_cached(
        1, model_file_texture_inline(draw->file, block->patch_texture));
    texture_set_cached(2, NULL);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_COUNT3 | D3DTTFF_PROJECTED);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX,
                                          D3DTSS_TCI_CAMERASPACEPOSITION);
    {
        __declspec(align(16)) Matrix projected;
        matrix_base_get(&projected);
        projected.m[8] = distortion_offset_u;
        projected.m[9] = distortion_offset_v;
        projected.m[0] = camera_matrices.projection.m[0] * 0.5F;
        projected.m[5] = camera_matrices.projection.m[5] * 0.5F;
        transform_set(D3DTS_TEXTURE0, &projected);
    }
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE2X);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAKILL, D3DTALPHAKILL_ENABLE);
    texture_stage_state_set_cached(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

    __declspec(align(16)) Matrix facing;
    matrix_push_or_base(NULL);
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    matrix_current_get(&facing);
    matrix_pop(1);
    transform_set_cached(D3DTS_VIEW, &camera_matrices.view);
    transform_set_cached(D3DTS_PROJECTION, &camera_matrices.projection);
    for (unsigned int i = 0; i < block->count; i++) {
        DistortionPatch *patch = &patches[i];
        if (patch->shown != PATCH_SHOWN) {
            continue;
        }
        // @hack redundant: the code takes pointers to to_world and at, then
        // tests &to_world. vector_transform(&at, &patch->position, &to_world)
        // needs neither step
        Vector at;
        const Matrix *transform = &to_world;
        Vector *position = &at;
        if (&to_world) {
            vector_transform(position, &patch->position, transform);
        }
        // @hack redundant: a w nothing reads
        at.w = 1.0F;
        float alpha = patch->alpha;
        float distance = vector_distance(&at, &camera.position);
        if (distance < patch->radius) {
            float half = patch->radius * 0.5F;
            float fade = (distance - half) / half;
            if (fade < 0.0F) {
                fade = 0.0F;
            }
            if (alpha > fade) {
                alpha = fade;
            }
        }
        if (unit >= 0) {
            distance = vector_distance(&at, &units[unit].positions[0]);
            if (distance < block->unit_radius) {
                float half = block->unit_radius * 0.5F;
                float fade = (distance - half) / half;
                if (fade < 0.0F) {
                    fade = 0.0F;
                }
                if (alpha > fade) {
                    alpha = fade;
                }
            }
        }
        if (alpha > 0.0F) {
            render_state_set_cached(
                D3DRS_TEXTUREFACTOR,
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD((alpha * 255.0F)), 0xff,
                              0xff, 0xff));
            facing.m[12] = at.x;
            facing.m[13] = at.y;
            facing.m[14] = at.z;
            transform_set(D3DTS_WORLD, &facing);
            D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4,
                                     distortion_patch_quad,
                                     sizeof(PatchVertex));
        }
    }
    // @bug memory: state_cache retains stack addresses for the stage 0 texture
    // transform (base) and, after a patch, the world transform (facing).
    // reusing either address can skip the next Direct3D update
    {
        __declspec(align(16)) Matrix base;
        matrix_base_get(&base);
        transform_set(D3DTS_TEXTURE0, &base);
    }

    for (unsigned int i = 0; i < SAVED_RENDER_STATES; i++) {
        render_state_set_cached(saved[i].state, saved[i].value);
    }
    vertex_shader_set_cached_inline(saved_vertex_shader);
    // @hack redundant: the pixel shader the patches drew with, set again
    pixel_shader_set_cached(saved_pixel_shader);
    for (int t = 0; t < D3DTSS_MAXSTAGES; t++) {
        texture_set_cached(t, saved_textures[t]);
    }
    for (unsigned int i = 0; i < SAVED_STAGE_STATES; i++) {
        for (int t = 0; t < D3DTSS_MAXSTAGES; t++) {
            texture_stage_state_set_cached(t, saved_stage_states[i].state,
                                           saved_stage_states[i].values[t]);
        }
    }
    block->current = !block->current;
}

int distortion_block_start(Stage *stage, DistortionBlock *block)
{
    // @hack redundant: a store of made that the start overwrites unread
    block->made = 0;
    block->phase = 0.0F;
    block->current = 0;
    D3DSurface *drawn = D3D__pDevice->buffers[0];
    D3DResource_AddRef(drawn);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(drawn, &description);
    unsigned int rounded_width = width_rounded(description.Width);
    unsigned int data = drawn->Data;
    unsigned int pixel_bytes = XGBytesPerPixelFromFormat(description.Format);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &block->textures[0], data,
                       rounded_width * pixel_bytes);
    D3DResource_Release(drawn);
    D3DSurface *shown = D3D__pDevice->buffers[1];
    D3DResource_AddRef(shown);
    data = shown->Data;
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &block->textures[1], data,
                       rounded_width * pixel_bytes);
    D3DResource_Release(shown);
    // @bug uninitialized: on allocation failure draw and stop use the old value
    // of block->shader
    D3DDevice_CreatePixelShader(&distortion_shader_program, &block->shader);
    block->made = 1;
    D3DTexture *noise = model_file_texture(stage->model->file, block->noise);
    // @bug memory: if the heap is full, D3DSurface_GetDesc receives a null
    // surface
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2(noise, 0);
    D3DSurface_GetDesc(surface, &description);
    D3DResource_BlockUntilNotBusy(surface);
    unsigned int address, row_bytes, slice, format, size;
    texture_level_layout((D3DTexture *)surface, 0, 0, &address, &row_bytes,
                         &slice, &format, &size);
#ifdef NGB_ARM64
    // address counts from the model's texture data, as Data does
    unsigned int *texels = (unsigned int *)ngb::resource_data(noise);
#else
    unsigned int *texels = (unsigned int *)address;
#endif
    unsigned int count = description.Height * description.Width;
    for (unsigned int i = 0; i < count; i++) {
        // @bug arithmetic: rand() returns at most RAND_MAX, 0x7fff. the
        // first two masks always give 0, and the third a byte below 0x80
        texels[i] = rand() & 0xff000000;
        texels[i] |= rand() & 0xff0000;
        texels[i] |= (rand() & 0xff00) | 0xff;
    }
    D3DResource_Release(surface);
    return 0;
}

int distortion_block_queue(Stage *stage, DistortionBlock *block)
{
    if (!block->made) {
        return 1;
    }
    if (block->map != map_current) {
        return 1;
    }
    if (!block->count) {
        return 1;
    }
    block->draw.file = stage->model->file;
    block->draw.block = block;
    block->draw.stage = stage;
    DrawItem item;
    item.argument = (DrawArgument)&block->draw;
    item.function = DRAW_CALLBACK(distortion_block_draw);
    item.key.depth = 0.0F;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    return 0;
}

int distortion_block_stop(DistortionBlock *block)
{
    D3DDevice_DeletePixelShader(block->shader);
    block->made = 0;
    return 0;
}
