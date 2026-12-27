// scene commands and snapshot restoration create objects and items from
// templates. reject null arguments and the wrong family. apply unit_kind_remap
// to the template's kind before creation
#ifndef SCENE_MAKE_H
#define SCENE_MAKE_H

#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// @hack spelling: 0 == unit and 0 == info spell out !unit and !info
//
// @hack redundant: the UNIT_OBJECT test alone covers the UNIT_NO_FAMILY case
inline void scene_object_make(Unit *unit, ObjectInfo *info)
{
    if (0 == unit || 0 == info) {
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        return;
    }
    if (unit->family == UNIT_OBJECT) {
        unit->kind = unit_kind_remap(UNIT_OBJECT, unit->kind);
        unit_create_object(unit, info);
    }
}

// @hack spelling: 0 == unit and 0 == info spell out !unit and !info
//
// @hack redundant: the UNIT_ITEM test alone covers the UNIT_NO_FAMILY case
inline void scene_item_make(Unit *unit, ItemInfo *info)
{
    if (0 == unit || 0 == info) {
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        return;
    }
    if (unit->family == UNIT_ITEM) {
        unit->kind = unit_kind_remap(UNIT_ITEM, unit->kind);
        unit_create_item(unit, info);
    }
}

#endif
