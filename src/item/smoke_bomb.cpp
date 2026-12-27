#include "item/file.h"
#include "unit/kinds.h"

unsigned short smoke_bomb_steps(unsigned char difficulty)
{
    // @bug memory: an item without count words is read through null
    return item_count_words(ITEM_SMOKEBOM)[difficulty].first;
}
