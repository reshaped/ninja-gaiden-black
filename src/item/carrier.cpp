#include "item/category.h"
#include "item/current.h"
#include "item/file.h"
#include "item/hand.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void item_state_pose_keep(Unit *unit, ItemState *state)
{
    if (unit->carrier != UNIT_NONE) {
        matrix_push(&state->carrier_matrix);
        matrix_invert_rigid();
        matrix_translate(unit->position);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        matrix_current_get(&state->pose);
        matrix_pop(1);
    }
    matrix_orthonormalize(&state->pose);
}

void item_unit_place_on_carrier(Unit *carrier, Unit *unit, ItemState *state)
{
    matrix_stack_push();
    matrix_load_at(&carrier->matrices[0], carrier->position);
    unsigned char part = unit->carrier_part;
    // @hack redundant: part tested against ITEM_CARRIER_PART_NONE, which no
    // part_count exceeds
    if (part != ITEM_CARRIER_PART_NONE) {
        if (carrier->family == UNIT_CHARACTER && carrier->part_count > part) {
            matrix_product(&matrix_current,
                           &carrier->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
        } else if (carrier->family == UNIT_OBJECT &&
                   carrier->part_count > part) {
            matrix_product(&matrix_current,
                           &carrier->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
        }
    }
    matrix_current_get(&state->carrier_matrix);
    matrix_product(&matrix_current, &state->pose, &matrix_current);
    unit->position[0] = matrix_current._41;
    unit->position[1] = matrix_current._42;
    unit->position[2] = matrix_current._43;
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

int item_unit_for_record(int record)
{
    int i;
    for (i = 0; i < UNITS; i++) {
        if (record == units[i].record && units[i].family == UNIT_ITEM) {
            break;
        }
    }
    return i;
}

int item_attachment_find(ItemAttachment **cursor, unsigned short move,
                         unsigned short carrier)
{
    int found = 0;
    ItemAttachment *attachment = *cursor;
    if (attachment) {
        for (; attachment->move; attachment++) {
            if (attachment->move == (unsigned char)move &&
                (attachment->carrier_family == ITEM_CARRIER_ANY ||
                 (attachment->carrier_family == units[carrier].family &&
                  attachment->carrier_kind == units[carrier].kind))) {
                found = 1;
                break;
            }
        }
    }
    *cursor = attachment;
    return found;
}

void item_unit_finish(Unit *unit)
{
    if (unit->family != UNIT_ITEM) {
        return;
    }
    item_current_index = unit - units;
    Unit *current = &units[item_current_index];
    item_unit_make_current(current);
    item_current_state->move_requested = 1;
    item_current_state->next_move = ITEM_MOVE_GONE;
    item_unit_take_request();
    // @hack redundant: item_unit_take_request just applied ITEM_MOVE_GONE
    if (current->move == ITEM_MOVE_GONE) {
        item_unit_run_effects();
        item_unit_remove(item_current_unit);
    }
}

void item_units_take_requests(void)
{
    for (item_current_index = 0; item_current_index < UNITS;
         item_current_index++) {
        if (units[item_current_index].family != UNIT_ITEM) {
            continue;
        }
        Unit *unit = &units[item_current_index];
        item_unit_make_current(unit);
        item_unit_take_request();
        if (unit->move == ITEM_MOVE_GONE) {
            item_unit_run_effects();
            item_unit_remove(item_current_unit);
        }
    }
}

void character_hand_reset(Unit *unit)
{
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    character_hand_empty(&character_hands[unit->record]);
}

void item_unit_check_carrier(int index)
{
    Unit *unit = &units[index];
    unsigned char carrier = unit->carrier;
    unsigned char part = unit->carrier_part;
    if (carrier == UNIT_NONE) {
        return;
    }
    unsigned char family = units[carrier].family;
    if (family == UNIT_NO_FAMILY) {
        unsigned char *carrierless = item_carrierless_moves(unit->kind);
        if (!carrierless) {
            item_unit_request(index, ITEM_MOVE_GONE);
            return;
        }
        if (carrierless[unit->move]) {
            return;
        }
    } else {
        // a newer carrier reused the previous carrier's unit index
        if (units[carrier].fresh && !unit->fresh) {
            unsigned short item = unit->kind;
            if (item == ITEM_ARW01 || item == ITEM_ARW02 ||
                item == ITEM_ARW03 || item == ITEM_E_ARW03 ||
                item == ITEM_EX_SYURI || item == ITEM_E_EX_SYU) {
                unsigned char *carrierless = item_carrierless_moves(item);
                if (!carrierless || !carrierless[unit->move]) {
                    item_unit_request(index, ITEM_MOVE_GONE);
                    return;
                }
            }
        }
        if (family != UNIT_CHARACTER) {
            return;
        }
        ItemMove *moves =
            item_category_moves(item_states[unit->record].category);
        if (!moves || unit->kind == ITEM_HAND) {
            return;
        }
        if (!moves[unit->move].hangs || part == ITEM_CARRIER_PART_NONE) {
            return;
        }
        // @bug memory: a part of UNIT_PARTS or more is read past the array
        // before it is tested
        if (units[carrier].part_used[part]) {
            if (part >= UNIT_PARTS) {
                return;
            }
            if (units[carrier].part_nodes[part]->shown) {
                return;
            }
        }
    }
    item_unit_request(index, ITEM_MOVE_GONE);
}
