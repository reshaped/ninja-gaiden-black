#include "character/info.h"
#include "character/move.h"
#include "item/category.h"
#include "item/file.h"
#include "item/hand.h"
#include "item/placement.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void character_hand_set(unsigned short item, unsigned char owner,
                        unsigned short place)
{
    unsigned char held = item_unit_find(item, owner, 0, ITEM_MATCH_CARRIER);
    if (held == UNITS) {
        unsigned short *owner_move = item_owner_moves(item);
        if (owner_move) {
            for (; *owner_move; owner_move++) {
                held = item_unit_find(item, owner, *owner_move,
                                      ITEM_MATCH_OWNER_MOVE);
                if (held < UNITS) {
                    break;
                }
            }
        }
    }
    CharacterHand *hand = &character_hands[units[owner].record];
    hand->units[place] = held;
    hand->items[place] = item;
    hand->brought = 0;
    hand->effects = 0;
}

void character_hand_set_numbered(unsigned short item, unsigned char number,
                                 unsigned char owner, unsigned short place)
{
    unsigned char held;
    if (number != HAND_NUMBER_ANY) {
        held = item_unit_find(item, number, 0, ITEM_MATCH_NUMBER);
    } else {
        held = UNITS;
        unsigned short *owner_move = item_owner_moves(item);
        if (owner_move) {
            for (; *owner_move; owner_move++) {
                held = item_unit_find(item, owner, *owner_move,
                                      ITEM_MATCH_OWNER_MOVE);
                if (held < UNITS) {
                    break;
                }
            }
        }
    }
    CharacterHand *hand = &character_hands[units[owner].record];
    hand->units[place] = held;
    hand->items[place] = item;
    hand->brought = 0;
    hand->effects = 0;
}

// the ITEM_HAND move in which a carrier of any side may take the unit back
#define ITEM_HAND_ANY_SIDE_MOVE 8

int character_hand_bring(unsigned char unit, unsigned short place,
                         unsigned char key)
{
    if (unit >= UNITS) {
        return -1;
    }
    unsigned char record = units[unit].record;
    unsigned char *place_units = character_hands[record].units;
    unsigned short *place_items = character_hands[record].items;
    unsigned char listed = 0;
    unsigned char held;
    unsigned short item;
    unsigned char move;
    if (place < HAND_LISTED) {
        item = place_items[place];
        held = place_units[place];
        character_hands[record].brought++;
        if (!item_key_move(&move, item, key)) {
            return -1;
        }
    } else {
        place -= HAND_LISTED;
        listed = 1;
        CharacterItem *list = character_item_list(units[unit].kind);
        if (!list) {
            return -1;
        }
        item = list[place].item;
        move = list[place].move;
        held = item_unit_find(item, unit, move, ITEM_MATCH_CARRIER_MOVE);
        if (key == ITEM_KEY_AWAY) {
            move = ITEM_MOVE_GONE;
        } else if (key != HAND_KEY_LISTED_MOVE) {
            return -1;
        }
    }
    if (move == ITEM_MOVE_GONE && held == UNITS) {
        return -1;
    }
    ItemPlacement placement;
    item_placement_reset(&placement);
    placement.item = item;
    placement.move = move;
    placement.side = character_infos[record].side;
    if (item == ITEM_HAND && move == ITEM_HAND_ANY_SIDE_MOVE) {
        placement.side = SIDE_PLAYER;
    }
    placement.carrier = unit;
    placement.owner = unit;
    if (held != UNITS && units[held].family == UNIT_ITEM &&
        item == units[held].kind) {
        item_unit_request(held, placement.move);
    } else {
        held = item_placement_make(&placement);
        if (held >= UNITS) {
            return -1;
        }
        if (units[held].carrier != UNIT_NONE && !listed) {
            place_units[place] = held;
        }
    }
    if (item == ITEM_HAND && move == ITEM_HAND_ANY_SIDE_MOVE) {
        item_states[units[held].record].any_side = 1;
    }
    ItemMove *moves =
        item_category_moves(item_states[units[held].record].category);
    // @bug memory: missing move tables cause a null read
    // @bug logic: unlike the adjacent stores this ignores listed. place already
    // holds the list index, so the regular hand slot at that index gets the
    // unit regardless of its item
    if (moves[move].hand_keeps) {
        place_units[place] = held;
    }
    if (move == ITEM_MOVE_GONE && !listed) {
        place_items[place] = ITEM_NONE;
        place_units[place] = UNIT_NONE;
    }
    return units[held].number;
}

int character_hand_place(unsigned char owner, unsigned char key,
                         unsigned short place, unsigned short motion,
                         ItemPlacement *placement)
{
    CharacterHand *hand;
    unsigned short item;
    unsigned char held;
    if (owner < UNITS) {
        unsigned char owner_record = units[owner].record;
        hand = &character_hands[owner_record];
        // @bug memory: the place is read before its bound is tested below
        item = hand->items[place];
        held = hand->units[place];
    } else {
        item = placement->item;
        held = placement->hang_carrier;
    }
    if (place >= HAND_LISTED) {
        return -1;
    }
    unsigned char move;
    if (!item_key_move(&move, item, key)) {
        return -1;
    }
    ItemPlacement made;
    item_placement_reset(&made);
    made.item = item;
    made.move = move;
    if (owner < UNITS) {
        if (units[owner].family == UNIT_CHARACTER) {
            made.side = character_infos[units[owner].record].side;
        }
        made.carrier = owner;
        made.owner = owner;
    } else {
        made.side = placement->side;
        made.unit = placement->unit;
        made.position = placement->position;
        made.room = placement->room;
        made.stage = placement->stage;
    }
    if (held != UNITS && units[held].family == UNIT_ITEM &&
        item == units[held].kind) {
        item_states[units[held].record].move_requested = 0;
        item_unit_request(held, made.move);
        item_unit_select(held);
        item_unit_enter_move(held, 0);
    } else {
        held = item_placement_make(&made);
        if (held >= UNITS) {
            return -1;
        }
    }
    unsigned char record = units[held].record;
    units[held].motion_request = MOTION_REQUEST_START;
    units[held].motion = motion;
    item_states[units[held].record].next_move = 0;
    ItemMove entry;
    unsigned char category = item_category(item);
    // @bug uninitialized: ignoring item_move_get failure leaves entry unset for
    // ITEM_MOVE_GONE in a category without moves
    item_move_get(&entry, category, move);
    unsigned char return_move = entry.hand_return_move;
    if (return_move) {
        item_states[units[held].record].return_move = return_move;
    }
    if (owner < UNITS) {
        units[held].positions[0] = units[owner].positions[0];
        matrix_base_get(&units[held].matrices[0]);
    } else {
        units[held].positions[0] = placement->position;
        units[held].matrices[0] = placement->matrix;
    }
    for (int i = 0; i < item_states[record].part_count; i++) {
        ItemPartPose *part = &item_states[record].parts[i];
        point_set(&part->position, 0.0F, 0.0F, 0.0F);
        matrix_base_get(&part->matrix);
        matrix_base_get(&units[held].matrices[UNIT_OWN_MATRICES + i]);
    }
    if (owner < UNITS && units[owner].family == UNIT_CHARACTER) {
        units[held].vectors[0] = units[owner].vectors[0];
    } else {
        units[held].vectors[0].x = 0.0F;
        units[held].vectors[0].y = 0.0F;
        units[held].vectors[0].z = 0.0F;
        units[held].vectors[0].w = 1.0F;
    }
    unsigned char held_record = units[held].record;
    item_states[held_record].phase = ITEM_PHASE_PLACED;
    unsigned char held_category = item_states[held_record].category;
    ItemMove *moves = item_category_moves_inline(held_category);
    // @bug memory: a category with no moves is read through null
    ItemMove *chosen = &moves[move];
    // @bug uninitialized: for an owner of UNITS or more, hand is unset, and
    // either store below writes through it
    if (chosen->hand_keeps) {
        hand->units[place] = held;
    } else if (moves[units[held].move].hand_keeps) {
        hand->units[place] = UNITS;
    }
    return units[held].number;
}

int character_item_bring(unsigned char unit, unsigned short item,
                         unsigned char key)
{
    unsigned char move;
    if (!item_key_move(&move, item, key)) {
        return -1;
    }
    unsigned char held = item_unit_find(item, unit, 0, ITEM_MATCH_ANY);
    // @hack redundant: item_key_move already set move to ITEM_MOVE_GONE
    if (key == ITEM_KEY_AWAY) {
        move = ITEM_MOVE_GONE;
    }
    ItemPlacement placement;
    item_placement_reset(&placement);
    placement.item = item;
    placement.move = move;
    // @bug logic: unit indexes units, but character_infos needs Unit.record.
    // this can read another character's side or go past the array
    placement.side = character_infos[unit].side;
    placement.carrier = unit;
    // @hack redundant: item_unit_find already matched the family and kind
    if (held != UNITS && units[held].family == UNIT_ITEM &&
        item == units[held].kind) {
        item_unit_request(held, placement.move);
        if (units[held].carrier == UNIT_NONE) {
            item_states[units[held].record].owner = unit;
        }
    } else {
        held = item_placement_make(&placement);
        if (held >= UNITS) {
            return -1;
        }
    }
    return units[held].number;
}

int character_item_place(unsigned char owner, unsigned char key,
                         unsigned short item, unsigned short motion,
                         ItemPlacement *placement)
{
    unsigned char held;
    if (owner < UNITS) {
        held = item_unit_find(item, owner, 0, ITEM_MATCH_ANY);
    } else {
        item = placement->item;
        held = placement->hang_carrier;
    }
    unsigned char move;
    if (!item_key_move(&move, item, key)) {
        return -1;
    }
    ItemPlacement made;
    item_placement_reset(&made);
    made.item = item;
    made.move = move;
    if (owner < UNITS) {
        if (units[owner].family == UNIT_CHARACTER) {
            made.side = character_infos[units[owner].record].side;
        }
        made.carrier = owner;
        made.owner = owner;
    } else {
        made.side = placement->side;
        made.unit = placement->unit;
        made.position = placement->position;
        made.room = placement->room;
        made.stage = placement->stage;
    }
    if (held != UNITS && units[held].family == UNIT_ITEM &&
        item == units[held].kind) {
        item_states[units[held].record].move_requested = 0;
        item_unit_request(held, made.move);
        item_unit_select(held);
        item_unit_enter_move(held, 0);
    } else {
        held = item_placement_make(&made);
        if (held >= UNITS) {
            return -1;
        }
    }
    unsigned char record = units[held].record;
    units[held].motion_request = MOTION_REQUEST_START;
    units[held].motion = motion;
    item_states[units[held].record].next_move = 0;
    ItemMove entry;
    // @bug uninitialized: ignoring item_move_get failure leaves entry unset for
    // ITEM_MOVE_GONE in a category without moves
    item_move_get(&entry, item_category(item), move);
    if (entry.hand_return_move) {
        item_states[units[held].record].return_move = entry.hand_return_move;
    }
    if (owner < UNITS) {
        units[held].positions[0] = units[owner].positions[0];
        matrix_base_get(&units[held].matrices[0]);
    } else {
        units[held].positions[0] = placement->position;
        units[held].matrices[0] = placement->matrix;
    }
    for (int i = 0; i < item_states[record].part_count; i++) {
        ItemPartPose *part = &item_states[record].parts[i];
        point_set(&part->position, 0.0F, 0.0F, 0.0F);
        matrix_base_get(&part->matrix);
        matrix_base_get(&units[held].matrices[UNIT_OWN_MATRICES + i]);
    }
    if (owner < UNITS && units[owner].family == UNIT_CHARACTER) {
        units[held].vectors[0] = units[owner].vectors[0];
    } else {
        point_set(&units[held].vectors[0], 0.0F, 0.0F, 0.0F);
    }
    item_states[units[held].record].phase = ITEM_PHASE_PLACED;
    return units[held].number;
}

void item_unit_bring_numbered(unsigned char key, unsigned char number,
                              unsigned char side, unsigned short item)
{
    unsigned char move;
    if (!item_key_move(&move, item, key)) {
        return;
    }
    unsigned char found;
    for (found = 0; found < UNITS; found++) {
        if (units[found].family == UNIT_ITEM && item == units[found].kind &&
            number == units[found].number) {
            break;
        }
    }
    // @hack redundant: item_key_move already set move to ITEM_MOVE_GONE
    if (key == ITEM_KEY_AWAY) {
        move = ITEM_MOVE_GONE;
    }
    ItemPlacement placement;
    item_placement_reset(&placement);
    // @bug logic: truncating the item ID to a byte changes IDs of 0x100 or more
    placement.item = (unsigned char)item;
    placement.move = move;
    placement.side = side;
    // @hack redundant: tests of family and kind, which the search matched
    if (found != UNITS && units[found].family == UNIT_ITEM &&
        item == units[found].kind) {
        item_unit_request(found, placement.move);
        return;
    }
    placement.unit = number;
    item_placement_make(&placement);
}
