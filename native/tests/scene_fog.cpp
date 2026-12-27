#include <cassert>
#include <d3d8.h>
#include "d3d8/state.h"
#include "math/float.h"
#include "render/state_cache.h"

// Deferred fog state for the snapshot's return to an empty map.
static_assert(D3DRS_SIMPLE_MAX == D3DRS_FOGENABLE);
const unsigned int
    D3DDIRTYFROMRENDERSTATE[D3DRS_DEFERRED_MAX - D3DRS_SIMPLE_MAX] = {
        DIRTY_FOG, DIRTY_FOG, DIRTY_FOG, DIRTY_FOG, DIRTY_FOG};
unsigned int D3D__RenderState[D3DRS_MAX];
unsigned int D3D__DirtyFlags;
static int colors;

void D3DDevice_SetRenderState_FogColor(unsigned int value)
{
    ++colors;
    D3D__RenderState[D3DRS_FOGCOLOR] = value;
}

void expect_fog_reset()
{
    D3D__DirtyFlags = colors = 0;
    for (int i = 0; i < D3DRS_MAX; ++i) {
        state_cache.render_states[i] = D3D__RenderState[i] = ~0U;
    }
}

void check_fog_reset()
{
    assert(colors == 1 && D3D__DirtyFlags == DIRTY_FOG);
    for (int i = 0; i < D3DRS_MAX; ++i) {
        auto value = D3D__RenderState[i];
        assert(value == state_cache.render_states[i]);
        switch (i) {
        case D3DRS_FOGCOLOR:
            assert((value & 0xffffff) == 0);
            break;
        case D3DRS_FOGTABLEMODE:
            assert(value == D3DFOG_LINEAR);
            break;
        case D3DRS_FOGEND:
            assert(value == float_bits(100.0F));
            break;
        case D3DRS_FOGSTART:
        case D3DRS_FOGDENSITY:
            assert(!value);
            break;
        default:
            assert(value == ~0U);
        }
    }
}
