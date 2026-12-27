// the current item unit, as C commons: variables defined without an
// initializer, which the linker places after the rest of the zeroed data

#include "item/current.h"

unsigned char item_current_index;
struct ItemInfo *item_current_info;
unsigned char item_current_record;
struct ItemState *item_current_state;
struct Unit *item_current_unit;
