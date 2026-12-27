// use the owner's kind to find the rate in the player's file. combine that rate
// with the owner's keyed damage multiplier

#include "character/file.h"
#include "character/hand.h"
#include "character/keyed_record.h"
#include "character/state.h"
#include "item/table.h"
#include "unit/unit.h"

// first row matching the attacker and an equipped item supplies the multiplier
struct LossRate {
    unsigned short kind; // LOSS_RATES_END terminates the table
    unsigned short item_class; // or LOSS_RATE_ANY_ITEM
    float rate;
};

#define LOSS_RATES_TABLE 0 // in the player's UNIT_TABLES
#define LOSS_RATES_END 0xffff
#define LOSS_RATE_ANY_ITEM 0xffff // any item, or none

float unit_keyed_loss_rate(unsigned short owner, Unit *unit, int move,
                           int item_class);

float blow_loss_rate(unsigned short owner, Unit *unit, int move, int item_class)
{
    return unit_keyed_loss_rate(owner, unit, move, item_class) *
           unit_loss_rate(owner);
}

float unit_loss_rate(unsigned short index)
{
    float rate = 1.0F;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 1.0F;
    }
    LossRate *rates = 0;
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (tables) {
        rates = (LossRate *)tables[LOSS_RATES_TABLE];
    }
    LossRate *row = rates;
    if (!rates) {
        return 1.0F;
    }
    for (; row->kind != LOSS_RATES_END; row++) {
        if (unit->kind == row->kind &&
            (row->item_class == LOSS_RATE_ANY_ITEM ||
             unit_slot_item_with_class(unit, row->item_class) != ITEM_NONE)) {
            rate = row->rate;
            break;
        }
    }
    return rate;
}

float unit_keyed_loss_rate(unsigned short owner, Unit *unit, int move,
                           int item_class)
{
    float rate = 1.0F;
    Unit *owner_unit = character_in_range(owner);
    if (!owner_unit) {
        return 1.0F;
    }
    KeyedRecord *record = unit_keyed_record(owner_unit, KEYED_LOSS_RATE, move,
                                            0, item_class, unit->kind);
    if (record) {
        rate = record->rate;
    }
    return rate;
}
