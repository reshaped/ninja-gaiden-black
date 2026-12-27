// Unit.record indexes the item's side and damage data
#ifndef ITEM_INFO_H
#define ITEM_INFO_H

#define ITEM_RECORDS 32 // number of item info and state records

typedef struct ItemInfo {
    unsigned char in_use;
    unsigned char side; // hits ignore characters on this side
    // saved for recreating the unit
    unsigned char info_byte;
    // its model's count of parts, until a script sets it
    unsigned char part_count;
    unsigned short damage; // what a hit deals, before damage_scale
    char pad_6[2];
    float damage_scale;
} ItemInfo;

#ifdef __cplusplus
extern "C" {
#endif
extern struct ItemInfo item_infos[ITEM_RECORDS];
#ifdef __cplusplus
}

// mark the record unused
inline void item_info_clear(ItemInfo *info)
{
    info->in_use = 0;
    info->side = 0;
    info->info_byte = 0;
    info->damage = 0;
    info->damage_scale = 1.0F;
    info->part_count = 0;
}
#endif

#endif
