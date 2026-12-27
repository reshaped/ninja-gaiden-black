#include "game/world.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "unit/place.h"
#include "unit/saved.h"
#include "unit/unit.h"

// @bug logic: a unit out of play or without a room leaves the position alone. a
// reused entry then gives unit_saved_place_take the position of the unit that
// had it before
static inline void saved_unit_place_position_set(SavedUnitPlace *entry,
                                                 Unit *unit)
{
    if (unit) {
        Vector position;
        if (unit_room_point(unit, &position.x)) {
            entry->position = position;
        }
    }
}

bool unit_saved_move_take(Unit *unit)
{
    unsigned char family = unit->family;
    SavedUnitList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_LISTS; i++) {
        list = &saved_game.saved_units[i];
        if (family == list->family && unit->kind == list->kind) {
            break;
        }
    }
    if (i < SAVED_UNIT_LISTS) {
        SavedUnit *entry;
        int j;
        for (j = 0; j < SAVED_UNITS; j++) {
            entry = &list->units[j];
            if (entry->used && unit->number == entry->number) {
                break;
            }
        }
        if (j < SAVED_UNITS) {
            unsigned short move = entry->start_move;
            if (move == UNIT_NOT_PLACED) {
                return false;
            }
            if (family == UNIT_CHARACTER) {
                move |= UNIT_START_SLOT;
            }
            unit->start_move = move;
        }
    }
    return true;
}

bool unit_saved_place_take(Unit *unit)
{
    unsigned char family = unit->family;
    SavedUnitPlaceList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        list = &saved_game.saved_unit_places[i];
        if (family == list->family && unit->kind == list->kind) {
            break;
        }
    }
    if (i < SAVED_UNIT_PLACE_LISTS) {
        SavedUnitPlace *entry;
        int j;
        for (j = 0; j < SAVED_UNIT_PLACES; j++) {
            entry = &list->units[j];
            if (entry->used && unit->number == entry->number) {
                break;
            }
        }
        if (j < SAVED_UNIT_PLACES) {
            unsigned short move = entry->start_move;
            if (move == UNIT_NOT_PLACED) {
                return false;
            }
            if (family == UNIT_CHARACTER) {
                move |= UNIT_START_SLOT;
            }
            unit->start_move = move;
            unit->positions[0] = entry->position;
            unit_position_to_world(unit);
        }
    }
    return true;
}

void saved_unit_set(unsigned char family, unsigned short kind,
                    unsigned char number, unsigned short move)
{
    if (family == UNIT_NO_FAMILY) {
        return;
    }
    int free_list = SAVED_UNIT_LISTS;
    SavedUnitList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_LISTS; i++) {
        list = &saved_game.saved_units[i];
        if (free_list == SAVED_UNIT_LISTS && list->family == UNIT_NO_FAMILY) {
            free_list = i;
        } else if (family == list->family && kind == list->kind) {
            break;
        }
    }
    if (i >= SAVED_UNIT_LISTS) {
        if (free_list < SAVED_UNIT_LISTS) {
            list = &saved_game.saved_units[free_list];
            list->family = family;
            list->kind = kind;
            list->units[0].used = 1;
            list->units[0].number = number;
            list->units[0].start_move = move;
            for (int j = 1; j < SAVED_UNITS; j++) {
                list->units[j].used = 0;
            }
        }
        return;
    }
    int free_entry = SAVED_UNITS;
    int j;
    for (j = 0; j < SAVED_UNITS; j++) {
        SavedUnit *entry = &list->units[j];
        if (free_entry == SAVED_UNITS && !entry->used) {
            free_entry = j;
        } else if (entry->used && number == entry->number) {
            entry->start_move = move;
            break;
        }
    }
    if (j >= SAVED_UNITS && free_entry < SAVED_UNITS) {
        list->units[free_entry].used = 1;
        list->units[free_entry].number = number;
        list->units[free_entry].start_move = move;
    }
}

void saved_unit_place_set(unsigned char family, unsigned short kind,
                          unsigned char number, unsigned short move)
{
    unsigned char index = unit_find(family, kind, number);
    Unit *unit = 0;
    if (family == UNIT_NO_FAMILY) {
        return;
    }
    if (index < UNITS) {
        unit = &units[index];
        // @hack redundant: unit_find already checked family
        if (unit->family == UNIT_NO_FAMILY) {
            unit = 0;
        }
    }
    SavedUnitPlaceList *list;
    int free_list = SAVED_UNIT_PLACE_LISTS;
    int i;
    for (i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        list = &saved_game.saved_unit_places[i];
        if (free_list == SAVED_UNIT_PLACE_LISTS &&
            list->family == UNIT_NO_FAMILY) {
            free_list = i;
        } else if (family == list->family && kind == list->kind) {
            break;
        }
    }
    if (i >= SAVED_UNIT_PLACE_LISTS) {
        if (free_list < SAVED_UNIT_PLACE_LISTS) {
            list = &saved_game.saved_unit_places[free_list];
            list->family = family;
            list->kind = kind;
            list->units[0].used = 1;
            list->units[0].number = number;
            list->units[0].start_move = move;
            saved_unit_place_position_set(&list->units[0], unit);
            for (int j = 1; j < SAVED_UNIT_PLACES; j++) {
                list->units[j].used = 0;
            }
        }
        return;
    }
    int free_entry = SAVED_UNIT_PLACES;
    SavedUnitPlace *entry;
    int j;
    for (j = 0; j < SAVED_UNIT_PLACES; j++) {
        entry = &list->units[j];
        if (free_entry == SAVED_UNIT_PLACES && !entry->used) {
            free_entry = j;
        } else if (entry->used && number == entry->number) {
            entry->start_move = move;
            saved_unit_place_position_set(entry, unit);
            break;
        }
    }
    if (j >= SAVED_UNIT_PLACES && free_entry < SAVED_UNIT_PLACES) {
        entry = &list->units[free_entry];
        entry->used = 1;
        entry->number = number;
        entry->start_move = move;
        saved_unit_place_position_set(entry, unit);
    }
}

void saved_unit_forget(unsigned char family, unsigned short kind,
                       unsigned char number)
{
    if (family == UNIT_NO_FAMILY) {
        return;
    }
    SavedUnitList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_LISTS; i++) {
        list = &saved_game.saved_units[i];
        if (family == list->family && kind == list->kind) {
            break;
        }
    }
    if (i < SAVED_UNIT_LISTS) {
        bool forgotten = false;
        int j;
        for (j = 0; j < SAVED_UNITS; j++) {
            SavedUnit *entry = &list->units[j];
            if (entry->used && number == entry->number) {
                entry->used = 0;
                forgotten = true;
            }
        }
        if (forgotten) {
            for (j = 0; j < SAVED_UNITS; j++) {
                if (list->units[j].used == 1) {
                    break;
                }
            }
            if (j >= SAVED_UNITS) {
                list->family = UNIT_NO_FAMILY;
            }
        }
    }
}

void saved_unit_place_forget(unsigned char family, unsigned short kind,
                             unsigned char number)
{
    if (family == UNIT_NO_FAMILY) {
        return;
    }
    SavedUnitPlaceList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        list = &saved_game.saved_unit_places[i];
        if (family == list->family && kind == list->kind) {
            break;
        }
    }
    if (i < SAVED_UNIT_PLACE_LISTS) {
        bool forgotten = false;
        int j;
        for (j = 0; j < SAVED_UNIT_PLACES; j++) {
            SavedUnitPlace *entry = &list->units[j];
            if (entry->used && number == entry->number) {
                entry->used = 0;
                forgotten = true;
            }
        }
        if (forgotten) {
            for (j = 0; j < SAVED_UNIT_PLACES; j++) {
                if (list->units[j].used == 1) {
                    break;
                }
            }
            if (j >= SAVED_UNIT_PLACES) {
                list->family = UNIT_NO_FAMILY;
            }
        }
    }
}

void unit_saved_place_keep(Unit *unit)
{
    unsigned char family = unit->family;
    SavedUnitPlaceList *list;
    int i;
    for (i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        list = &saved_game.saved_unit_places[i];
        if (family == list->family && unit->kind == list->kind) {
            break;
        }
    }
    if (i < SAVED_UNIT_PLACE_LISTS) {
        SavedUnitPlace *entry;
        int j;
        for (j = 0; j < SAVED_UNIT_PLACES; j++) {
            entry = &list->units[j];
            if (entry->used && unit->number == entry->number) {
                break;
            }
        }
        if (j < SAVED_UNIT_PLACES) {
            Vector position;
            if (unit_room_point(unit, &position.x)) {
                entry->position = position;
            }
        }
    }
}
