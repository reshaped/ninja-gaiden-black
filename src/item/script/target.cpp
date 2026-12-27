#include "collision/mesh.h"
#include "contact/contact.h"
#include "item/current.h"
#include "item/script/contact.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/unit.h"
#include "unit/unit.h"

int item_command_target_contact(ItemTargetContactCommand **at)
{
    ItemTargetContactCommand *command = *at;
    ItemState *state = item_current_state;
    if (!state->move_requested) {
        switch (command->target_kind) {
        case ITEM_TARGET_CHARACTER: {
            UnitContacts *contacts = &item_current_unit->contacts[0];
            for (int i = 0; i < CONTACT_PAIRS; i++) {
                if (item_contact_is_target(contacts, i,
                                           ITEM_TARGET_CHARACTER)) {
                    item_unit_request(item_current_index, command->move);
                    state->target_kind = ITEM_TARGET_CHARACTER;
                    state->target_index = contacts->pairs[i].other;
                    break;
                }
            }
            break;
        }
        case ITEM_TARGET_STAGE_POINT: {
            Unit *unit = item_current_unit;
            UnitContacts *contacts = &unit->contacts[0];
            for (int i = 0; i < CONTACT_POINTS; i++) {
                if (item_contact_is_target(contacts, i,
                                           ITEM_TARGET_STAGE_POINT)) {
                    unit->positions[0] = contacts->points[i].point;
                    item_unit_request(item_current_index, command->move);
                    state->target_kind = ITEM_TARGET_STAGE_POINT;
                    state->target_surface =
                        SURFACE_MESH_KIND_OF(contacts->points[i].surface);
                    state->target_index = i;
                    break;
                }
            }
            break;
        }
        }
    }
    *at = command + 1;
    return 1;
}
