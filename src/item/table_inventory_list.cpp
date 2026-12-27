#include "item/table.h"

// @hack link: /Ob1 overrides the directory's options for this file and keeps
// image_catalog_lookup's call to this function out of line
char item_inventory_list(unsigned short id)
{
    return item_inventory_list_inline(id);
}
