#include "render/pass_states.h"

unsigned int pass_states_count = 0;

unsigned int state_command_count = 0;

StateCommand state_commands[STATE_COMMANDS];

PassStates pass_states_pool[PASS_STATES];

PassStates *pass_states_find_or_add(PassStates **list, int key)
{
    PassStates *previous = 0;
    PassStates *entry;
    for (entry = *list; entry; entry = entry->next) {
        if (entry->key >= key) {
            if (entry->key <= key) {
                return entry;
            }
            break;
        }
        previous = entry;
    }
    // @bug logic: incrementing before the limit check wastes the last
    // PassStates slot
    PassStates *added = &pass_states_pool[pass_states_count++];
    if (pass_states_count >= PASS_STATES) {
        return 0;
    }
    if (previous) {
        previous->next = added;
    } else {
        *list = added;
    }
    added->key = key;
    added->after = 0;
    added->draw = 0;
    added->before = 0;
    added->next = entry;
    return added;
}

StateCommand *state_commands_take(int count)
{
    StateCommand *first = &state_commands[state_command_count];
    // @bug logic: incrementing before the limit check wastes the last command
    // slot
    state_command_count += count;
    if (state_command_count >= STATE_COMMANDS) {
        return 0;
    }
    for (int i = 0; i < count; i++) {
        first[i].next = 0;
    }
    return first;
}
