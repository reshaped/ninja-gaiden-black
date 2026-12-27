#include "character/current.h"
#include "character/hand.h"
#include "character/state.h"
#include "item/hand.h"

void current_items_from_blow(void)
{
    current_state->items = current_state->blow.items;
}

void current_items_put(void)
{
    CharacterState *state = current_state;
    for (int i = 0; i < state->items.count; i++) {
        character_hand_set_numbered(state->items.items[i],
                                    state->items.numbers[i], current_index, i);
    }
}
