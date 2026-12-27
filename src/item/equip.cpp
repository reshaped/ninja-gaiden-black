#include "character/info.h"
#include "effect/unit.h"
#include "file/block.h"
#include "file/loaded.h"
#include "game/world.h"
#include "item/carried.h"
#include "item/category.h"
#include "item/file.h"
#include "item/hand.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/placement.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "save/saved_game.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// category's keys, or null for none
static inline ItemKeyMove *item_category_keys(int category)
{
    ItemKeyMove *result;
    ItemCategory *record = item_category_record(category);
    if (!record) {
        result = 0;
    } else {
        int offset = record->keys_offset;
        result = 0;
        if (offset) {
            result = (ItemKeyMove *)((char *)ITEM_CATEGORY_FILE + offset);
        }
    }
    return result;
}

// @hack spelling: this is item_file_parameters with its result passed through a
// pointer, instead of a call to it. a file without parameters leaves
// *parameters unchanged
static inline void item_file_parameters_get(ItemFile *file,
                                            ItemParameters **parameters)
{
    if (!file) {
        *parameters = 0;
        return;
    }
    if (file->offsets[ITEM_FILE_PARAMETERS]) {
        *parameters = (ItemParameters *)((char *)file +
                                         file->offsets[ITEM_FILE_PARAMETERS]);
    }
}

// index carry keys by the number of earlier slots holding this item
unsigned char item_carry_keys[CHARACTER_SLOTS] = {
#include "item/equip/item_carry_keys.inc"
};

static inline unsigned char slot_carry_key(const CharacterInfo *info, int slot,
                                           unsigned short item)
{
    unsigned char same = 0;
    for (int i = 0; i < slot; i++) {
        if (item == info->slot_items[i]) {
            same++;
        }
    }
    return item_carry_keys[same];
}

#define FINISHED_CATEGORIES 11

// categories whose units item_units_finish_all takes as unkept if the item has
// no ITEM_FILE_KEEPS table
unsigned short item_finished_categories[FINISHED_CATEGORIES] = {
#include "item/equip/item_finished_categories.inc"
};

void character_item_equip(unsigned char slot, unsigned char unit,
                          unsigned short item)
{
    if (unit == 0 && units[0].kind == CHAR_RYU) {
        saved_game.slot_item_levels[slot] = item_level(item);
    }
    CharacterInfo *info = &character_infos[units[unit].record];
    unsigned char key = slot_carry_key(info, slot, item);
    ItemAttachment *attachment = item_attachments(item);
    unsigned char move;
    bool found = false;
    // @hack redundant: item_attachment_find also checks for null
    if (!item_key_move(&move, item, key)) {
        info->slot_numbers[slot] = HAND_NUMBER_ANY;
    } else if (attachment ? item_attachment_find(&attachment, move, unit) : 0) {
        found = true;
    }
    if (!found) {
        info->slot_numbers[slot] = HAND_NUMBER_ANY;
        return;
    }
    int number = character_hand_set_and_bring(unit, item, 0, key);
    if (number != -1) {
        info->slot_numbers[slot] = number;
        return;
    }
    info->slot_numbers[slot] = HAND_NUMBER_ANY;
}

int character_hand_set_and_bring(unsigned char owner, unsigned short item,
                                 unsigned short place, unsigned char key)
{
    unsigned char held = UNITS;
    unsigned short *owner_move = item_owner_moves(item);
    if (owner_move) {
        for (; *owner_move; owner_move++) {
            held =
                item_unit_find(item, owner, *owner_move, ITEM_MATCH_OWNER_MOVE);
            if (held < UNITS) {
                break;
            }
        }
    }
    CharacterHand *hand = &character_hands[units[owner].record];
    hand->units[place] = held;
    hand->items[place] = item;
    hand->brought = 0;
    hand->effects = 0;
    return character_hand_bring(owner, place, key);
}

void character_hand_start_effect(unsigned char unit, unsigned short place,
                                 unsigned short effect, int value,
                                 unsigned short word)
{
    unsigned char held;
    CharacterHand *hand = &character_hands[units[unit].record];
    if (place < HAND_LISTED) {
        // @bug memory: a place from HAND_PLACES up to HAND_LISTED reads its
        // unit from the bytes of the hand's items
        held = hand->units[place];
        hand->effects++;
    } else {
        place -= HAND_LISTED;
        CharacterItem *list = character_item_list(units[unit].kind);
        if (!list) {
            return;
        }
        CharacterItem *entry = &list[place];
        unsigned short item = entry->item;
        unsigned char move = entry->move;
        for (held = 0; held < UNITS; held++) {
            if (units[held].family == UNIT_ITEM && item == units[held].kind &&
                move == units[held].move && unit == units[held].carrier) {
                break;
            }
        }
    }
    // @bug memory: putting an item away leaves UNIT_NONE in the slot. it passes
    // the test, reads beyond units and selects an item state to overwrite using
    // the invalid record
    if (held == UNITS) {
        return;
    }
#ifdef NGB_ARM64
    // item state 0 takes the request while that unit's record reads as 0, and
    // item_unit_take_back reads it there. a later record lies past item_states
    // and leaves them alone. skip the start: motions only end effects on an
    // emptied hand, and that unit has none
    unsigned char record =
        held < UNITS ? units[held].record : unit_none_record();
    if (record >= ITEM_RECORDS) {
        return;
    }
    ItemState *state = &item_states[record];
#else
    ItemState *state = &item_states[units[held].record];
#endif
    state->effect_value = value;
    state->effect_word = word;
    state->effect = effect;
#ifdef NGB_ARM64
    if (held >= UNITS) {
        return;
    }
#endif
    unit_item_effect_start(held, effect, word, value);
}

bool item_key_move(unsigned char *out, unsigned short item, unsigned char key)
{
    if (item >= ITEM_NONE) {
        return false;
    }
    if (key == ITEM_KEY_AWAY) {
        *out = ITEM_MOVE_GONE;
        return true;
    }
    unsigned char category = item_category(item);
    ItemKeyMove *entry = item_category_keys(category);
    if (!entry) {
        return false;
    } else {
        while (entry->key != ITEM_KEY_END) {
            if (entry->key == key) {
                *out = entry->move;
                break;
            }
            entry++;
        }
        bool found = entry->key != ITEM_KEY_END;
        return found;
    }
}

bool item_placement_uses_stock(ItemPlacement *placement)
{
    if (placement->owner) {
        return false;
    }
    if (!item_uses_stock(placement->item)) {
        return false;
    }
    return true;
}

bool item_uses_stock(unsigned short id)
{
    if (id >= ITEM_NONE) {
        return false;
    }
    // @bug memory: an item with no entry is read through null
    return item_for_one_exit(id)->flags & ITEM_STOCKED;
}

unsigned char item_cost(unsigned short id)
{
    unsigned char cost = 0;
    Item *item = item_for_one_exit(id);
    // @bug memory: an item with no entry is read through null
    if (id < ITEM_NONE && (item->flags & ITEM_COSTED)) {
        cost = item->cost;
    }
    return cost;
}

bool item_units_at_limit(Unit *unit, unsigned short item)
{
    int id = item;
    ItemFile *file = 0;
    if (item_count > id) {
        file = 0;
        ModelFile *head = (ModelFile *)kind_file_address(
            FILE_KEY_NONE, UNIT_ITEM, id, 0, UNIT_ROW_FILE);
        if (head) {
#ifdef NGB_ARM64
            file = (ItemFile *)pack_entry(&head->pack, ITEM_FILE_MODEL_SECTION);
#else
            file = ((ItemFile **)((char *)head +
                                  head->pack.offsets))[ITEM_FILE_MODEL_SECTION];
#endif
        }
    }
    item_file_last = file;
    ItemParameters *parameters = 0;
    item_file_parameters_get(file, &parameters);
    // @bug memory: ITEM_NONE, or an item with no entry, is read through null
    if (!(item_for_one_exit(item)->flags & ITEM_OWNER_LIMITED)) {
        return false;
    }
    int count = 0;
    int owner = unit - units;
    for (int i = 0; i < UNITS; i++) {
        Unit *other = &units[i];
        if (other->family == UNIT_ITEM && item == other->kind &&
            owner == item_states[other->record].owner) {
            if (!(item_for_one_exit(item)->flags & ITEM_CARRIED_UNCOUNTED) ||
                owner != other->carrier) {
                count++;
            }
            // @bug memory: an item without parameters is read through null
            if (count >= parameters->owner_limit) {
                return true;
            }
        }
    }
    return false;
}

int item_unavailable(unsigned short item)
{
    int result = 0;
    // @bug memory: an item with no entry is read through null
    if (!inventory_count(item)) {
        result = 1;
    } else if (item_for_one_exit(item)->flags & ITEM_OWNER_LIMITED &&
               item_units_at_limit(&units[0], item)) {
        result = 1;
    }
    return result;
}

void item_units_finish_all(int mode)
{
    if (mode == ITEM_FINISH_UNKEPT_AND_EQUIP) {
        character_items_equip(0);
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family != UNIT_ITEM) {
            continue;
        }
        ItemFile *file = (ItemFile *)item_file_offsets(units[i].kind);
        // @hack redundant: a write barrier
        _WriteBarrier();
        unsigned char *keeps = 0;
        if (file && file->offsets[ITEM_FILE_KEEPS]) {
            keeps = (unsigned char *)file + file->offsets[ITEM_FILE_KEEPS];
        }
        // @hack spelling: the state lookup indexes units with (unsigned char)i
        // instead of i, here and below
        if (keeps) {
            if (!keeps[units[i].move] &&
                (mode != ITEM_FINISH_UNKEPT_BUT_PLAYERS ||
                 item_states[units[(unsigned char)i].record].first_owner)) {
                item_unit_finish(&units[i]);
            }
            continue;
        }
        for (unsigned j = 0; j < FINISHED_CATEGORIES; j++) {
            if (item_category(units[i].kind) == item_finished_categories[j] &&
                (mode != ITEM_FINISH_UNKEPT_BUT_PLAYERS ||
                 item_states[units[(unsigned char)i].record].first_owner)) {
                item_unit_finish(&units[i]);
            }
        }
    }
}

void item_unit_hang_placed(ItemPlacement *placement)
{
    int index = placement->unit;
    unsigned char record = units[index].record;
    Unit *unit = &units[index];
    if (item_states[unit->record].owner_carries) {
        return;
    }
    unit->carrier = placement->hang_carrier;
    item_states[record].hang_kept = 1;
    // @bug memory: a carrier of UNIT_NONE reads its family past the units
#ifdef NGB_ARM64
    if (placement->hang_carrier == UNIT_NONE ||
        units[placement->hang_carrier].family == UNIT_CHARACTER) {
#else
    if (units[placement->hang_carrier].family == UNIT_CHARACTER) {
#endif
        unit->carrier_part = placement->hang_part;
    }
    matrix_push(0);
    matrix_load_at(&placement->matrix, placement->position_floats);
    matrix_current_get(&item_states[record].pose);
    int angles[3];
    Vector position;
    matrix_angle_units_xyz(angles, &placement->matrix);
    position.x = matrix_current.m[12];
    position.y = matrix_current.m[13];
    position.z = matrix_current.m[14];
    item_states[record].hang_position[0] = position.x;
    item_states[record].hang_position[1] = position.y;
    item_states[record].hang_position[2] = position.z;
    item_states[record].hang_degrees[0] =
        (short)angles[0] * (TURN_DEGREES / ANGLE_TURN);
    item_states[record].hang_degrees[1] =
        (short)angles[1] * (TURN_DEGREES / ANGLE_TURN);
    item_states[record].hang_degrees[2] =
        (short)angles[2] * (TURN_DEGREES / ANGLE_TURN);
    item_states[record].hang_carrier = placement->hang_carrier;
    item_states[record].hang_part = placement->hang_part;
    matrix_pop(1);
}

void item_unit_hang_at(ItemPlacement *placement)
{
    Unit *unit = &units[placement->unit];
    unit->carrier = placement->hang_carrier;
    unsigned char record = unit->record;
    // @bug memory: a carrier of UNIT_NONE reads its family past the units
#ifdef NGB_ARM64
    // the xbox finds UNIT_NONE_FAMILY there
    if (placement->hang_carrier == UNIT_NONE ||
        units[placement->hang_carrier].family == UNIT_CHARACTER ||
        units[placement->hang_carrier].family == UNIT_OBJECT) {
#else
    if (units[placement->hang_carrier].family == UNIT_CHARACTER ||
        units[placement->hang_carrier].family == UNIT_OBJECT) {
#endif
        unit->carrier_part = placement->hang_part;
    }
    matrix_push(0);
    matrix_load_at(&placement->matrix, placement->position_floats);
    matrix_current_get(&item_states[record].pose);
    matrix_pop(1);
}

unsigned char item_unit_blow_way_mode(Unit *unit)
{
    if (unit->family != UNIT_ITEM) {
        return 0;
    }
    // @bug memory: a category without moves is read through null
    return item_category_moves_inline(
               item_states[unit->record].category)[unit->move]
        .blow_way_mode;
}

unsigned char item_unit_find(unsigned short item, unsigned char a,
                             unsigned char b, unsigned char match)
{
    unsigned char i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family != UNIT_ITEM || item != units[i].kind) {
            continue;
        }
        switch (match) {
        case ITEM_MATCH_ANY:
            return i;
        case ITEM_MATCH_CARRIER:
            if (a == units[i].carrier) {
                return i;
            }
            break;
        case ITEM_MATCH_CARRIER_MOVE:
            if (a == units[i].carrier && b == units[i].move) {
                return i;
            }
            break;
        case ITEM_MATCH_NUMBER:
            if (a == units[i].number) {
                return i;
            }
            break;
        case ITEM_MATCH_OWNER:
            if (a == item_states[units[i].record].owner) {
                return i;
            }
            break;
        case ITEM_MATCH_OWNER_MOVE:
            if (a == item_states[units[i].record].owner && b == units[i].move) {
                return i;
            }
            break;
        }
    }
    return i;
}

void character_items_equip(unsigned char unit)
{
    for (int slot = 0; slot < CHARACTER_SLOTS; slot++) {
        CharacterInfo *info = &character_infos[units[unit].record];
        unsigned short item = info->slot_items[slot];
        if (item >= ITEM_NONE) {
            continue;
        }
        unsigned char key = slot_carry_key(info, slot, item);
        ItemAttachment *attachment = item_attachments(item);
        unsigned char move;
        // @hack redundant: item_attachment_find also checks for null
        if (item_key_move(&move, item, key) && attachment &&
            item_attachment_find(&attachment, move, unit)) {
            character_hand_set_numbered(item, info->slot_numbers[slot], unit,
                                        0);
            character_hand_bring(unit, 0, key);
        }
    }
}

void item_unit_request_for_mode(int index, int mode)
{
    if (units[index].family != UNIT_ITEM) {
        return;
    }
    // @hack redundant: the test of ITEM_NONE, which item_for's test implies
    // while item_count is at most ITEM_NONE
    if (units[index].kind >= ITEM_NONE) {
        return;
    }
    Item *item = item_for(units[index].kind);
    if (!item || item->category != ITEM_CATEGORY_ARW) {
        return;
    }
    if (mode == ITEM_REQUEST_MODE_GONE) {
        // @hack link: item_unit_request(index, ITEM_MOVE_GONE) is written out
        // instead of called. this holds the code of this function and
        // item_request_on_hit in place
        unsigned char unit = index;
        ItemState *state = &item_states[units[unit].record];
        if (state->move_requested == 0) {
            if (units[unit].carrier != 0 ||
                units[unit].kind !=
                    character_infos[units[0].record].slot_items[0]) {
                state->move_requested = 1;
                state->next_move = ITEM_MOVE_GONE;
            }
        }
    } else if (mode == ITEM_REQUEST_MODE_MOVE_2) {
        item_unit_request(index, 2);
    }
}
