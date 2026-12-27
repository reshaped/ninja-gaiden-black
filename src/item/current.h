// item_unit_select and the update loop set the current item, its record and the
// corresponding info and state
#ifndef ITEM_CURRENT_H
#define ITEM_CURRENT_H

struct ItemInfo;
struct ItemState;
struct Unit;

#ifdef __cplusplus
extern "C" {
#endif
extern unsigned char item_current_index; // UNITS for none
extern struct Unit *item_current_unit;
extern unsigned char item_current_record; // ITEM_RECORDS for none
extern struct ItemInfo *item_current_info;
extern struct ItemState *item_current_state;
#ifdef __cplusplus
}
#endif

#endif
