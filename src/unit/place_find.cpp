#include "character/info.h"
#include "item/info.h"
#include "object/info.h"
#include "unit/create.h"
#include "unit/unit.h"

bool unit_place_find(unsigned char family, unsigned short kind,
                     unsigned char number, unsigned char *index,
                     unsigned char *record)
{
    bool found = false;
    unsigned char i;
    for (i = 0; i < UNITS; i++) {
        if (family == units[i].family && kind == units[i].kind &&
            number == units[i].number) {
            found = true;
            break;
        }
    }
    if (!found) {
        for (i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_NO_FAMILY) {
                break;
            }
        }
    }
    if (i == UNITS) {
        return false;
    }
    unsigned char chosen;
    if (family == UNIT_CHARACTER) {
        if (found) {
            chosen = units[i].record;
        } else {
            for (chosen = 0; chosen < CHARACTERS; chosen++) {
                if (!character_infos[chosen].in_use) {
                    break;
                }
            }
        }
        if (chosen == CHARACTERS) {
            return false;
        }
    } else if (family == UNIT_OBJECT) {
        if (found) {
            chosen = units[i].record;
        } else {
            for (chosen = 0; chosen < OBJECTS; chosen++) {
                if (!object_infos[chosen].used) {
                    break;
                }
            }
        }
        if (chosen == OBJECTS) {
            return false;
        }
    } else if (family == UNIT_ITEM) {
        if (found) {
            chosen = units[i].record;
        } else {
            for (chosen = 0; chosen < ITEM_RECORDS; chosen++) {
                if (!item_infos[chosen].in_use) {
                    break;
                }
            }
        }
        if (chosen == ITEM_RECORDS) {
            return false;
        }
    } else {
        return false;
    }
    *index = i;
    *record = chosen;
    return true;
}

template <class Kind>
unsigned char unit_free_number(unsigned char family, Kind kind)
{
    unsigned char number = UNIT_FREE_NUMBER_FIRST;
    unsigned char tried;
    do {
        tried = number;
        for (int i = 0; i < UNITS; i++) {
            // @hack spelling: test UNIT_NO_FAMILY on every iteration instead of
            // returning UNIT_FREE_NUMBER_FIRST before the loop
            if (family != UNIT_NO_FAMILY && family == units[i].family &&
                kind == units[i].kind && number == units[i].number) {
                number++;
                break;
            }
        }
    } while (tried != number);
    return tried;
}

template unsigned char unit_free_number<unsigned short>(unsigned char family,
                                                        unsigned short kind);
