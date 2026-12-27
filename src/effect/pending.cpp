// delayed effect requests

#include "effect/kinds.h"
#include "effect/effect.h"
#include "effect/hit.h"
#include "effect/pending.h"
#include "effect/request.h"
#include "effect/slot.h"
#include "effect/start.h"
#include "particle/emit.h"
#include "particle/spray.h"
#include "unit/kinds.h"
#include "unit/unit.h"

bool pending_effect_add(unsigned char kind, Unit *unit, unsigned char on,
                        int delay, void *data)
{
    int i;
    PendingEffect *pending;
    for (i = 0, pending = pending_effects; i < PENDING_EFFECTS;
         i++, pending++) {
        if (pending->used != 1) {
            break;
        }
    }
    if (i >= PENDING_EFFECTS) {
        return false;
    }
    pending->kind = kind;
    pending->on = on;
    pending->used = 1;
    pending->unit = unit;
    if (data) {
        const int *words = (const int *)data;
        pending->words[0] = words[0];
        pending->words[1] = words[1];
    }
    pending->delay = delay;
    pending->waited = 0;
    pending->data = data;
    return true;
}

void pending_effects_run(void)
{
    PendingEffect *pending = pending_effects;
    for (int i = 0; i < PENDING_EFFECTS; i++, pending++) {
        if (pending->used != 1) {
            continue;
        }
        if (++pending->waited <= pending->delay) {
            continue;
        }
        switch (pending->kind) {
        // for this kind and the next, words[0] is a part of the unit, and
        // words[1] the level, or the count of rings
        case EFFECT_SURFACE_SPRAY: {
            Unit *unit = pending->unit;
            // @hack link: spell out the test for a unit in sight here and in
            // units_near_camera_splash. a shared inline function changes the
            // code in both
            if (unit->family != UNIT_NO_FAMILY && unit->shown == 1 &&
                unit->sounds_and_effects_off != 1 &&
                !(unit->alpha < EFFECT_ALPHA_LEAST)) {
                switch (unit->kind) {
                case CHAR_YOKU:
                case CHAR_KASEK:
                case CHAR_FURAU:
                case CHAR_HYUDO:
                case CHAR_KAS_F:
                case CHAR_S_KOT:
                case CHAR_KOT_B:
                case CHAR_DINO:
                    effect_outward_puffs_emit_rings(pending->words[1], unit,
                                                    pending->words[0]);
                    break;
                default:
                    unit_spray_emit(unit, pending->words[0], pending->words[1]);
                    break;
                }
            }
            break;
        }
        case EFFECT_SURFACE_SPLASH:
            effect_water_drops_emit_puff(pending->unit, pending->words[1],
                                         pending->words[0]);
            break;
        case EFFECT_SLASH_HAZE:
            effect_start(EFFECT_SLASH_HAZE, pending->unit, 0, 0);
            break;
        case EFFECT_VELOCITY_ALIGNED:
            effect_start(EFFECT_VELOCITY_ALIGNED, pending->unit, pending->data,
                         1);
            break;
        case EFFECT_PARRY:
        case EFFECT_FULL_PARRY:
        case EFFECT_SMALL_PARRY:
        case EFFECT_OFFSET_PARRY:
        case EFFECT_TALLIED_PARRY:
        case EFFECT_SMALL_TALLIED_PARRY:
        case EFFECT_OFFSET_TALLIED_PARRY:
            parry_effect_start(pending->unit, pending->kind,
                               (Unit *)pending->data);
            break;
        case EFFECT_HOLD_EFFECTS:
            effect_slot_start(EFFECT_HOLD_EFFECTS, 5, 0, 0, 0);
            break;
        case EFFECT_HEAVY_HIT:
            effect_slot_start(EFFECT_HOLD_EFFECTS, 12, 0, 0, 0);
            // fall through
        case EFFECT_SHADE_FLASH:
            effect_slot_start(EFFECT_SHADE_FLASH, 16, 1, 0, 0);
            break;
        case EFFECT_OVERLAY_ON_UNIT: {
            EffectOverlayOnUnitRequest overlay;
            overlay.frames = 2;
            overlay.scale = 0.9F;
            effect_request(EFFECT_OVERLAY_ON_UNIT, pending->unit, &overlay, 1);
            break;
        }
        case EFFECT_WHITE_FLASH:
            effect_slot_start(EFFECT_WHITE_FLASH, 16, 1, 0, 0);
            break;
        case EFFECT_RED_FLASH:
            effect_slot_start(EFFECT_RED_FLASH, 16, 1, 0, 0);
            break;
        case EFFECT_TRACER:
            effect_tracer_emit(pending->unit);
            break;
        case EFFECT_FURAU_ICE:
            effect_request(EFFECT_FURAU_ICE, pending->unit, &pending->words[0],
                           1);
            break;
        case EFFECT_UFO:
            effect_request(EFFECT_UFO, pending->unit, &pending->words[0], 1);
            break;
        }
        pending->used = 0;
        pending->waited = 0;
        pending->delay = 0;
    }
}
