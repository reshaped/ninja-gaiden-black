// the end of the shop's request

#include "game/saved_game.h"
#include "game/world.h"
#include "menu/request.h"
#include "menu/shop.h"
#include "save/saved_game.h"
#include "sound/play.h"

void shop_finish(void)
{
    int count = shop_list_count(menu_request_value);
    unsigned short *entries = shop_list_entries(menu_request_value);
    for (int i = 0; i < count; i++) {
        // @hack redundant: new_mark tested before clearing
        if (saved_game.shop_stock[entries[i]].new_mark) {
            saved_game.shop_stock[entries[i]].new_mark = 0;
        }
    }
    stream_sounds_end(0);
}
