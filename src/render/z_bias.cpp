#include "render/pass_states.h"
#include "render/state_cache.h"

int z_bias_saved; // the bias that pass_states_z_bias_queue's draw replaces

void z_bias_restore(int *saved)
{
    render_state_set_cached_inline(D3DRS_ZBIAS, *saved);
}

PassStates *pass_states_z_bias_queue(PassStates *list, char bias)
{
    PassStates *entry = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (entry) {
        StateCommand *command = state_commands_take(3);
        if (command) {
            command->second = bias;
            command->kind = STATE_RENDER_STATE;
            command->stage = STATE_STAGE_NONE;
            command->first = D3DRS_ZBIAS;
            command->next = entry->draw;
            entry->draw = command;
            command++;
            command->kind = STATE_CALL;
            command->stage = STATE_STAGE_NONE;
            command->first = (StateWord)STATE_CALLBACK(z_bias_save);
            command->second = (StateWord)&z_bias_saved;
            command->next = entry->before;
            entry->before = command;
            command++;
            command->kind = STATE_CALL;
            command->stage = STATE_STAGE_NONE;
            command->first = (StateWord)STATE_CALLBACK(z_bias_restore);
            command->second = (StateWord)&z_bias_saved;
            command->next = entry->after;
            entry->after = command;
            return entry;
        }
        return list;
    }
    return list;
}
