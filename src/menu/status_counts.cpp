// the status header's counts of items

#include "item/inventory.h"
#include "menu/status.h"
#include "unit/kinds.h"

void menu_status_counts_copy(void)
{
    status_cllct_count = inventory_count(ITEM_CLLCT);
    status_nin_up_count = inventory_count(ITEM_NIN_UP);
}
