#include "file/loaded.h"
#include "item/category.h"
#include "item/file.h"
#include "item/table.h"

static inline ItemCategory *item_category_record_int(int category)
{
    ItemCategoryFile *file = ITEM_CATEGORY_FILE;
    int offset = ((int *)((char *)file + file->categories_offset))[category];
    if (!offset) {
        return 0;
    }
    return (ItemCategory *)((char *)file + offset);
}

ItemAttachment *item_attachments(int id)
{
    return (ItemAttachment *)item_file_table(id, ITEM_FILE_ATTACHMENTS);
}

void *item_aim_table(int id)
{
    return item_file_table(id, ITEM_FILE_AIM);
}

ItemParameters *item_parameters(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = 0;
    if (!file) {
        return 0;
    }
    if (file->offsets[ITEM_FILE_PARAMETERS]) {
        parameters = (ItemParameters *)((char *)file +
                                        file->offsets[ITEM_FILE_PARAMETERS]);
    }
    return parameters;
}

unsigned char *item_carrierless_moves(int id)
{
    return (unsigned char *)item_file_table(id, ITEM_FILE_CARRIERLESS);
}

unsigned short *item_owner_moves(int id)
{
    return (unsigned short *)item_file_table(id, ITEM_FILE_OWNER_MOVES);
}

ItemWordPair *item_move_words(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = item_file_parameters(file);
    if (!parameters) {
        return 0;
    }
    return (ItemWordPair *)((char *)file + parameters->move_words_offset);
}

ItemWordPair *item_count_words(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = item_file_parameters(file);
    ItemWordPair *words = 0;
    if (!parameters) {
        return 0;
    }
    if (parameters->count_words_offset) {
        words = (ItemWordPair *)((char *)file + parameters->count_words_offset);
    }
    return words;
}

ItemDamageFalloff *item_falloffs(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = item_file_parameters(file);
    ItemDamageFalloff *falloffs = 0;
    if (!parameters) {
        return 0;
    }
    if (parameters->falloffs_offset) {
        falloffs =
            (ItemDamageFalloff *)((char *)file + parameters->falloffs_offset);
    }
    return falloffs;
}

ItemLevelScale *item_level_scales(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = item_file_parameters(file);
    ItemLevelScale *scales = 0;
    if (!parameters) {
        return 0;
    }
    if (parameters->level_scales_offset) {
        scales =
            (ItemLevelScale *)((char *)file + parameters->level_scales_offset);
    }
    return scales;
}

ItemShareScale *item_share_scales(int id)
{
    ItemFile *file = item_file(id);
    ItemParameters *parameters = item_file_parameters(file);
    ItemShareScale *scales = 0;
    if (!parameters) {
        return 0;
    }
    if (parameters->share_scales_offset) {
        scales =
            (ItemShareScale *)((char *)file + parameters->share_scales_offset);
    }
    return scales;
}

void *item_data(int id)
{
    void *data;
    Item *item = item_for(id);
    if (!item) {
        data = 0;
    } else {
        int offset = item->data_offset;
        data = 0;
        if (offset) {
            data = (char *)loaded_files[LOADED_ITEM_TABLE].data + offset;
        }
    }
    return data;
}

unsigned char item_count_limit(int id)
{
    Item *item = item_for(id);
    if (!item) {
        return 0;
    }
    return item->count_limit;
}

ItemMove *item_category_moves(int category)
{
    ItemMove *moves;
    ItemCategory *record = item_category_record_int(category);
    if (!record) {
        moves = 0;
    } else {
        int offset = record->moves_offset;
        moves = 0;
        if (offset) {
            moves = (ItemMove *)((char *)ITEM_CATEGORY_FILE + offset);
        }
    }
    return moves;
}
