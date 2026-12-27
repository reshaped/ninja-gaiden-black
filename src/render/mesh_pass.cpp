#include <d3d8.h>
#include <d3d8types.h>
#include "math/float_word.h"
#include "math/matrix.h"
#include "model/material.h"
#include "model/mesh.h"
#include "render/mesh_pass.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/mesh_pass/values.inc"

typedef void (*MaterialHookFunction)(Material *material);

// nonzero lets a material turn fog on. nothing changes it
int material_fog_allowed = MATERIAL_FOG_ALLOWED_INITIAL;

float material_alpha = MATERIAL_ALPHA_INITIAL;

// takes x and y from -1 to 1 onto u and v from 0 to 1, v downward
Matrix texture_stage_matrix = {
#include "render/mesh_pass/texture_stage_matrix.inc"
};

// indexed by MaterialHook
MaterialHookFunction material_hooks_before[] = {
    0,
    material_wireframe_begin,
    material_subtract_begin,
    material_far_depth_begin,
    material_bump_begin,
};

MaterialHookFunction material_hooks_after[] = {
    0,
    material_wireframe_end,
    material_subtract_end,
    material_far_depth_end,
    material_bump_end,
};

// alpha override for the next material_draw. nothing sets the enable flag
float material_alpha_override = MATERIAL_ALPHA_OVERRIDE_INITIAL;

int material_alpha_override_on = 0;

// last stage count recorded by a draw with a free stage. draws that use all
// stages leave the count stale, so a later draw can leave old textures bound
unsigned int material_stages_used;

void material_states_set(Material *material)
{
    VertexRun *run = material->run;
    vertex_shader_set_cached_inline(run->vertex_shader);
    D3DDevice_SetStreamSource(0, run->vertices, run->stride);
    render_state_set_cached_inline(D3DRS_LIGHTING, material->lit);
    render_state_set_cached_inline(D3DRS_FOGENABLE,
                                   material->fog && material_fog_allowed);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE,
                                   material->alpha_blend);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 0);
    render_state_set_cached_inline(D3DRS_CULLMODE, material->cull_mode);
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, material->vertex_blend);
    render_state_set_cached_inline(D3DRS_SRCBLEND, material->src_blend);
    render_state_set_cached_inline(D3DRS_DESTBLEND, material->dest_blend);
    render_state_set_cached_inline(D3DRS_STENCILENABLE,
                                   material->stencil_enable);
    render_state_set_cached_inline(D3DRS_STENCILREF, material->stencil_ref);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, material->z_write);
    MeshLighting *lighting = material_lighting(material);
    if (lighting) {
        material_set_cached(&lighting->material);
        render_state_set_cached_inline(D3DRS_SPECULARENABLE,
                                       lighting->specular);
        render_state_set_cached_inline(D3DRS_DIFFUSEMATERIALSOURCE,
                                       lighting->diffuse_source);
        render_state_set_cached_inline(D3DRS_AMBIENTMATERIALSOURCE,
                                       lighting->ambient_source);
    }
}

void texture_stage_states_set(unsigned int stage,
                              const TextureStage *texture_stage)
{
    texture_set_cached(stage, texture_stage->texture);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                          texture_stage->color_op);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG0,
                                          texture_stage->color_args[0]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG1,
                                          texture_stage->color_args[1]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG2,
                                          texture_stage->color_args[2]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                          texture_stage->alpha_op);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG0,
                                          texture_stage->alpha_args[0]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG1,
                                          texture_stage->alpha_args[1]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG2,
                                          texture_stage->alpha_args[2]);
    texture_stage_state_set_cached_inline(stage, D3DTSS_MAGFILTER,
                                          D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_MINFILTER,
                                          D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_MIPFILTER,
                                          D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_MIPMAPLODBIAS,
                                          texture_stage->lod_bias);
    texture_stage_state_set_cached_inline(stage, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          texture_stage->transform_flags);
    texture_stage_state_set_cached_inline(stage, D3DTSS_TEXCOORDINDEX,
                                          texture_stage->texcoord_index);
    if (texture_stage->texcoord_index) {
        transform_set_cached(D3DTS_TEXTURE0 + stage, &texture_stage_matrix);
    }
}

static inline void material_hooks_run(Material *material,
                                      const MaterialHookFunction *table)
{
    for (const unsigned char *hook = material->hooks;
         *hook != MATERIAL_HOOKS_END; hook++) {
        if (table[*hook]) {
            table[*hook](material);
        }
    }
}

// how a material drawn at an alpha below 1 fades
enum DrawFade {
    DRAW_FADE_NONE,
    // replace a source factor of one with a grey blend colour
    DRAW_FADE_BLEND_COLOR,
    DRAW_FADE_DIFFUSE, // lit: by the diffuse alpha
    // unlit: by the texture factor's alpha, in one stage more
    DRAW_FADE_FACTOR_STAGE
};

void material_draw(Material *material, PassDrawStates *states, float alpha)
{
    DrawFade fade = DRAW_FADE_NONE;
    MeshLighting *lighting = 0;
    unsigned int stage = 0;
    float diffuse_alpha;
    if (alpha <= 0.0F) {
        return;
    }
    material_alpha = alpha;
    state_commands_apply_with(states->before, material);
    if (material_alpha_override_on) {
        alpha = material_alpha_override;
        material_alpha_override_on = 0;
    }
    if (alpha < 1.0F) {
        if (material->src_blend != D3DBLEND_SRCALPHA) {
            fade = DRAW_FADE_BLEND_COLOR;
        } else {
            lighting = material_lighting(material);
            if (lighting) {
                diffuse_alpha = lighting->material.Diffuse.a;
                lighting->material.Diffuse.a *= alpha;
                fade = DRAW_FADE_DIFFUSE;
            } else {
                fade = DRAW_FADE_FACTOR_STAGE;
            }
        }
    }
    material_states_set(material);
    TextureStage *texture_stage = material_stage_inline(material, 0);
    for (; stage < material->stage_count; stage++, texture_stage++) {
        texture_stage_states_set(stage, texture_stage);
    }
    if (fade == DRAW_FADE_BLEND_COLOR) {
        unsigned int grey = (unsigned int)FLOAT_WORD((alpha * 255.0F));
        grey = 0xff << 24 | grey << 16 | grey << 8 | grey;
        render_state_set_cached_inline(D3DRS_BLENDCOLOR, grey);
        if (material->src_blend == D3DBLEND_ONE) {
            render_state_set_cached_inline(D3DRS_SRCBLEND,
                                           D3DBLEND_CONSTANTCOLOR);
        }
    } else if (fade == DRAW_FADE_DIFFUSE) {
        lighting->material.Diffuse.a = diffuse_alpha;
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    }
    material_hooks_run(material, material_hooks_before);
    if (fade == DRAW_FADE_FACTOR_STAGE) {
        unsigned int factor =
            (unsigned int)FLOAT_WORD((alpha * 255.0F)) << 24 | 0xffffff;
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG2,
                                              D3DTA_CURRENT);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_SELECTARG2);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG1,
                                              D3DTA_TFACTOR);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG2,
                                              D3DTA_CURRENT);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_MODULATE);
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
        stage++;
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    }
    // turn off the stage after the last, and drop the textures left in it and
    // past it, as far as material_stages_used
    if (stage < D3DTSS_MAXSTAGES) {
        unsigned int used = material_stages_used;
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_set_cached(stage, 0);
        material_stages_used = stage;
        while (stage < used) {
            stage++;
            texture_set_cached(stage, 0);
        }
    }
    state_commands_apply_with(states->draw, material);
    if (material->shown) {
        material_strip_draw(material);
    }
    state_commands_apply_with(states->after, material);
    material_hooks_run(material, material_hooks_after);
    material_alpha = -1.0F;
}

void material_strip_draw(Material *material)
{
    if (material->draw == MATERIAL_DRAW_PUSH_BUFFER) {
        D3DDevice_RunPushBuffer(material->push_buffer, 0);
    } else if (material->draw == MATERIAL_DRAW_PUSH_BUFFER_INDICES) {
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->push_buffer, PUSH_BUFFER_INDICES_OFFSET,
                             material->index_bytes));
    } else {
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes));
    }
}
