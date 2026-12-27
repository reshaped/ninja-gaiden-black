#include "model/material.h"
#include "render/reflector.h"
#include "render/state_cache.h"
#include "render/vertex.h"

void reflector_wire_states_set(Reflector *reflector, Material *material)
{
    unsigned int color = material->draw != MATERIAL_DRAW_PUSH_BUFFER
                             ? D3DCOLOR_ARGB(0xff, 0xff, 0, 0)
                             : D3DCOLOR_ARGB(0xff, 0xff, 0xff, 0xff);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
}

void fill_solid_set(void)
{
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
}
