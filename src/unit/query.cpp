#include "character/info.h"
#include "item/info.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

int unit_object_class(unsigned short index)
{
    int result = OBJECT_CLASS_NONE;
    // @hack redundant: index >= UNITS includes UNIT_NONE
    if (index == UNIT_NONE || index >= UNITS) {
        return OBJECT_CLASS_NONE;
    }
    switch (units[index].family) {
    case UNIT_OBJECT:
        switch (units[index].kind) {
        case SOBJ_POLE:
        case SOBJ_POLE_HIT:
            result = OBJECT_CLASS_POLE;
            break;
        case SOBJ_GL_WIRE_HIT_P:
        case SOBJ_GL_WIRE_HIT_1:
        case SOBJ_GL_WIRE_HIT_4:
            result = OBJECT_CLASS_WIRE;
            break;
        }
        break;
    }
    return result;
}

unsigned char unit_side(unsigned short index)
{
    unsigned char result = SIDE_NEUTRAL;
    if (index >= UNITS) {
        return result;
    }
    switch (units[index].family) {
    case UNIT_CHARACTER:
        result = character_infos[units[index].record].side;
        break;
    case UNIT_ITEM:
        result = item_infos[units[index].record].side;
        break;
    }
    return result;
}

unsigned char unit_carrier_before_last(unsigned short index)
{
    if (index >= UNITS) {
        return UNIT_NONE;
    }
    if (units[index].family == UNIT_NO_FAMILY) {
        return UNIT_NONE;
    }
    return units[index].carrier_before_last;
}
