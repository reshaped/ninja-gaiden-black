#include "character/touch.h"
#include "contact/contact.h"
#include "item/current.h"
#include "item/script/contact.h"
#include "item/script/flow.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/vector.h"
#include "unit/unit.h"

// set *found if any of the first count contacts has the requested target kind
static inline void contacts_mark_target(UnitContacts *contacts, int kind,
                                        int count, int *found)
{
    for (int i = 0; i < count; i++) {
        if (item_contact_is_target(contacts, i, kind)) {
            *found |= 1;
            return;
        }
    }
}

int item_command_test_distance(ItemDistanceTestCommand **at)
{
    ItemDistanceTestCommand *command = *at;
    if (!item_current_state->move_requested) {
        float distance = vector_distance(&item_current_state->origin,
                                         &item_current_unit->positions[0]);
        switch (command->compare) {
        case ITEM_DISTANCE_NEARER:
            if (distance < command->length) {
                item_unit_request(item_current_index, command->move);
            }
            break;
        case ITEM_DISTANCE_FARTHER:
            if (distance > command->length) {
                item_unit_request(item_current_index, command->move);
            }
            break;
        }
    }
    *at = command + 1;
    return 1;
}

int item_command_test_steps(ItemStepTestCommand **at)
{
    ItemStepTestCommand *command = *at;
    if (!item_current_state->move_requested) {
        if (command->count == 0) {
            item_unit_request(item_current_index, command->move);
        } else {
            switch (command->compare) {
            case ITEM_STEPS_FEWER:
                if (command->count > item_current_state->move_steps) {
                    item_unit_request(item_current_index, command->move);
                }
                break;
            case ITEM_STEPS_REACHED:
                if (command->count <= item_current_state->move_steps) {
                    item_unit_request(item_current_index, command->move);
                }
                break;
            }
        }
    }
    *at = command + 1;
    return 1;
}

int item_command_test_owner_touch(ItemOwnerTouchTestCommand **at)
{
    ItemOwnerTouchTestCommand *command = *at;
    if (!item_current_state->move_requested) {
        if (unit_touched_is_struck(item_current_state->owner) == 1) {
            if (command->untouched == 0) {
                item_unit_request(item_current_index, command->move);
            }
        } else if (command->untouched == 1) {
            item_unit_request(item_current_index, command->move);
        }
    }
    *at = command + 1;
    return 1;
}

void item_command_deflect(ItemDeflectCommand **at)
{
    ItemDeflectCommand *command = *at;
    if (item_current_state->move_requested) {
        switch (command->mode) {
        case ITEM_DEFLECT_OFF_TARGET:
            if (item_current_state->target_kind == ITEM_TARGET_STAGE_POINT ||
                item_current_state->target_kind == ITEM_TARGET_UNIT_POINT) {
                // @bug logic: an unsigned target_index is never -1, so the test
                // always passes
                if (item_current_state->target_index != -1) {
                    // @bug memory: ITEM_TARGET_UNIT_POINT stores a unit index
                    // in target_index. item_unit_deflect uses it as a pair
                    // index. values at or above CONTACT_PAIRS read past the
                    // array
                    item_unit_deflect(item_current_state->target_index,
                                      item_current_state->target_kind);
                }
            }
            break;
        }
    }
    *at = command + 1;
}

void item_command_loop_start(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    item_current_state->loop_count = command->value;
    item_current_state->loop_start = (unsigned short *)(command + 1);
    *at = command + 1;
}

void item_command_loop_end(ItemLoopEndCommand **at)
{
    ItemLoopEndCommand *command = *at;
    ItemState *state = item_current_state;
    // @hack spelling: gotos to one shared end in place of a return at each
    // exit, and the unsigned count is tested <= 0, which for it means == 0
    if (!state->loop_start) {
        goto next;
    }
    if (state->loop_count == ITEM_LOOP_LEAVE) {
        goto next;
    }
    if (state->loop_count != ITEM_LOOP_FOREVER && command->counted == 1) {
        if (state->loop_count > 0) {
            state->loop_count--;
        }
        if (state->loop_count <= 0) {
            goto next;
        }
    }
    *at = (ItemLoopEndCommand *)state->loop_start;
    return;
next:
    *at = command + 1;
}

void item_command_loop_break(ItemLoopBreakCommand **at)
{
    ItemLoopBreakCommand *command = *at;
    switch (command->mode) {
    case ITEM_BREAK_NOW:
        item_current_state->loop_count = ITEM_LOOP_LEAVE;
        break;
    case ITEM_BREAK_FAR: {
        float reach = command->distance * 0.01F;
        if (vector_distance(&item_current_state->target,
                            &item_current_unit->positions[0]) >= reach) {
            item_current_state->loop_count = ITEM_LOOP_LEAVE;
        }
        break;
    }
    case ITEM_BREAK_NEAR: {
        float reach = command->distance * 0.01F;
        if (vector_distance(&item_current_state->target,
                            &item_current_unit->positions[0]) <= reach) {
            item_current_state->loop_count = ITEM_LOOP_LEAVE;
        }
        break;
    }
    case ITEM_BREAK_CONTACTS: {
        Unit *unit = item_current_unit;
        int found = 0;
        if (command->stage_points) {
            contacts_mark_target(&unit->contacts[0], ITEM_TARGET_STAGE_POINT,
                                 CONTACT_POINTS, &found);
        }
        if (command->unit_points) {
            contacts_mark_target(&unit->contacts[0], ITEM_TARGET_UNIT_POINT,
                                 CONTACT_POINTS, &found);
        }
        if (command->characters) {
            contacts_mark_target(&unit->contacts[0], ITEM_TARGET_CHARACTER,
                                 CONTACT_PAIRS, &found);
        }
        if (command->items) {
            contacts_mark_target(&unit->contacts[0], ITEM_TARGET_ITEM,
                                 CONTACT_PAIRS, &found);
        }
        if (found) {
            item_current_state->loop_count = ITEM_LOOP_LEAVE;
        }
        break;
    }
    }
    *at = command + 1;
}
