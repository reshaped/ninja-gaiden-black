// unit_kind_effects_restart: ends and restarts the effects of a unit's kind,
// and does the additional clearing for CHAR_RYU and CHAR_E_RYU

#include "character/info.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/run.h"
#include "effect/unit.h"
#include "particle/list.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void ryu_effects_restart(Unit *unit);

void unit_kind_effects_restart(int index)
{
    effects_queued_late = 0;
    // @bug memory: UNITS selects every unit. this lookup reads one past the
    // array before checking that sentinel. a match for either Ryu kind also
    // writes past unit_held_effect_done in ryu_effects_restart
    if (units[index].family == UNIT_CHARACTER &&
        (units[index].kind == CHAR_RYU || units[index].kind == CHAR_E_RYU)) {
        ryu_effects_restart(&units[index]);
    }
    if (index != UNITS) {
        unit_kind_effects_end(&units[index], 0);
        unit_kind_effects_start(&units[index], 0);
    } else {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family != UNIT_NO_FAMILY) {
                unit_kind_effects_end(unit, 0);
                unit_kind_effects_start(unit, 0);
            }
        }
    }
}

void ryu_effects_restart(Unit *unit)
{
    CharacterInfo *info = &character_infos[unit->record];
    decals_reset();
    unit_held_effect_done[unit - units] = HELD_EFFECT_DONE;
    unit_effects_end(unit);
    particle_lists_remove_unit(unit);
    effects_end_between(EFFECT_FIRE_NINPO, CHAR_RYU, UNIT_CHARACTER);
    effects_end_between(EFFECT_KAEN_BALL, ITEM_NINPO_00, UNIT_ITEM);
    effects_end_between(EFFECT_KAEN_BALL, ITEM_KAEN_1, UNIT_ITEM);
    effects_end_between(EFFECT_KAEN_BALL, ITEM_KAEN_2, UNIT_ITEM);
    if (info->slot_items[0] != ITEM_BOKU &&
        info->slot_items[0] != ITEM_E_BOKU) {
        // @bug arithmetic: changing life from -1 to 0 keeps the particles alive
        // but makes particle_step divide by zero when computing alpha
        particle_list_set_kind_life(effect_weapon_overlay_particles,
                                    EFFECT_WEAPON_OVERLAY, 0);
    }
    effect_request(EFFECT_CHARGE_RISING, unit, 0, 0);
    effect_request(EFFECT_CHARGE_FULL, unit, 0, 0);
    for (int i = 0; i < UNITS; i++) {
        Unit *other = &units[i];
        if (other->family == UNIT_NO_FAMILY) {
            continue;
        }
        // @bug logic: these are item kinds, but the code doesn't test the
        // family. a character or an object whose kind has one of these numbers
        // restarts too
        //
        // @hack spelling: a chain of comparisons tests the kinds one by one. a
        // switch can list them
        if (other->kind == ITEM_KATANA || other->kind == ITEM_SKATA ||
            other->kind == ITEM_SABER || other->kind == ITEM_SSABE ||
            other->kind == ITEM_FLAIL || other->kind == ITEM_NCHAK ||
            other->kind == ITEM_HAMMER || other->kind == ITEM_ZANBA ||
            other->kind == ITEM_BOKU || other->kind == ITEM_BOKUX ||
            other->kind == ITEM_YOTO || other->kind == ITEM_YOTO2 ||
            other->kind == ITEM_YOTO_1 || other->kind == ITEM_YOTO_3 ||
            other->kind == ITEM_KOKU || other->kind == ITEM_ROD3 ||
            other->kind == ITEM_ROD2 || other->kind == ITEM_ROD ||
            other->kind == ITEM_E_KATA || other->kind == ITEM_E_SKATA ||
            other->kind == ITEM_E_SABER || other->kind == ITEM_E_SSABE ||
            other->kind == ITEM_E_FLAIL || other->kind == ITEM_E_FLAIL2 ||
            other->kind == ITEM_E_NCHAK || other->kind == ITEM_E_HAMMER ||
            other->kind == ITEM_E_HAMMER2 || other->kind == ITEM_E_ZANBA ||
            other->kind == ITEM_E_ZANBA2 || other->kind == ITEM_E_ZANBA3 ||
            other->kind == ITEM_E_BOKU || other->kind == ITEM_E_BOKUX ||
            other->kind == ITEM_E_YOTO || other->kind == ITEM_E_YOTO2 ||
            other->kind == ITEM_E_KOKU || other->kind == ITEM_E_ROD3 ||
            other->kind == ITEM_E_ROD2 || other->kind == ITEM_E_ROD) {
            unit_kind_effects_end(other, 0);
            unit_kind_effects_start(other, 0);
        }
    }
}
