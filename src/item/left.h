// left_item_make spawns a replacement item where the original unit disappeared.
// up to LEFT_ITEMS units can leave an item behind
#ifndef ITEM_LEFT_H
#define ITEM_LEFT_H

struct Unit;

#define LEFT_ITEMS 32

// the item a unit leaves, with the unit's Unit.kind, family and number
struct LeftItem {
    unsigned short kind;
    unsigned short item;
    unsigned char used; // 1 until left_item_make has tried to make the unit
    unsigned char family;
    unsigned char number;
    char pad_7;
};

extern struct LeftItem left_items[LEFT_ITEMS];

// keep item for unit in the first entry not used. nothing when an entry before
// it keeps one for unit already, or when all are used
void left_item_keep(struct Unit *unit, int item);

inline void left_items_clear(void)
{
    for (int i = 0; i < LEFT_ITEMS; i++) {
        left_items[i].used = 0;
    }
}

#endif
