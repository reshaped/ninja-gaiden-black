#ifndef ITEM_USE_H
#define ITEM_USE_H

#define ITEM_USES 4 // maximum effects per item

// known ItemUse.kind values. rates are multipliers
enum ItemUseKind {
    ITEM_USE_END = 0, // end of a short list
    ITEM_USE_HEALTH_PICKUP = 2, // health multiplier
    ITEM_USE_POINTS_PICKUP = 3, // points multiplier
    ITEM_USE_MONEY_PICKUP = 5, // money multiplier
    // scale damage from items originally owned by the player
    ITEM_USE_ITEM_DAMAGE_DEALT = 9,
    // scale damage to the player from items
    ITEM_USE_ITEM_DAMAGE_TAKEN = 0x0a,
    ITEM_USE_HEALTH_GAIN = 0x0b, // timed: gain amount health
    ITEM_USE_POINTS_GAIN = 0x0c, // timed: gain amount points
    ITEM_USE_HEALTH_LOSS = 0x0d, // timed: lose amount health
    // scale health gained by CHAR_RYU on CONTACT_SELF by player_items_amount.
    // no gain without this effect
    ITEM_USE_SELF_CONTACT_GAIN = 0x0e,
    // scale damage by the wielder's remaining health (item_share_scale)
    ITEM_USE_SHARE_SCALED = 0x0f,
    // using an item in the inventory applies effects 0x12 through 0x17 and
    // ITEM_USE_SLOT_0_LEVEL_UP
    ITEM_USE_HEALTH_RESTORE = 0x12, // by amount
    ITEM_USE_POINTS_RESTORE = 0x13, // by amount
    ITEM_USE_HEALTH_PIECE = 0x14, // PIECES_SET of them raise health_max
    ITEM_USE_POINTS_MAX_RAISE = 0x15,
    ITEM_USE_SLOT_2_LEVEL_UP = 0x16, // INVENTORY_LIST_SLOT_2
    ITEM_USE_HEALTH_MAX_RAISE = 0x17,
    // effects 0x18 through 0x25 work even if the item stays in the inventory
    ITEM_USE_AIR = 0x18, // the air gauge stays full
    ITEM_USE_AIR_ICON = 0x19, // show icon even without ITEM_USE_AIR
    // unlock rows in ui/technique_list.cpp. the last also enables
    // REACTION_FINAL_JUMP_SLOT_0_TECHNIQUES for the player's strikes
    ITEM_USE_TECHNIQUES_0 = 0x1a,
    ITEM_USE_TECHNIQUES_1 = 0x1b,
    ITEM_USE_TECHNIQUES_2 = 0x1c,
    // unlock one game each in the code menu
    ITEM_USE_CODE_GAME_0 = 0x23,
    ITEM_USE_CODE_GAME_1 = 0x24,
    ITEM_USE_CODE_GAME_2 = 0x25,
    // charge speed multiplier
    ITEM_USE_CHARGE_RATE = 0x27,
    ITEM_USE_SLOT_0_LEVEL_UP = 0x29 // INVENTORY_LIST_SLOT_0
};
// checked on a quick press of guard
#define ITEM_USE_BRIEF_GUARD 0x26
// scale CONTACT_SELF damage to non-player characters and strike damage when
// item_unit_in_listed_move passes
#define ITEM_USE_SELF_CONTACT_LOSS 0x28
// unlock UNLOCK_TITLE_LAUNCH on any difficulty from the inventory
#define ITEM_USE_TITLE_LAUNCH 0x2a

typedef struct ItemUse {
    int kind; // an ItemUseKind
    unsigned short period; // apply every period + 1 steps
    unsigned short amount; // rates in hundredths
} ItemUse;

// time since the last health gain, points gain, health loss and air loss, in
// steps. running out of air triggers a warning that also resets the last timer
#define PLAYER_ITEM_TIMERS 4
extern float player_item_timers[PLAYER_ITEM_TIMERS];
// fractional drowning damage awaiting application
extern float player_drain_fraction;

// up to ITEM_USES effects, ending early at ITEM_USE_END. null for none
ItemUse *item_uses(unsigned short item);

// only CHAR_RYU benefits from the equipment checked by the player_items_
// functions

// take the highest multiplier, except for incoming damage where the lowest
// wins. default 1
float player_items_rate(int kind);
// return 1 and write the best rate as {period, amount}. return 0 and zero both
// outputs if no effect matches
int player_items_timing(unsigned short *out, unsigned char kind);
// best timed amount divided by 100, or 0
float player_items_amount(unsigned char kind);
// check Ryu's inventory for this use. other characters always return 0
int inventory_has_use(unsigned char kind);

// update air and apply timed effects while the player is alive. timed damage
// leaves one health point. drowning can take the last one
void player_item_timers_step(void);

#endif
