// initialize the render state cache from Direct3D and apply presets

#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/state.h"
#include "render/graphics.h"
#include "render/state_cache.h"

struct BlendMode {
    unsigned int enable;
    unsigned int source; // a D3DBLEND_ factor
    unsigned int destination; // a D3DBLEND_ factor
};

// a stage's D3DTOP_ operations and their D3DTA_ arguments
struct Combiner {
    unsigned int color_op;
    unsigned int color_arg1;
    unsigned int color_arg2;
    unsigned int alpha_op;
    unsigned int alpha_arg1;
    unsigned int alpha_arg2;
};

BlendMode blend_modes[BLEND_MODES] = {
#include "render/state_presets/blend_modes.inc"
};

Combiner combiners[COMBINERS] = {
#include "render/state_presets/combiners.inc"
};

unsigned int blend_ops[BLEND_OPS] = {
#include "render/state_presets/blend_ops.inc"
};

D3DMATERIAL8 white_material;

void state_cache_read(StateCache *cache)
{
    for (int state = 0; state < D3DRS_MAX; state++) {
        cache->render_states[state] = D3D__RenderState[state];
    }
    for (int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        for (int state = 0; state < D3DTSS_MAX; state++) {
            cache->texture_stage_states[stage][state] =
                D3D__TextureState[stage][state];
        }
    }
    cache->pixel_shader = D3D__pDevice->pixel_shader;
    cache->vertex_shader = D3D__pDevice->vertex_shader_handle;
    for (int i = 0; i < D3DTS_MAX; i++) {
        cache->transforms[i] = 0;
    }
}

void render_states_default(void)
{
    render_state_set_cached_inline(D3DRS_MULTISAMPLEANTIALIAS, 0);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 1);
    render_state_set_cached_inline(D3DRS_AMBIENT, 0xff202020);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 0);
    render_state_set_cached_inline(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_DITHERENABLE, 1);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 0);
    render_state_set_cached(D3DRS_NORMALIZENORMALS, 0);
    render_state_set_cached(D3DRS_LOCALVIEWER, 0);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
}

int material_set_cached(const D3DMATERIAL8 *material)
{
    int same = 1;
    if (state_cache.material.Power != material->Power) {
        same = 0;
    } else {
        const float *kept_row = state_cache.material.colors[0];
        const float *given_row = material->colors[0];
        for (int i = 0; i < 4; i++, kept_row += 4, given_row += 4) {
            const float *kept = kept_row;
            const float *given = given_row;
            for (int j = 0; j < 4; j++, kept++, given++) {
                if (*kept != *given) {
                    same = 0;
                    break;
                }
            }
        }
    }
    if (same != 1) {
        state_cache.material = *material;
        D3D__pDevice->materials[0] = *material;
        D3D__DirtyFlags |= DIRTY_LIGHTING | DIRTY_LIGHT_COLORS;
    }
    return 0;
}

void blend_mode_set(int mode)
{
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE,
                                   blend_modes[mode].enable);
    render_state_set_cached_inline(D3DRS_SRCBLEND, blend_modes[mode].source);
    render_state_set_cached_inline(D3DRS_DESTBLEND,
                                   blend_modes[mode].destination);
}

void blend_op_set(int op)
{
    render_state_set_cached_inline(D3DRS_BLENDOP, blend_ops[op]);
}

void texture_stage_combiner_set(int stage, int combiner)
{
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                          combiners[combiner].color_op);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG1,
                                          combiners[combiner].color_arg1);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG2,
                                          combiners[combiner].color_arg2);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                          combiners[combiner].alpha_op);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG1,
                                          combiners[combiner].alpha_arg1);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG2,
                                          combiners[combiner].alpha_arg2);
}
