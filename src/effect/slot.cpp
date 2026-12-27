// the effect slots: their start, their step and their end

#include <stdlib.h>
#include "effect/arc.h"
#include "effect/effect.h"
#include "effect/slot.h"
#include "effect/trail.h"
#include "game/play.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "unit/unit.h"

// the screen tint that EFFECT_WHITE_FLASH, EFFECT_WHITE_FLICKER and
// EFFECT_RED_FLASH share, and the alpha it starts at
#define SLOT_TINT 2
#define SLOT_TINT_ALPHA 160

static inline void effect_slot_clear(EffectSlot *slot)
{
    slot->pausable = 1;
    slot->time = 0;
    slot->age = 0;
    slot->kind = EFFECT_SLOT_FREE;
    slot->effect = 0;
    slot->unit = 0;
}

EffectSlot effect_slots[EFFECT_SLOTS];

void effect_slots_reset(void)
{
    EffectSlot *slot = effect_slots;
    for (int i = 0; i < EFFECT_SLOTS; i++, slot++) {
        effect_slot_clear(slot);
    }
}

void effect_slot_release(unsigned char kind, Unit *unit)
{
    int i;
    EffectSlot *slot;
    for (i = 0, slot = effect_slots; i < EFFECT_SLOTS; i++, slot++) {
        if (slot->kind == kind && slot->unit == unit) {
            effect_slot_clear(slot);
            return;
        }
    }
}

// shade flash intensity falls over the duration passed to effect_slot_start
#define EFFECT_SHADE_FLASH_SHADE_PRESET 2
#define EFFECT_SHADE_FLASH_SHADE_RISE 2
#define EFFECT_SHADE_FLASH_SHADE_HOLD 1

bool effect_slot_start(unsigned char kind, short time, int pausable, Unit *unit,
                       Effect *effect)
{
    if (kind == EFFECT_SHADE_FLASH) {
        screen_shade_track_add(EFFECT_SHADE_FLASH_SHADE_PRESET,
                               EFFECT_SHADE_FLASH_SHADE_RISE,
                               EFFECT_SHADE_FLASH_SHADE_HOLD, time);
        return true;
    }
    int i;
    EffectSlot *slot;
    for (i = 0, slot = effect_slots; EFFECT_SLOTS > i; i++, slot++) {
        if (slot->kind == EFFECT_SLOT_FREE) {
            break;
        }
    }
    if (i >= EFFECT_SLOTS) {
        return false;
    }
    slot->kind = kind;
    slot->pausable = pausable;
    slot->time = time;
    slot->effect = effect;
    slot->unit = unit;
    switch (slot->kind) {
    case EFFECT_SOHEI_TRAIL:
        slot->motion = unit->motion;
        break;
    case EFFECT_ITEM_ARCS:
        if (!(rand() % 5)) {
            Vector point;
            unit_marks_scatter(unit, &point, 1);
            effect_start_at(0x65, &point.x, slot->effect, 0, 0);
        }
        break;
    case EFFECT_HOLD_EFFECTS:
        menus_out++;
        effects_held = 1;
        break;
    case EFFECT_WHITE_FLASH:
    case EFFECT_WHITE_FLICKER:
    // @hack redundant: EFFECT_SHADE_FLASH, which has returned above
    case EFFECT_SHADE_FLASH:
        screen_tint_start(SLOT_TINT, SCREEN_TINT_WHITE, time, SLOT_TINT_ALPHA,
                          255, 0);
        screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_RED_FLASH:
        screen_tint_start(SLOT_TINT, SCREEN_TINT_RED, time, SLOT_TINT_ALPHA,
                          255, 0);
        screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        break;
    }
    return true;
}

#define EFFECT_WHITE_FLICKER_ALPHA_RANGE 40
#define EFFECT_WHITE_FLICKER_ALPHA_PER_STEP 2
#define EFFECT_WHITE_FLICKER_DIP_PERIOD 4

void effect_slots_step(void)
{
    EffectSlot *slot = effect_slots;
    for (int i = 0; i < EFFECT_SLOTS; i++, slot++) {
        if (slot->kind == EFFECT_SLOT_FREE ||
            (slot->pausable && world_paused)) {
            continue;
        }
        slot->age++;
        if (slot->time > 0 && slot->age >= slot->time) {
            switch (slot->kind) {
            case EFFECT_HOLD_EFFECTS:
                if (menus_out > 0) {
                    menus_out--;
                }
                effects_held = 0;
                break;
            case EFFECT_WHITE_FLASH:
            case EFFECT_WHITE_FLICKER:
            // @hack redundant: EFFECT_SHADE_FLASH, which takes no slot
            case EFFECT_SHADE_FLASH:
            case EFFECT_RED_FLASH:
                screen_tint_stop(SLOT_TINT);
                break;
            }
            effect_slot_clear(slot);
            continue;
        }
        switch (slot->kind) {
        case EFFECT_DA_RAIL:
            if (slot->effect) {
                effect_da_rail_emit_sparks(
                    slot->unit, &slot->effect->da_rail.rail_position.x);
            }
            break;
        case EFFECT_SOHEI_TRAIL:
            if (slot->motion != slot->unit->motion) {
                unit_trail_set(EFFECT_SOHEI_TRAIL, slot->unit, TRAIL_SET_LET_GO,
                               0);
                // @hack spelling: effect_slot_clear written out, not called
                slot->kind = EFFECT_SLOT_FREE;
                slot->age = 0;
                slot->time = 0;
                slot->pausable = 1;
                slot->effect = 0;
                slot->unit = 0;
            }
            break;
        case EFFECT_SOHEI_SCATTER:
            if (!(rand() % 5)) {
                effect_start(EFFECT_SOHEI_SCATTER, slot->unit, 0, 1);
            }
            break;
        case EFFECT_ITEM_ARCS:
            if (!(rand() % 20)) {
                Vector point;
                unit_marks_scatter(slot->unit, &point, 1);
                effect_start_at(0x65, &point.x, slot->effect, 0, 0);
            }
            break;
        case EFFECT_WHITE_FLASH:
        // @hack redundant: EFFECT_SHADE_FLASH, which takes no slot
        case EFFECT_SHADE_FLASH:
        case EFFECT_RED_FLASH:
            // @hack redundant: the test of age, which is 1 or more here
            if (slot->age >= 1) {
                screen_tints[SLOT_TINT].alpha =
                    SLOT_TINT_ALPHA -
                    (slot->age - 1) * (SLOT_TINT_ALPHA / (slot->time - 1));
            }
            break;
        case EFFECT_WHITE_FLICKER:
            if (slot->age % EFFECT_WHITE_FLICKER_DIP_PERIOD) {
                screen_tints[SLOT_TINT].alpha =
                    rand() % EFFECT_WHITE_FLICKER_ALPHA_RANGE +
                    slot->age * EFFECT_WHITE_FLICKER_ALPHA_PER_STEP;
            } else {
                screen_tints[SLOT_TINT].alpha =
                    rand() % EFFECT_WHITE_FLICKER_ALPHA_RANGE;
            }
            break;
        }
    }
}

EffectSlot *effect_slot_find(unsigned char kind)
{
    int i;
    EffectSlot *slot;
    for (i = 0, slot = effect_slots; i < EFFECT_SLOTS; i++, slot++) {
        if (slot->kind == kind) {
            return slot;
        }
    }
    return 0;
}
