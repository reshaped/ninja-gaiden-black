// sets and clears the flags that the options' draws hold on a level

#include "menu/level.h"

void menu_level_set_flag(MenuLevel *level, int index, int on)
{
    int bits[8] = {0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000};
    // these 24-bit masks also clear bits 24 through 31. the options
    // never set those bits
    //
    // @bug logic: the unused mask 7 repeats mask 4 in place of 0xff7fff
    int masks[8] = {0xfffeff, 0xfffdff, 0xfffbff, 0xfff7ff,
                    0xffefff, 0xffdfff, 0xffbfff, 0xffefff};
    if (on) {
        // @hack redundant: test before setting a bit that may already be set
        if (!(level->flags & bits[index])) {
            level->flags |= bits[index];
        }
    } else if (level->flags & bits[index]) {
        level->flags &= masks[index];
    }
}
