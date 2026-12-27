// the linker places these uninitialized C common symbols after the other zeroed
// data. they hold the menu levels, three inventory list counts and
// menu_request_value

#include "menu/inventory_lists.h"
#include "menu/level.h"

unsigned short inventory_slot_7_count;

unsigned short inventory_slot_0_count;

unsigned short inventory_slot_1_count;

unsigned short menu_request_value;

struct MenuLevels menu_levels;
