#include "character/info.h"
#include "item/aim.h"
#include "item/carried.h"
#include "item/category.h"
#include "item/file.h"
#include "item/placement.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "unit/unit.h"

void item_unit_find_hang(Unit *unit, Vector *position, unsigned short move,
                         Matrix *matrix, unsigned char *part,
                         unsigned char index);

void item_unit_rehang(unsigned char index, unsigned short move)
{
    if (index >= UNITS) {
        return;
    }
    Unit *unit = &units[index];
    if (unit->family != UNIT_ITEM) {
        return;
    }
    ItemPlacement placement;
    Vector position;
    __declspec(align(16)) Matrix matrix;
    unsigned char part = 0;
    // @bug uninitialized: if item_unit_find_hang fails, the attachment uses an
    // uninitialized position and matrix
    position.x = placement.position_floats[0];
    position.y = placement.position_floats[1];
    position.z = placement.position_floats[2];
    matrix_copy_inline(&matrix, &placement.matrix);
    item_unit_find_hang(unit, &position, move, &matrix, &part, index);
    placement.unit = index;
    placement.hang_carrier = unit->carrier;
    placement.hang_part = part;
    placement.position_floats[0] = position.x;
    placement.position_floats[1] = position.y;
    placement.position_floats[2] = position.z;
    matrix_copy_inline(&placement.matrix, &matrix);
    item_unit_hang_at(&placement);
}

int item_move_get(ItemMove *out, unsigned char category, unsigned short move)
{
    ItemMove *entry = &item_category_moves_inline(category)[move];
    // @bug memory: indexing entry before the null check lets a missing move
    // table pass the check for any move except ITEM_MOVE_GONE
    if (!entry) {
        return 0;
    }
    *out = *entry;
    return 1;
}

// find the attachment pose and part for item_unit_rehang. move 0 selects the
// current move. hang_kept and ITEM_CARRIER_ANY use the saved pose and set both
// carrier and owner to hang_carrier
//
// leave the outputs unchanged on failure. if an attachment table exists but has
// no match, request ITEM_MOVE_GONE
void item_unit_find_hang(Unit *unit, Vector *position, unsigned short move,
                         Matrix *matrix, unsigned char *part,
                         unsigned char index)
{
    if (unit->kind >= ITEM_NONE) {
        return;
    }
    unsigned short hang_move = !move ? unit->move : move;
    bool kept = true;
    if (!item_states[unit->record].hang_kept) {
        ItemAttachment *attachment = item_attachments(unit->kind);
        if (!attachment) {
            return;
        }
        // @bug memory: a carrier of UNIT_NONE is read past the units. a unit
        // that item_unit_attach hangs may have none
        if (!item_attachment_find(&attachment, hang_move, unit->carrier)) {
            kept = false;
        } else if (attachment->carrier_family == ITEM_CARRIER_ANY) {
            // @hack redundant: the found attachment's move tested, which
            // item_attachment_find never leaves 0
            if (!attachment->move) {
                kept = false;
            } else {
                kept = true;
            }
        } else {
            *part = attachment->part;
            point_set(position, attachment->position[0],
                      attachment->position[1], attachment->position[2]);
            // @hack redundant: a fourth angle that nothing reads, with all four
            // aligned to 16, instead of three ints
            __declspec(align(16)) int angles[4];
            angles[0] =
                angle_from_degrees_by_reciprocal(attachment->degrees[0]);
            angles[1] =
                angle_from_degrees_by_reciprocal(attachment->degrees[1]);
            angles[2] =
                angle_from_degrees_by_reciprocal(attachment->degrees[2]);
            angles[3] = 0;
            matrix_from_angles(matrix, angles);
            return;
        }
    }
    if (kept) {
        unsigned char record = unit->record;
        *part = item_states[record].hang_part;
        point_set(position, item_states[record].hang_position[0],
                  item_states[record].hang_position[1],
                  item_states[record].hang_position[2]);
        // @hack redundant: a fourth angle that nothing reads, with all four
        // aligned to 16, instead of three ints
        __declspec(align(16)) int angles[4];
        angles[0] = angle_from_degrees_by_reciprocal(
            item_states[record].hang_degrees[0]);
        angles[1] = angle_from_degrees_by_reciprocal(
            item_states[record].hang_degrees[1]);
        angles[2] = angle_from_degrees_by_reciprocal(
            item_states[record].hang_degrees[2]);
        angles[3] = 0;
        matrix_from_angles(matrix, angles);
        unit->carrier = item_states[record].hang_carrier;
        item_states[record].owner = item_states[record].hang_carrier;
        return;
    }
    item_unit_request(index, ITEM_MOVE_GONE);
}

void item_unit_request(unsigned char index, unsigned short move)
{
    ItemState *state = &item_states[units[index].record];
    if (state->move_requested) {
        return;
    }
    // @hack link: putting ITEM_MOVE_GONE first in ITEM_MOVE_GONE != move keeps
    // this function inline in item_unit_find_hang, item_unit_check_carrier,
    // item_script_run and item_command_targets_from_owner
    if (ITEM_MOVE_GONE != move || units[index].carrier != 0 ||
        units[index].kind != character_infos[units[0].record].slot_items[0]) {
        state->move_requested = 1;
        state->next_move = move;
    }
}

void item_state_take_character_move(ItemState *state, int index)
{
    unsigned char unit = index;
    while (unit != UNIT_NONE) {
        // @bug memory: units is read past its end before unit is tested
        if (units[unit].family == UNIT_CHARACTER) {
            if (unit < UNITS) {
                state->character_move = units[unit].move;
            }
            return;
        }
        unit = units[unit].carrier;
    }
}

void item_unit_follow_carrier(unsigned char index)
{
    Unit *unit = &units[index];
    if (item_states[unit->record].phase == ITEM_PHASE_RUNNING &&
        unit->carrier != UNIT_NONE) {
        ItemState *state = &item_states[unit->record];
        item_unit_place_on_carrier(&units[unit->carrier], unit, state);
        // @hack redundant: a store of the record that nothing reads
        volatile int record = unit->record;
        item_state_pose_keep(unit, state);
    }
}

int item_unit_owner_holds(unsigned char owner, unsigned short item)
{
    for (int i = 0; i < ITEM_RECORDS; i++) {
        ItemState *state = &item_states[i];
        if (!state->in_use || owner != state->owner) {
            continue;
        }
        int unit = item_unit_for_record(i);
        if (unit >= UNITS || item != units[unit].kind) {
            continue;
        }
        ItemMove entry;
        // @bug uninitialized: a category without moves leaves entry unset for
        // ITEM_MOVE_GONE, and holding is read
        item_move_get(&entry, state->category, units[unit].move);
        if (entry.holding) {
            return 1;
        }
    }
    return 0;
}

int unit_item_held_at(unsigned char unit, unsigned short part)
{
    int result = ITEM_NONE;
    for (int i = 0; i < ITEM_RECORDS; i++) {
        ItemState *state = &item_states[i];
        if (!state->in_use || unit != state->owner) {
            continue;
        }
        int item_unit = item_unit_for_record(i);
        if (item_unit >= UNITS) {
            continue;
        }
        ItemMove entry;
        // @bug uninitialized: as in item_unit_owner_holds
        item_move_get(&entry, state->category, units[item_unit].move);
        if (!entry.holding) {
            continue;
        }
        int item = units[item_unit].kind;
        // @bug memory: an item without attachments is read through null
        for (ItemAttachment *attachment = item_attachments(item);
             attachment->move; attachment++) {
            if (attachment->carrier_family == units[unit].family &&
                attachment->carrier_kind == units[unit].kind &&
                attachment->part == (unsigned char)part) {
                result = item;
                break;
            }
        }
        if (result != ITEM_NONE) {
            break;
        }
    }
    return result;
}

int units_on_carrier(unsigned char carrier, unsigned char *out)
{
    int count = 0;
    for (int i = 0; i < UNITS; i++) {
        if (carrier == units[i].carrier) {
            *out++ = i;
            count++;
        }
    }
    return count;
}

int item_unit_first_owner(unsigned char index)
{
    return item_states[units[index].record].first_owner;
}

Unit *item_unit_carrier_or_owner(Unit *unit)
{
    if (unit == 0) {
        return 0;
    }
    if (unit->family != UNIT_ITEM) {
        return 0;
    }
    if (unit->carrier == UNIT_NONE) {
        unsigned char index = unit - units;
        unsigned char owner = item_states[units[index].record].first_owner;
        if (owner >= UNITS) {
            return 0;
        }
        return &units[owner];
    } else {
        return &units[unit->carrier];
    }
}

int character_carries(unsigned char index, unsigned short item)
{
    int result = 0;
    if (units[index].family == UNIT_CHARACTER) {
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (item == character_infos[units[index].record].slot_items[i]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}
