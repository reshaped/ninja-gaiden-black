// the effects a unit shows by its kind, and those an item in the hand gets
#ifndef EFFECT_UNIT_H
#define EFFECT_UNIT_H

struct Unit;

// start the trails, effects and actors for this unit kind. pass first = 1 after
// binding files or 0 to restart after unit_kind_effects_end. some effects start
// only on creation or only on restart.
//
// creation also attaches effect records. if no CHAR_ARIO carries or owns an
// ITEM_OK_LASER, move it to the first surface between 1.6 units above and 1.6
// below its position, if any
void unit_kind_effects_start(Unit *unit, int first);
// stop effects, sounds, trails and owned actors. use last = 0 for a restart.
// most effects created only at startup survive a restart. last = 1 ends all
// effects and particles on the unit, frees its records and marks its held
// effect done.
//
// Aruma and Arub end all Aruma effects, and the band trail of the first
// ITEM_AR_LASER or ITEM_AB_LASER among the units. Doku ends every Doku effect.
// Spark items end every light using the Spark preset. on final release
// ITEM_BEAM_01 and ITEM_OK_LASER also end the carrier beam. a weapon matching
// the first player slot ends its charge
void unit_kind_effects_end(Unit *unit, int last);
// unit_kind_effects_end with last set, and drop unit's routines
void unit_effects_and_routines_end(Unit *unit);
// restart effects for the unit at index. UNITS selects all active units but
// also triggers an out-of-bounds read before the loop
//
// for CHAR_RYU and CHAR_E_RYU first end effects, particles and charge and mark
// the held effect done. clear all decals and restart every weapon of a fixed
// list of kinds, whoever carries it
void unit_kind_effects_restart(int index);
// stop an item's effects in its carrier's hand. clear blade trail samples but
// retain the trails for the next hold. end EFFECT_YOTO on ITEM_YOTO unless it
// has a timer.
//
// if the item matches the player's first slot, also end the charge, its sound
// and screen overlay, and the point lights on both item and player. except for
// ITEM_BOKU, clear the item's particles and the player's EFFECT_KATANA_OVERLAY
// too
void unit_item_effects_end(Unit *unit);
// dispatch an item effect for the unit at index. ignore unknown IDs and units
// with sounds_and_effects_off set.
//
// for blade, ribbon, hand, other hand, both ends, second part and first part
// trails, word selects the unit_trail_set mode. EFFECT_ACTOR_START takes the
// script number in word and its argument in value.
//
// EFFECT_STREAKS, EFFECT_HOLD_EFFECTS, EFFECT_KATANA_OVERLAY,
// EFFECT_POINT_LIGHT, EFFECT_WEAPON_OVERLAY, EFFECT_WEAPON_FLASH and
// EFFECT_YOTO call effect_request with word as on and &value as data
void unit_item_effect_start(unsigned short index, unsigned short id,
                            unsigned short word, short value);

// multiply unit's alpha by the factor `to`, for one step. this replaces the
// fade unit has on channel, a UNIT_FADE_ of unit/fade.h. it does nothing while
// world_paused is set
void unit_fade_for_one_step(Unit *unit, float to, unsigned char channel);

#endif
