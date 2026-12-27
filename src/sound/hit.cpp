// the attacker and target determine the hit sound. it plays at the target
// unless unplaced_hit_kinds disables positioning

#include "character/info.h"
#include "character/move.h"
#include "file/loaded.h"
#include "item/table.h"
#include "sound/play.h"
#include "sound/table.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// arrows hitting these character kinds play without a unit or position
#define UNPLACED_HIT_KINDS_END 0xffff
unsigned short unplaced_hit_kinds[5] = {
#include "sound/hit/unplaced_hit_kinds.inc"
};

// play the sound of a blow on unit, and return it, or SOUND_NONE. it comes from
// the lists of unit's kind for table, or else from the sound table's picks
int hit_sound_table_play(int table, Unit *unit, Unit *owner,
                         unsigned char striker_family,
                         unsigned short striker_kind,
                         unsigned short striker_move, int cut)
{
    int sound = SOUND_NONE;
    int index;
    unsigned short weapon;
    unsigned short owner_family;
    unsigned short owner_kind;
    KindSoundList *list;
    // @hack spelling: each arm searches the lists itself. one search before the
    // test, for the lists whose table is table, can serve every arm
    if (table == HIT_SOUNDS_STRUCK) {
        list = kind_sound_lists();
        int more = 1;
        owner_family = UNIT_NO_FAMILY;
        owner_kind = SOUND_NO_KIND;
        if (owner) {
            owner_family = owner->family;
            owner_kind = owner->kind;
        }
        weapon = ITEM_HAND;
        if (striker_family == UNIT_ITEM) {
            weapon = striker_kind;
        }
        index = unit - units;
        int i = 0;
        while (more) {
            if (list->kind == KIND_SOUNDS_END) {
                more = 0;
            }
            if (unit->kind == list->kind && list->table == HIT_SOUNDS_STRUCK) {
                unsigned char category = item_category(weapon);
                // @hack spelling: kind_sound_lists()[i] appears here and in the
                // search for HIT_SOUNDS_PARRIED. list can replace both
                KindSound *entry = kind_sounds_at(kind_sound_lists()[i].sounds);
                while (!(entry->kind == KIND_SOUND_ANY &&
                         entry->value == KIND_SOUNDS_END_VALUE)) {
                    if ((owner_family == UNIT_CHARACTER &&
                         owner_kind == entry->kind) ||
                        entry->kind == KIND_SOUND_ANY) {
                        if (entry->match == KIND_SOUND_BY_CATEGORY &&
                                entry->value == category ||
                            entry->match == KIND_SOUND_BY_KIND &&
                                entry->value == weapon ||
                            entry->match == KIND_SOUND_ALWAYS) {
                            sound =
                                sound_pick(entry->sound, entry->mode, index);
                            more = 0;
                            break;
                        }
                    }
                    entry++;
                }
            }
            list++;
            i++;
        }
        // choose a table by weapon, or by striker class for a bare hand. index
        // it by the victim's class
        if (sound == SOUND_NONE) {
            SoundTable *sound_table = SOUND_TABLE;
            if (weapon == ITEM_HAND) {
                // @bug memory: an unowned hit can leave owner null. moves
                // without a class and non-item strikers dereference it here and
                // in HIT_SOUNDS_PARRIED
                if (sound_move_classes()[striker_move] == SOUND_CLASS_NONE &&
                    owner->family == UNIT_CHARACTER) {
                    weapon = character_infos[owner->record].slot_items[0];
                }
            }
            if (weapon == ITEM_HAND) {
                int striker_class;
                if (striker_family == UNIT_ITEM) {
                    striker_class = sound_move_classes()[striker_move];
                    if (striker_class == SOUND_CLASS_NONE) {
                        striker_class = 0;
                    }
                } else {
                    striker_class = sound_table_bytes(
                        sound_table, sound_table->kind_classes)[owner->kind];
                }
                int *lists = (int *)sound_table_bytes(
                    sound_table, sound_table->picks_by_striker_class);
                if (!lists[striker_class]) {
                    goto done;
                }
                SoundPick *picks =
                    (SoundPick *)((char *)sound_table + lists[striker_class]);
                // @hack redundant: the valid table and nonzero offset already
                // give a non-null picks pointer
                if (!picks) {
                    goto done;
                }
                int unit_class = sound_table_bytes(
                    sound_table, sound_table->kind_classes)[unit->kind];
                sound = sound_pick(picks[unit_class].sound,
                                   picks[unit_class].mode, index);
            } else {
                if (sound_pick_table_by_weapon()->count <= weapon) {
                    goto done;
                }
                SoundPick *picks = sound_picks_by_weapon(weapon);
                if (!picks) {
                    goto done;
                }
                int unit_class = sound_kind_class(unit->kind);
                sound = sound_pick(picks[unit_class].sound,
                                   picks[unit_class].mode, index);
            }
        }
    } else {
        list = kind_sound_lists();
        int more = 1;
        owner_family = UNIT_NO_FAMILY;
        owner_kind = SOUND_NO_KIND;
        if (owner) {
            owner_family = owner->family;
            owner_kind = owner->kind;
        }
        weapon = ITEM_HAND;
        if (striker_family == UNIT_ITEM) {
            weapon = striker_kind;
        }
        index = unit - units;
        int i = 0;
        while (more) {
            if (list->kind == KIND_SOUNDS_END) {
                more = 0;
            }
            if (unit->kind == list->kind && list->table == HIT_SOUNDS_PARRIED) {
                unsigned char category = item_category(weapon);
                KindSound *entry = kind_sounds_at(kind_sound_lists()[i].sounds);
                while (!(entry->kind == KIND_SOUND_ANY &&
                         entry->value == KIND_SOUNDS_END_VALUE)) {
                    if ((owner_family == UNIT_CHARACTER &&
                         owner_kind == entry->kind) ||
                        entry->kind == KIND_SOUND_ANY) {
                        if (entry->match == KIND_SOUND_BY_CATEGORY &&
                                entry->value == category ||
                            entry->match == KIND_SOUND_BY_KIND &&
                                entry->value == weapon ||
                            entry->match == KIND_SOUND_ALWAYS) {
                            sound =
                                sound_pick(entry->sound, entry->mode, index);
                            more = 0;
                            break;
                        }
                    }
                    entry++;
                }
            }
            list++;
            i++;
        }
        // choose by the victim's weapon or class, then index by striker class
        if (sound == SOUND_NONE) {
            SoundTable *sound_table = SOUND_TABLE;
            int striker_class;
            if (striker_family == UNIT_ITEM) {
                if (striker_kind == ITEM_HAND) {
                    striker_class = sound_move_classes()[striker_move];
                    if (striker_class == SOUND_CLASS_NONE) {
                        if (owner->family == UNIT_CHARACTER) {
                            striker_class = sound_weapon_class(
                                character_infos[owner->record].slot_items[0]);
                        } else {
                            striker_class = 0;
                        }
                    }
                } else {
                    striker_class = sound_weapon_class(striker_kind);
                }
            } else {
                striker_class = sound_table_bytes(
                    sound_table, sound_table->kind_classes)[owner->kind];
            }
            // @hack redundant: index set again to unit - units
            index = unit - units;
            unsigned short unit_weapon = ITEM_NONE;
            if (unit->family == UNIT_CHARACTER) {
                unit_weapon = character_infos[unit->record].slot_items[0];
            }
            if (unit_weapon != ITEM_NONE) {
                if (sound_pick_table_by_struck_weapon()->count <= unit_weapon) {
                    goto done;
                }
                SoundPick *picks = sound_picks_by_struck_weapon(unit_weapon);
                if (picks) {
                    sound = sound_pick(picks[striker_class].sound,
                                       picks[striker_class].mode, index);
                } else {
                    int unit_class = sound_kind_class(unit->kind);
                    picks = sound_picks_by_kind_class(unit_class);
                    sound = sound_pick(picks[striker_class].sound,
                                       picks[striker_class].mode, index);
                }
            } else {
                int unit_class = sound_kind_class(unit->kind);
                SoundPick *picks = sound_picks_by_kind_class(unit_class);
                sound = sound_pick(picks[striker_class].sound,
                                   picks[striker_class].mode, index);
            }
        }
    }
    if (sound == SOUND_NONE) {
        goto done;
    }
    if (cut) {
        channels_stop_unit_hits(index);
    }
    if (unit->family == UNIT_CHARACTER && striker_family == UNIT_ITEM &&
        item_category(weapon) == ITEM_CATEGORY_ARW) {
        int i = 0;
        while (unplaced_hit_kinds[i] != UNPLACED_HIT_KINDS_END) {
            if (unit->kind == unplaced_hit_kinds[i]) {
                goto unplaced;
            }
            i++;
        }
    }
    sound_start(sound, index, 0, &units[index].positions[0]);
    return sound;
unplaced:
    if (sound != SOUND_NONE) {
        if ((unsigned int)sound >= SOUND_STREAM) {
            stream_sound_play(sound - SOUND_STREAM, 0);
            return sound;
        }
        bank_sound_start(sound, SOUND_NO_UNIT);
    }
done:
    // @hack redundant: a barrier before the last return
    _WriteBarrier();
    return sound;
}

int unit_hit_sound_play(Unit *unit, Unit *striker, Unit *owner, int table,
                        int cut)
{
    int sound = SOUND_NONE;
    if (unit && striker) {
        sound = hit_sound_table_play(table, unit, owner, striker->family,
                                     striker->kind, striker->move, cut);
        int index = unit - units;
        if (sound != SOUND_NONE) {
            unit_hit_sounds[index].family = unit->family;
            if (owner) {
                unit_hit_sounds[index].owner_family = owner->family;
                unit_hit_sounds[index].owner = owner - units;
                unit_hit_sounds[index].owner_kind = owner->kind;
            } else {
                unit_hit_sounds[index].owner_family = UNIT_NO_FAMILY;
                unit_hit_sounds[index].owner = SOUND_NO_UNIT;
                unit_hit_sounds[index].owner_kind = SOUND_NO_KIND;
            }
            unit_hit_sounds[index].striker_family = striker->family;
            unit_hit_sounds[index].kind = unit->kind;
            unit_hit_sounds[index].striker_kind = striker->kind;
            unit_hit_sounds[index].striker_move = striker->move;
        } else {
            unit_hit_sounds[index].family = UNIT_NO_FAMILY;
            unit_hit_sounds[index].owner_family = UNIT_NO_FAMILY;
            unit_hit_sounds[index].striker_family = UNIT_NO_FAMILY;
            unit_hit_sounds[index].owner = SOUND_NO_UNIT;
            unit_hit_sounds[index].kind = SOUND_NO_KIND;
            unit_hit_sounds[index].owner_kind = SOUND_NO_KIND;
            unit_hit_sounds[index].striker_kind = SOUND_NO_KIND;
            unit_hit_sounds[index].striker_move = MOVE_NONE;
        }
    }
    return sound;
}

int unit_hit_sound_replay(int unit)
{
    int sound = SOUND_NONE;
    int owner;
    if (unit < UNITS && (owner = unit_hit_sounds[unit].owner) < UNITS &&
        units[unit].family == unit_hit_sounds[unit].family &&
        units[unit].kind == unit_hit_sounds[unit].kind &&
        units[owner].family == unit_hit_sounds[unit].owner_family &&
        units[owner].kind == unit_hit_sounds[unit].owner_kind) {
        sound =
            hit_sound_table_play(HIT_SOUNDS_STRUCK, &units[unit], &units[owner],
                                 unit_hit_sounds[unit].striker_family,
                                 unit_hit_sounds[unit].striker_kind,
                                 unit_hit_sounds[unit].striker_move, 1);
    }
    return sound;
}
