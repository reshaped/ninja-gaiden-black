#include "model/mesh.h"
#include "render/state_cache.h"
#include "render/stencil.h"

int unread_955128;

void mesh_stencil_draw(Mesh *mesh, const Matrix *world, unsigned int alpha)
{
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, alpha << 24);
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_LESSEQUAL);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_INVERT);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, 0);
    mesh_draw(mesh, world, 0, 1.0F);
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_ZERO);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    mesh_draw(mesh, world, 0, 1.0F);
}

void stencil_masks_low_set(void)
{
    render_state_set_cached_inline(D3DRS_STENCILMASK, STENCIL_SHADOW_BITS);
    render_state_set_cached_inline(D3DRS_STENCILWRITEMASK, STENCIL_SHADOW_BITS);
}

void stencil_masks_reset(void)
{
    render_state_set_cached_inline(D3DRS_STENCILMASK, 0xffffffff);
    render_state_set_cached_inline(D3DRS_STENCILWRITEMASK, 0xffffffff);
}

void stencil_states_keep(void)
{
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    unread_955128 = -1;
}

void stencil_states_replace(void)
{
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILMASK, STENCIL_SHADOW_BITS);
    render_state_set_cached_inline(D3DRS_STENCILWRITEMASK, STENCIL_SHADOW_BITS);
}
