#include "file/loaded.h"
#include "item/table.h"

// item_words, but for an item of ITEM_CATEGORY_WORD_LIST alone
static inline unsigned short *item_list_words(int id)
{
    unsigned short *words;
    ItemWordList *list = (ItemWordList *)item_data(id);
    if (!list) {
        words = 0;
    } else {
        int offset = list->words_offset;
        words = 0;
        if (offset) {
            words = (unsigned short *)((char *)loaded_files[LOADED_ITEM_TABLE]
                                           .data +
                                       offset);
        }
    }
    return words;
}

ItemWordList *item_word_list(unsigned short id)
{
    ItemWordList *list = 0;
    if (item_category(id) == ITEM_CATEGORY_WORD_LIST) {
        list = (ItemWordList *)item_data(id);
    }
    return list;
}

unsigned short *item_words(unsigned short id)
{
    unsigned short *words = 0;
    if (item_category(id) == ITEM_CATEGORY_WORD_LIST) {
        words = item_list_words(id);
    }
    return words;
}

unsigned short item_with_word(int word)
{
    if (word == ITEM_WORD_NONE) {
        return ITEM_NONE;
    }
    int id;
    for (id = 0; item_count > id; id++) {
        if (item_category(id) != ITEM_CATEGORY_WORD_LIST) {
            continue;
        }
        ItemWordList *list = (ItemWordList *)item_data(id);
        // @hack redundant: item_list_words finds the data again, though
        // list->words_offset is at hand
        unsigned short *words = item_list_words(id);
        if (!list || !words) {
            continue;
        }
        int i;
        for (i = 0; list->count > i; i++) {
            if (word == words[i]) {
                break;
            }
        }
        if (list->count > i && word == words[i]) {
            break;
        }
    }
    return id;
}
