#include "effect/request.h"
#include "item/category.h"
#include "item/current.h"
#include "item/script/show.h"
#include "item/state.h"
#include "unit/unit.h"

void item_command_effect(ItemEffectCommand **at)
{
    ItemEffectCommand *command = *at;
    ItemState *state = item_current_state;
    Unit *unit;
    // @bug memory: UNIT_NONE indexes past units for a missing carrier or owner
    switch (command->target) {
    case ITEM_EFFECT_ON_UNIT:
        unit = item_current_unit;
        break;
    case ITEM_EFFECT_ON_CARRIER:
        unit = &units[item_current_unit->carrier];
        break;
    case ITEM_EFFECT_ON_OWNER:
        unit = &units[state->owner];
        break;
    default:
        unit = item_current_unit;
        break;
    }
    void *data = 0;
    short words[3];
    switch (command->data_from) {
    case ITEM_EFFECT_WORDS:
        words[0] = command->words[0];
        words[1] = command->words[1];
        words[2] = command->words[2];
        data = words;
        break;
    case ITEM_EFFECT_TARGET:
        if (state->target_kind == ITEM_TARGET_CHARACTER &&
            units[state->target_index].family == UNIT_CHARACTER) {
            data = &units[state->target_index];
        }
        break;
    }
    effect_request(command->request, unit, data, command->on);
    *at = command + 1;
}
