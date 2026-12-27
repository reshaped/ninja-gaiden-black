#include "item/left.h"
#include "unit/unit.h"

LeftItem left_items[LEFT_ITEMS];

void left_item_keep(Unit *unit, int item)
{
    unsigned char family = unit->family;
    unsigned char number = unit->number;
    unsigned short kind = unit->kind;
    for (int i = 0; i < LEFT_ITEMS; i++) {
        LeftItem *left = &left_items[i];
        if (!left->used) {
            left->used = 1;
            left->family = family;
            left->kind = kind;
            left->number = number;
            left->item = item;
            return;
        }
        if (family == left->family && kind == left->kind &&
            number == left->number) {
            return;
        }
    }
}
