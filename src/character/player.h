#ifndef CHARACTER_PLAYER_H
#define CHARACTER_PLAYER_H

#include "game/world.h"
#include "map/data.h"
#include "save/saved_game.h"

struct PendingSlots {
    // one flag per slot awaiting player_slots_check. entries beyond
    // CHARACTER_SLOTS are unused
    unsigned char slots[8];
};

extern PendingSlots pending_slots;

// assign item and queue its files, or clear the slot for ITEM_NONE. return
// false without changes if the player is absent or the slot is out of range
bool player_slot_set(unsigned char slot, unsigned short item);
// call until false. once all files are resident, equip pending items. any slot
// change, including removal, requests the first move in the player's class if
// unit_class_first_move_allowed permits it
bool player_slots_check(void);
// cache the item's motion data for this slot, or null if unloaded
inline void player_slot_block_set(unsigned char slot, unsigned short item)
{
    saved_game.slot_blocks[slot] =
        (unsigned short ***)data_item_motion_block(slot, item);
}

// true for a pending puzzle or an enabled player with control
unsigned short puzzle_or_player_enabled(void);
// true while out of health or reviving
bool player_down(void);

#endif
