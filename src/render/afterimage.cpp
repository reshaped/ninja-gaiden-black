#include <d3d8.h>
#include "math/float.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/vertex.h"

void afterimage_states_set(float amount);

PassStates *pass_states_afterimage_queue(PassStates *list, float alpha)
{
    float amount;
    if (alpha > 0.5F) {
        amount = 0.7F;
    } else {
        amount = alpha * 2.0F;
    }
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return list;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return list;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(afterimage_states_set);
    // @hack type: read the float's raw bits through a cast
    command->second = *(int *)&amount;
    command->next = states->draw;
    states->draw = command;
    command++;
    state_command_count = command - state_commands;
    return list;
}

// a StateCommandCall, whose argument holds amount's bits
void afterimage_states_set(float amount)
{
    float level = amount * 255.0F;
    // @hack redundant: convert level separately for the blend and ambient
    // colours
    int blend_level = float_to_int(level);
    unsigned char ambient_level = (unsigned char)float_to_int(level);
    unsigned int ambient =
        D3DCOLOR_ARGB(0xff, ambient_level, ambient_level, 0xff);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_BLENDCOLOR,
                                   0xff << 24 | blend_level << 16 |
                                       blend_level << 8 | blend_level);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_CONSTANTCOLOR);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_AMBIENT, ambient);
    D3DDevice_LightEnable(0, 0);
    D3DDevice_LightEnable(1, 1);
    D3DDevice_LightEnable(2, 0);
    D3DDevice_LightEnable(3, 0);
    D3DDevice_LightEnable(4, 0);
    D3DDevice_LightEnable(5, 0);
    D3DDevice_LightEnable(6, 0);
    D3DDevice_LightEnable(7, 0);
}
