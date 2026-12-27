// cutscenes identify units by kind and number

#include "character/info.h"
#include "game/world.h"
#include "object/info.h"
#include "save/watched_totals.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

bool unit_create_character_by_keys(Unit *from, CharacterInfo *from_info)
{
    // @hack redundant: unit_place_find sets both outputs before their first use
    unsigned char index = 0;
    unsigned char record = 0;
    // @hack redundant: the UNIT_CHARACTER check already excludes UNIT_NO_FAMILY
    if (!from || !from_info || from->family == UNIT_NO_FAMILY ||
        from->family != UNIT_CHARACTER) {
        return false;
    }
    from->kind = unit_kind_remap(UNIT_CHARACTER, from->kind);
    if (unit_place_find(UNIT_CHARACTER, from->kind, from->number, &index,
                        &record)) {
        from->record = record;
        unit_create_character(index, from, from_info);
        CharacterInfo *info = &character_infos[record];
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            info->slot_items[i] = from_info->slot_items[i];
        }
        // @hack spelling: subtract character_infos instead of testing record ==
        // 0
        if (info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
        }
        unit_character_items_equip(index);
    }
    return false;
}

bool unit_object_move_set(unsigned short kind, unsigned char number,
                          unsigned short move)
{
    unsigned char index =
        unit_find(UNIT_OBJECT, unit_kind_remap(UNIT_OBJECT, kind), number);
    if (index >= UNITS) {
        return false;
    }
    Unit *unit = &units[index];
    unit->start_move = move;
    unit_update_object(unit, &object_infos[unit->record]);
    return true;
}

bool unit_remove_character_by_keys(unsigned short kind, unsigned char number)
{
    unsigned short remapped = unit_kind_remap(UNIT_CHARACTER, kind);
    if (remapped == EVERY_CHARACTER) {
        // @hack spelling: advance a pointer alongside i instead of using
        // units[i]
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_CHARACTER) {
                unit_remove_character(i, unit);
            }
        }
        return true;
    }
    unsigned char index = unit_find(UNIT_CHARACTER, remapped, number);
    if (index >= UNITS) {
        return false;
    }
    unit_remove_character(index, &units[index]);
    return true;
}
