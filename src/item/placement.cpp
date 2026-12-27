#include "item/file.h"
#include "item/hand.h"
#include "item/inventory.h"
#include "item/placement.h"
#include "item/unit.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "stage/stage.h"
#include "unit/unit.h"

// an entry of an item's ITEM_FILE_CHOICES
struct ItemChoice {
    unsigned short motion;
    unsigned char key; // a carry key
    char pad_3;
};

void item_placement_reset(ItemPlacement *placement)
{
    placement->position_floats[0] = 0.0F;
    placement->position_floats[1] = 0.0F;
    placement->position_floats[2] = 0.0F;
    placement->position_floats[3] = 1.0F;
    matrix_base_get(&placement->matrix);
    placement->item = ITEM_NONE;
    placement->unit = UNIT_NUMBER_FREE;
    placement->move = 1;
    placement->side = 0;
    placement->info_byte = 0;
    placement->carrier = UNIT_NONE;
    placement->owner = UNIT_NONE;
    placement->stage = STAGE_ID_NONE;
    placement->room = ROOM_NONE;
}

unsigned char item_placement_bring(ItemPlacement *placement)
{
    unsigned char choosing = 0;
    unsigned short move = placement->move;
    unsigned short choice;
    unsigned char found;
    if (move >= ITEM_MOVE_CHOICE) {
        choosing = 1;
        choice = move - ITEM_MOVE_CHOICE;
    }
    unsigned char number = placement->unit;
    if (number != UNIT_NUMBER_FREE) {
        for (found = 0; found < UNITS; found++) {
            if (units[found].family == UNIT_ITEM &&
                units[found].kind == placement->item &&
                units[found].number == number) {
                break;
            }
        }
    } else {
        found = UNITS;
    }
    if (!choosing) {
        if (found == UNITS) {
            if (placement->item >= ITEM_NONE) {
                return found;
            }
            found = item_unit_make(placement);
        } else {
            item_unit_request(found, move);
        }
    } else {
        ItemPlacement copy;
        copy.position = placement->position;
        copy.matrix = placement->matrix;
        copy.item = placement->item;
        copy.unit = number;
        copy.hang_carrier = found;
        copy.move = move;
        copy.side = placement->side;
        copy.info_byte = placement->info_byte;
        copy.carrier = placement->carrier;
        copy.owner = placement->owner;
        copy.room = placement->room;
        copy.stage = placement->stage;
        // @bug memory: an item with no choices is read through null
        ItemChoice *entry = &((ItemChoice *)item_file_table(
            placement->item, ITEM_FILE_CHOICES))[choice];
        found =
            character_hand_place(UNITS, entry->key, 0, entry->motion, &copy);
        found = item_unit_find(placement->item, found, 0, ITEM_MATCH_NUMBER);
    }
    return found;
}

unsigned char item_placement_make(ItemPlacement *placement)
{
    unsigned char count = 1;
    unsigned char made = UNITS;
    if (placement->item >= ITEM_NONE) {
        return UNITS;
    }
    if (item_placement_uses_stock(placement)) {
        unsigned char held = inventory_count(placement->item);
        unsigned char least = count;
        if (held <= least) {
            least = held;
        }
        count = least;
    }
    int i = count;
    if (i > 0) {
        do {
            made = item_unit_make(placement);
        } while (--i);
    }
    return made;
}
