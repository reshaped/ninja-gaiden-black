#include "math/float.h"
#include "render/mesh_pass.h"
#include "render/state_cache.h"

#define BUMP_MAP_STAGE 1
#define BUMPED_STAGE 2 // its texture coordinates are moved by the map

void material_wireframe_begin(Material *material)
{
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 1);
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
}

void material_wireframe_end(Material *material)
{
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 0);
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
}

void material_subtract_begin(Material *material)
{
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
}

void material_subtract_end(Material *material)
{
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
}

void material_far_depth_begin(Material *material)
{
}

void material_far_depth_end(Material *material)
{
}

void material_bump_begin(Material *material)
{
    texture_stage_state_set_cached_inline(BUMP_MAP_STAGE, D3DTSS_COLORSIGN,
                                          D3DTSIGN_RSIGNED | D3DTSIGN_GSIGNED |
                                              D3DTSIGN_BSIGNED);
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.5F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT01,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT10,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.5F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVLSCALE,
                                          float_bits(4.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVLOFFSET,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_MIPMAPLODBIAS,
                                          float_bits(4.0F));
    pixel_shader_set_cached(bump_pixel_shader);
}

// the bumped stage's D3DTSS_MIPMAPLODBIAS stays at 4
void material_bump_end(Material *material)
{
    pixel_shader_set_cached(0);
    texture_stage_state_set_cached_inline(BUMP_MAP_STAGE, D3DTSS_COLORSIGN, 0);
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(BUMPED_STAGE, D3DTSS_BUMPENVLSCALE,
                                          float_bits(0.0F));
}
