#include "render/state_cache.h"

StateCache state_cache;

int render_state_set_cached(int state, unsigned int value)
{
    if (value != state_cache.render_states[state]) {
        state_cache.render_states[state] = value;
        return D3DDevice::SetRenderState((D3DRENDERSTATETYPE)state, value);
    }
    return 0;
}

int texture_stage_state_set_cached(unsigned int stage, int state,
                                   unsigned int value)
{
    if (value == state_cache.texture_stage_states[stage][state]) {
        return 0;
    }
    state_cache.texture_stage_states[stage][state] = value;
    return D3DDevice::SetTextureStageState(
        stage, (D3DTEXTURESTAGESTATETYPE)state, value);
}
