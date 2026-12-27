// timed screen and unit effects managed separately from the Effect pool
#ifndef EFFECT_SLOT_H
#define EFFECT_SLOT_H

struct Effect;
struct Unit;

#define EFFECT_SLOTS 20

#define EFFECT_SLOT_FREE 0xff // EffectSlot.kind while the slot is free

struct EffectSlot {
    Effect *effect; // the EFFECT_DA_RAIL it throws sparks for, or null
    Unit *unit; // null for a kind on the screen
    int pausable; // pause this slot with the world
    short time; // the steps to run, or 0 or less to run until released
    unsigned short age; // in steps
    unsigned short kind;
    unsigned short motion; // unit motion at the start of the sohei trail
};

// reset and release leave side effects such as a screen tint or an increment to
// menus_out in place

void effect_slots_reset(void); // it frees every slot
// free the first slot of kind on unit
void effect_slot_release(unsigned char kind, Unit *unit);
// EFFECT_SHADE_FLASH always succeeds without a slot. otherwise return false if
// the pool is full or start the effect in a free slot and return true.
//
// EFFECT_WHITE_FLASH, EFFECT_WHITE_FLICKER and EFFECT_RED_FLASH tint the
// screen. EFFECT_HOLD_EFFECTS sets effects_held and increments menus_out for
// its duration. EFFECT_ITEM_ARCS, EFFECT_SOHEI_SCATTER, EFFECT_SOHEI_TRAIL and
// EFFECT_DA_RAIL run on the unit
bool effect_slot_start(unsigned char kind, short time, int pausable, Unit *unit,
                       Effect *effect);
// advance each slot and undo its changes on expiry. EFFECT_SOHEI_TRAIL also
// ends when the unit changes motion
void effect_slots_step(void);
// return the first slot of kind, or null for none
EffectSlot *effect_slot_find(unsigned char kind);

#endif
