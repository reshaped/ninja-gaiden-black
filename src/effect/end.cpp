// find, count and end effects by kind, unit and state, and take one for its
// vectors

#include "effect/effect.h"
#include "unit/unit.h"

void effects_end_on_unit(unsigned char kind, Unit *unit)
{
    if (!unit || kind >= EFFECT_NO_KIND) {
        return;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind &&
            (effect->unit == unit || effect->other == unit)) {
            effect_release(effect);
        }
    }
}

void effects_end_between(unsigned char kind, unsigned short unit_kind,
                         unsigned char family)
{
    if (kind >= EFFECT_NO_KIND) {
        return;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind && effect->unit &&
            effect->unit->family == family && effect->unit->kind == unit_kind &&
            effect->other && effect->other->family == family &&
            effect->other->kind == unit_kind) {
            effect_release(effect);
        }
    }
}

void effects_end_on_unit_state(unsigned char kind, Unit *unit, short state)
{
    if (!unit || kind >= EFFECT_NO_KIND) {
        return;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind &&
            (effect->unit == unit || effect->other == unit) &&
            effect->words[0] == state) {
            effect_release(effect);
        }
    }
}

Effect *effect_find_oldest(unsigned char kind, short state)
{
    int oldest_age = -1;
    Effect *found = 0;
    Effect *effect = effects;
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind && effect->words[0] == state) {
            // @hack redundant: the test for -1, which is below every age
            if (oldest_age < 0 || oldest_age < effect->age) {
                oldest_age = effect->age;
                found = effect;
            }
        }
    }
    return found;
}

Effect *effect_find_soonest_ending(unsigned char kind, short state)
{
    int fewest_left = -1;
    Effect *found = 0;
    Effect *effect = effects;
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind && effect->words[0] == state &&
            effect->life > 0) {
            // @bug logic: one step past expiry gives -1 steps left. that
            // doubles as the no-match sentinel, so the next match wins
            // regardless of lifetime
            if (fewest_left < 0 || fewest_left > effect->life - effect->age) {
                fewest_left = effect->life - effect->age;
                found = effect;
            }
        }
    }
    return found;
}

int effects_count(unsigned char kind, short state)
{
    int count = 0;
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind && effect->words[0] == state) {
            count++;
        }
    }
    return count;
}

int effects_count_timed(unsigned char kind, short state)
{
    int count = 0;
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind && effect->words[0] == state &&
            effect->life > 0) {
            count++;
        }
    }
    return count;
}

void effects_end_untimed_on_unit(unsigned char kind, Unit *unit)
{
    if (!unit || kind >= EFFECT_NO_KIND) {
        return;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == kind &&
            (effect->unit == unit || effect->other == unit) &&
            effect->life <= 0) {
            effect_release(effect);
        }
    }
}

void effects_impact_end_variant(unsigned char variant)
{
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->kind == EFFECT_IMPACT && effect->variant == variant) {
            effect_release(effect);
        }
    }
}

Effect *effect_take(void)
{
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (!effect->used) {
            effect_reset(effect);
            effect->used = 1;
            effect->kind = EFFECT_EXTRA_VECTORS;
            effect->animates = 0;
            effect->bound = 0;
            return effect;
        }
    }
    return 0;
}

void unit_effects_end(Unit *unit)
{
    if (!unit) {
        return;
    }
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if ((effect->bound && effect->unit == unit) ||
            (effect->model && effect->model == unit->model)) {
            effect_release(effect);
        }
    }
}

void effect_release_held(Effect *effect, Unit *unit)
{
    effect_release(effect);
    unit_held_effect_done[unit - units] = HELD_EFFECT_DONE;
}
