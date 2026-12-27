#ifndef GAME_SAVED_GAME_H
#define GAME_SAVED_GAME_H

// results move time and defeats from chapter_counts to game_counts
struct ResultCounts {
    int time; // steps
    // enemies defeated, capped at 0xffff in chapter_counts
    unsigned int defeats;
    unsigned int pad_drops;
    int taken; // balance at the last results_money_bonus call
    // PLAY_END_CONTINUE count in game_counts only
    int continues;
    // longest hit streak in chapter_counts only
    unsigned short streak_best;
};

#define SHOP_STOCKS 64

#define SHOP_STOCK_ON_SALE 1
#define SHOP_STOCK_LOCKED 2

// mutable fields for the corresponding ShopStock entry
struct ShopStockState {
    // SHOP_KIND_ code while on sale, unlock condition (1 to 5) while locked
    unsigned char kind;
    char state; // SHOP_STOCK_ON_SALE, SHOP_STOCK_LOCKED or 0
    // set on unlock and cleared when the menu displays the item
    unsigned char new_mark;
};

#endif
