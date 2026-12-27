// saved inventory counts and pending deductions
#ifndef ITEM_INVENTORY_H
#define ITEM_INVENTORY_H

#define INVENTORY_ENTRIES 128
#define INVENTORY_COUNT_FIXED 0xff // a count inventory_add never changes

// an entry is free while its count is 0 or its item is ITEM_NONE
typedef struct InventoryEntry {
    unsigned short item;
    unsigned char count;
    char pad_3;
} InventoryEntry;

typedef struct PendingSpend {
    unsigned short item; // ITEM_NONE for none
    unsigned short amount;
} PendingSpend;

extern PendingSpend inventory_pending;

// the index of item's entry, or -1 when the player has none of it
int inventory_find(unsigned short item);
int inventory_count(unsigned short item);
// add amount, which may be negative, to item's count, and return whether any is
// left. the count stops at 0 and at Item.count_limit, but a sum past 255 wraps
// to a small one first. with no entry free for a new item, it returns 0
int inventory_add(unsigned short item, int amount);
// take inventory_pending from the inventory, and clear it. it returns 1 when
// that leaves none of the item, and 0 otherwise. with none pending the result
// means nothing
int inventory_spend_pending(void);
// return whether the player has none of this item or item_units_at_limit
// prevents another unit from coming out
int item_unavailable(unsigned short item);

#endif
