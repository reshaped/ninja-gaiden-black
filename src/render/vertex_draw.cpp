#include <d3d8.h>
#include "camera/view.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_sprite.h"
#include "render/state_cache.h"
#include "render/vertex_draw.h"
#include "system/main.h"

// fixed-function format passed as the vertex shader handle
#define EFFECT_VERTEX_FORMAT (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2)

void vertex_strip_draw(VertexDraw *draw)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
    transform_set_cached(D3DTS_WORLD, draw->matrix);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    transform_set_cached(D3DTS_WORLD2, &matrix_base);
    texture_set_cached(0, draw->texture);
    texture_set_cached(1, draw->alpha_texture);
    if (draw->depth_test) {
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    } else {
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
        render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    }
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_MIRROR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_MIRROR);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    for (int stage = 0; stage < 2; stage++) {
        texture_stage_state_set_cached_inline(
            stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_TEXCOORDINDEX,
                                              stage);
    }
    blend_mode_set(draw->blend_mode);
    texture_stage_combiner_set(0, draw->combiner);
    // keep the first texture's colour and mask its alpha with the second
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_set_cached(2, 0);
    texture_stage_state_set_cached_inline(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached(D3DRS_BLENDOP, blend_ops[draw->blend_op]);
    vertex_shader_set_cached_inline(EFFECT_VERTEX_FORMAT);
    // three vertices for the first triangle, then one per triangle
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, draw->count + 2,
                             draw->vertices, sizeof(EffectVertex));
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    blend_mode_set(BLEND_MODE_ALPHA);
    texture_stage_combiner_set(0, COMBINER_TEXTURE);
}

void vertex_point_sprites_draw(VertexDraw *draw)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
    texture_stage_combiner_set(POINT_SPRITE_STAGE, COMBINER_TEXTURE);
    texture_stage_state_set_cached_inline(
        POINT_SPRITE_STAGE, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(POINT_SPRITE_STAGE,
                                          D3DTSS_TEXCOORDINDEX, 0);
    D3DDevice_LightEnable(0, 0);
    render_state_set_cached_inline(D3DRS_POINTSPRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_POINTSCALEENABLE, 1);
    transform_set_cached(D3DTS_WORLD, draw->matrix);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    transform_set_cached(D3DTS_WORLD2, &matrix_base);
    texture_set_cached(POINT_SPRITE_STAGE, draw->texture);
    if (draw->depth_test) {
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    } else {
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
        render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    }
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    blend_mode_set(draw->blend_mode);
    texture_stage_combiner_set(0, draw->combiner);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    vertex_shader_set_cached_inline(EFFECT_VERTEX_FORMAT);
    // Direct3D ignores field of view when sizing points. enlarge the sprites as
    // the view narrows. unk_f4 stays zero, so size is a quarter of scale
    float size = system_state.unk_f4;
    float scale = 0.8F / camera.view_angle;
    if (system_state.unk_f4 > 1) {
        size = (size - 1.0F) * 0.5F;
    } else {
        size = 0.25F;
    }
    render_state_set_cached(D3DRS_POINTSIZE, float_bits(size * scale));
    render_state_set_cached(D3DRS_POINTSCALE_A, float_bits(0.0F));
    render_state_set_cached(D3DRS_POINTSCALE_B, float_bits(0.0F));
    render_state_set_cached(D3DRS_POINTSCALE_C, float_bits(20.0F));
    blend_op_set(draw->blend_op);
    D3DDevice_DrawVerticesUP(D3DPT_POINTLIST, draw->count, draw->vertices,
                             sizeof(EffectVertex));
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    blend_mode_set(BLEND_MODE_ALPHA);
    texture_stage_combiner_set(0, COMBINER_TEXTURE);
    render_state_set_cached(D3DRS_POINTSPRITEENABLE, 0);
    render_state_set_cached(D3DRS_POINTSCALEENABLE, 0);
    texture_set_cached(POINT_SPRITE_STAGE, 0);
    texture_stage_state_set_cached(POINT_SPRITE_STAGE, D3DTSS_COLOROP,
                                   D3DTOP_DISABLE);
    texture_stage_state_set_cached(POINT_SPRITE_STAGE, D3DTSS_ALPHAOP,
                                   D3DTOP_DISABLE);
    D3DDevice_LightEnable(0, 1);
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_CW);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
}
