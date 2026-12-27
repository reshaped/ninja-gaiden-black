#include <string.h>
#include "character/info.h"
#include "contact/contact.h"
#include "file/loaded.h"
#include "item/current.h"
#include "item/file.h"
#include "item/info.h"
#include "item/script/contact.h"
#include "item/script/flow.h"
#include "item/script/hang.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/object.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void item_command_list_hits(ItemHitListCommand **at)
{
    UnitContacts *contacts = item_current_unit->contacts;
    ItemHitListCommand *command = *at;
    if (command->mode == ITEM_HITS_CLEAR) {
        ItemState *state = item_current_state;
        state->hit_count = 0;
        memset(state->hits, UNITS, sizeof(state->hits));
    } else if (command->most > item_current_state->hit_count) {
        int mode = command->mode;
        if (mode > ITEM_HITS_CLEAR && mode <= ITEM_HITS_FIRST) {
            // @bug memory: incrementing contacts with i reads
            // contacts[i].pairs[i]. indices of 3 or more run past the three
            // history entries
            for (int i = 0; i < CONTACT_PAIRS; i++, contacts++) {
                if (contacts->pairs[i].used != 1) {
                    continue;
                }
                unsigned char other = contacts->pairs[i].other;
                if (units[other].family != UNIT_CHARACTER) {
                    continue;
                }
                if (character_infos[units[other].record].side ==
                    item_current_info->side) {
                    continue;
                }
                for (int j = 0; j < ITEM_HITS; j++) {
                    if (command->mode != ITEM_HITS_FIRST) {
                        unsigned char hit = item_current_state->hits[j];
                        if (other == hit) {
                            break;
                        }
                        if (hit != UNITS) {
                            continue;
                        }
                    }
                    item_current_state->hits[j] = other;
                    item_current_state->hit_count++;
                    ItemWordPair *counts =
                        item_count_words(item_current_unit->kind);
                    if (counts) {
                        // @bug memory: hit_count can index past the end marker
                        // in the item's count table
                        item_current_info->damage =
                            counts[item_current_state->hit_count].first;
                    }
                    break;
                }
            }
        }
    }
    *at = command + 1;
}

void item_command_set_damage(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    int id = item_current_unit->kind;
    ItemParameters *parameters = item_file_parameters(item_file(id));
    Item *item = 0;
    if (item_count > id) {
        int *offsets = (int *)loaded_files[LOADED_ITEM_TABLE].data;
        if (offsets[id]) {
            item = (Item *)((char *)offsets + offsets[id]);
        }
    }
    unsigned short damage;
    // @bug memory: an item with no entry or parameters is read through null
    if (item->flags & ITEM_DAMAGE_BY_MOVE) {
        damage = item_move_words(id)[item_current_unit->move].first;
    } else {
        damage = parameters->damage;
    }
    ItemWordPair *counts = item_count_words(id);
    ItemState *state = item_current_state;
    if (counts) {
        unsigned char last = 0;
        while (counts[last].first != ITEM_END_WORD ||
               counts[last].second != ITEM_END_WORD) {
            last++;
        }
        if (last > 0) {
            last--;
        }
        if (last < state->hit_count) {
            state->hit_count = last;
        } else if (last > state->hit_count) {
            UnitContacts *contacts = &item_current_unit->contacts[0];
            for (int i = 0; i < CONTACT_PAIRS; i++) {
                if (contacts->pairs[i].used != 1) {
                    continue;
                }
                unsigned char other = contacts->pairs[i].other;
                if (units[other].family != UNIT_CHARACTER) {
                    continue;
                }
                if (character_infos[units[other].record].side ==
                    item_current_info->side) {
                    continue;
                }
                for (unsigned short j = 0; j < ITEM_HITS; j++) {
                    unsigned char hit = state->hits[j];
                    if (other == hit) {
                        break;
                    }
                    if (hit == UNITS) {
                        state->hits[j] = other;
                        state->hit_count++;
                        break;
                    }
                }
            }
        }
        // @bug memory: the loop above may take hit_count past last. the pair
        // read here is then the end pair, or lies past it
        damage = (unsigned short)FLOAT_WORD(
            ((float)counts[state->hit_count].first * damage * 0.01F));
    }
    ItemDamageFalloff *falloffs = item_falloffs(item_current_unit->kind);
    if (falloffs) {
        unsigned char count = 0;
        while (falloffs[count].percent != ITEM_END_WORD ||
               falloffs[count].unk_2 != ITEM_END_WORD) {
            count++;
        }
        float distance =
            vector_distance(&state->origin, &item_current_unit->positions[0]);
        for (unsigned short i = 0; count > i; i++) {
            if (falloffs[i].distance > distance) {
                damage = (unsigned short)FLOAT_WORD(
                    ((float)falloffs[i].percent * damage * 0.01F));
                break;
            }
        }
    }
    item_current_info->damage = damage;
    *at = command + 1;
}

void item_command_set_side(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    unsigned char side = item_current_info->side;
    if (command->value == ITEM_SIDE_CARRIER) {
        unsigned char carrier = item_current_unit->carrier;
        if (carrier < UNITS) {
            if (units[carrier].family == UNIT_CHARACTER) {
                side = character_infos[units[carrier].record].side;
            } else if (units[carrier].family == UNIT_ITEM) {
                side = item_infos[units[carrier].record].side;
            }
        }
    } else if (command->value == ITEM_SIDE_OTHER) {
        if (side == SIDE_PLAYER) {
            side = SIDE_FOE;
        } else if (side == SIDE_FOE) {
            side = SIDE_PLAYER;
        }
    } else {
        side = command->value;
    }
    item_current_info->side = side;
    *at = command + 1;
}

void item_command_request_hung(ItemHangingMoveCommand **at)
{
    ItemHangingMoveCommand *command = *at;
    unsigned char carrier = item_current_index;
    unsigned short move = command->move;
    unsigned short in_move = command->in_move;
    if (command->match >= ITEM_HANGING_ON_CARRIER_CATEGORY &&
        command->match <= ITEM_HANGING_ON_CARRIER_ITEM) {
        carrier = item_current_unit->carrier;
    }
    for (unsigned char i = 0; i < UNITS; i++) {
        if (units[i].family != UNIT_ITEM || carrier != units[i].carrier) {
            continue;
        }
        switch (command->match) {
        case ITEM_HANGING_ON_UNIT_CATEGORY:
        case ITEM_HANGING_ON_CARRIER_CATEGORY:
            if (command->id != item_states[units[i].record].category) {
                continue;
            }
            break;
        case ITEM_HANGING_ON_UNIT_ITEM:
        case ITEM_HANGING_ON_CARRIER_ITEM:
            if (command->id != units[i].kind) {
                continue;
            }
            break;
        default:
            continue;
        }
        if (in_move == 0 || in_move == units[i].move) {
            item_unit_request(i, move);
        }
    }
    *at = command + 1;
}

void item_command_attach_to_owner(ItemAttachCommand **at)
{
    ItemAttachCommand *command = *at;
    if (!command->skip) {
        // @bug memory: with no owner, the unit hangs on units[UNIT_NONE]
        item_unit_attach(item_current_state->owner, item_current_index,
                         command->move, item_current_unit->position);
    }
    *at = command + 1;
}

static inline ItemAttachment *item_attachments_inline(int id)
{
    int *section = item_file_offsets(id);
    ItemAttachment *attachments = 0;
    if (!section) {
        attachments = 0;
    } else if (section[ITEM_FILE_ATTACHMENTS]) {
        attachments = (ItemAttachment *)((char *)section +
                                         section[ITEM_FILE_ATTACHMENTS]);
    }
    return attachments;
}

int item_unit_attach(unsigned char carrier, unsigned char index,
                     unsigned short move, const float *point)
{
    Unit *unit = &units[index];
    ItemState *state = &item_states[unit->record];
    unsigned char carrier_family = units[carrier].family;
    ItemAttachment *attachment =
        item_attachments_inline(item_current_unit->kind);
    if (!attachment || !item_attachment_find(&attachment, move, carrier)) {
        return 0;
    }
    if (attachment->carrier_family == ITEM_CARRIER_ANY) {
        // fill the hang fields that item_unit_rehang reads
        state->hang_carrier = carrier;
        unsigned char category = item_current_state->category;
        // a unit of these categories keeps the hang_part that
        // item_command_attach_nearest chose
        if (!(((category == ITEM_CATEGORY_ARW ||
                category == ITEM_CATEGORY_PART_ATTACH) &&
               carrier_family == UNIT_CHARACTER) ||
              ((category == ITEM_CATEGORY_ARW ||
                category == ITEM_CATEGORY_PART_ATTACH) &&
               carrier_family == UNIT_OBJECT &&
               item_current_unit->kind != ITEM_ARW10))) {
            state->hang_part = attachment->part;
        }
        matrix_stack_push();
        matrix_load_at(&units[carrier].matrices[0], units[carrier].position);
        if (carrier_family != UNIT_ITEM &&
            state->hang_part != ITEM_CARRIER_PART_NONE) {
            if (units[carrier].family == UNIT_OBJECT &&
                units[carrier].kind == SOBJ_ZP_HATCH003) {
                // omit the part translation for this kind.
                // item_unit_place_on_carrier adds it later and offsets the item
                // from point
                matrix_rotate_by(
                    units[carrier]
                        .matrices[UNIT_OWN_MATRICES + state->hang_part]
                        .m);
            } else {
                matrix_multiply(&units[carrier].matrices[UNIT_OWN_MATRICES +
                                                         state->hang_part]);
            }
        }
        matrix_invert_rigid();
        matrix_translate(point);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        __declspec(align(16)) Matrix rotation;
        matrix_copy_rotation(rotation.m, matrix_current.m);
        int angles[3];
        matrix_angle_units_xyz(angles, &rotation);
        float position[3];
        position[0] = matrix_current.m[12];
        position[1] = matrix_current.m[13];
        position[2] = matrix_current.m[14];
        // @hack type: narrow each angle from int to short
        state->hang_degrees[0] = (short)angles[0] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[1] = (short)angles[1] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[2] = (short)angles[2] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_position[0] = position[0];
        state->hang_position[1] = position[1];
        state->hang_position[2] = position[2];
        matrix_pop(1);
    }
    item_unit_rehang(index, move);
    item_unit_place_on_carrier(&units[carrier], unit, state);
    return 1;
}

void item_command_parts(ItemPartsCommand **at)
{
    Unit *unit = item_current_unit;
    ItemPartsCommand *command = *at;
    if (unit->model) {
        if (command->mode == ITEM_PARTS_SET_USED) {
            unit->part_used[command->part] = command->used;
        } else {
            unsigned char count = command->count;
            unit->part_count = count;
            item_current_state->part_count = count;
            item_current_info->part_count = count;
            for (int i = 0; command->count > i; i++) {
                unit->part_used[i] = 1;
                unit->part_entries[i] = i;
            }
        }
    }
    *at = command + 1;
}

void item_command_let_go_object(ItemLetGoCommand **at)
{
    ItemLetGoCommand *command = *at;
    object_let_go(command->how, item_current_index);
    *at = command + 1;
}

void item_command_test_carrier_move(ItemCarrierMoveTestCommand **at)
{
    ItemCarrierMoveTestCommand *command = *at;
    if (!item_current_state->move_requested &&
        item_current_unit->carrier != UNIT_NONE &&
        units[item_current_unit->carrier].move == command->carrier_move) {
        item_unit_request(item_current_index, command->move);
    }
    *at = command + 1;
}

void item_command_place(ItemPlaceCommand **at)
{
    ItemPlaceCommand *command = *at;
    Unit *unit = item_current_unit;
    if (command->set_x) {
        unit->position[0] = command->x;
    }
    if (command->set_y) {
        unit->position[1] = command->y;
    }
    if (command->set_z) {
        unit->position[2] = command->z;
    }
    ItemState *state = item_current_state;
    vector_copy3(&state->origin, &unit->positions[0]);
    vector_copy3(&state->next_point, &unit->positions[0]);
    state->origin.w = 1.0F;
    state->next_point.w = 1.0F;
    *at = command + 1;
}

void item_command_detach_to_root_offset(ItemDetachCommand **at)
{
    ItemDetachCommand *command = *at;
    item_current_unit->carrier = UNIT_NONE;
    item_current_unit->root_offset[0] = command->root_offset[0];
    item_current_unit->root_offset[1] = command->root_offset[1];
    item_current_unit->root_offset[2] = command->root_offset[2];
    *at = command + 1;
}

void item_command_spawn(ItemSpawnCommand **at)
{
    ItemSpawnCommand *command = *at;
    ObjectPlacement made;
    ObjectPlacement hang;
    object_placement_reset(&made);
    made.position.x = command->position[0];
    made.position.y = command->position[1];
    made.position.z = command->position[2];
    made.kind = command->kind;
    if (command->number != ITEM_SPAWN_ANY_NUMBER) {
        made.number = command->number;
    } else {
        object_placement_pick_number(&made);
    }
    made.move = command->move;
    int object = object_make(&made);
    if (command->hang == 1) {
        // @bug uninitialized: attachment uses an uninitialized rotation matrix
        hang.position.x = command->position[0];
        hang.position.y = command->position[1];
        hang.position.z = command->position[2];
        hang.kind = 0;
        // @bug memory: object_make returns UNITS on failure. object_attach then
        // writes past the array
        hang.unit = object;
        if (command->carrier < UNITS) {
            hang.carrier = command->carrier;
        } else {
            hang.carrier = item_current_index;
        }
        hang.part = 0;
        object_attach(&hang);
    }
    *at = command + 1;
}
