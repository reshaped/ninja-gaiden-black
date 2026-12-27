// whether one of the shopkeeper's remarks applies

#include "menu/shop.h"

int shop_remark_applies(int index, const unsigned char *flags, int check)
{
    int result = 0;
    // @hack link: tests each flag separately rather than index flags[kind -
    // REMARK_FLAGGED]. the separate tests keep the reset in
    // shop_remark_pick as a call
    if (shop_remarks[index].kind == REMARK_ALWAYS ||
        (shop_remarks[index].kind == REMARK_FLAGGED && flags[0]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 1 && flags[1]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 2 && flags[2]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 3 && flags[3]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 4 && flags[4]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 5 && flags[5]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 6 && flags[6]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 7 && flags[7]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 8 && flags[8]) ||
        (shop_remarks[index].kind == REMARK_FLAGGED + 9 && flags[9])) {
        // @hack link: splits !check || !spoken into two tests with 0 first. the
        // split keeps shop_remark_pick's search and pick in line
        if (0 == check) {
            result = 1;
        } else if (0 == shop_remarks[index].spoken) {
            result = 1;
        }
    }
    return result;
}
