// EFFECT_KAGE_PUFFS updates and particle emission

#include "effect/effect.h"
#include "effect/update.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "unit/unit.h"

#define EFFECT_KAGE_PUFFS_FADE_IN_STEPS 20
#define EFFECT_KAGE_PUFFS_LAST_STEPS 32 // no emission during the final steps

// the effect grows and fades in to 0.95. it stays so until a request gives it a
// life, and then fades out
void effect_kage_puffs_update(Effect *effect)
{
    bool gone = !effect->model || !effect->unit ||
                effect->unit->family == UNIT_NO_FAMILY || !effect->unit->model;
    if (gone) {
        effect_release(effect);
        return;
    }
    Unit *unit = effect->unit;
    if (effect->life < 0) {
        if (effect->age < EFFECT_KAGE_PUFFS_FADE_IN_STEPS) {
            if (effect->age % 6 == 0) {
                effect_kage_puffs_emit(unit, EFFECT_KAGE_PUFFS_DRAW_IN);
            }
            effect->kage_puffs.scale =
                effect->age * (1.0F / EFFECT_KAGE_PUFFS_FADE_IN_STEPS);
            effect->kage_puffs.alpha = effect->kage_puffs.scale;
        } else if (effect->age % 6 == 0) {
            effect_kage_puffs_emit(unit, 1);
        }
    } else {
        if (effect->age < effect->life - EFFECT_KAGE_PUFFS_LAST_STEPS &&
            effect->age % 3 == 0) {
            if (effect->kage_puffs.alpha > 0.7F) {
                effect_kage_puffs_emit(unit, EFFECT_KAGE_PUFFS_THROW_UP);
            } else {
                effect_kage_puffs_emit(unit, EFFECT_KAGE_PUFFS_DRAW_IN);
            }
        }
        effect->kage_puffs.alpha -= 0.04F;
    }
    effect->kage_puffs.turn += effect->kage_puffs.turn_step;
    LEVEL_CLAMP(effect->kage_puffs.scale);
    LEVEL_CLAMP(effect->kage_puffs.alpha);
}
