// hit and parry effects
#ifndef EFFECT_HIT_H
#define EFFECT_HIT_H

struct Unit;

// EFFECT_IMPACT_ARM_FLASH arms the flash when on is 1 and disarms it otherwise.
// the next normal, strong or heavy item hit starts EFFECT_ARMED_FLASH and
// clears the flag
extern int hit_flash_armed;

// unit is the character. other is the attacker or weapon. if other is null, use
// the first struck_by entry in the character's info

// EFFECT_HIT, EFFECT_STRONG_HIT and EFFECT_HEAVY_HIT require an item other than
// ITEM_SPRAY. without one, only a red flash on a camera-faded Ryu or enemy Ryu
// can play. clash enables a brief blood trail on some blades
//
// EFFECT_PUFF_HIT and EFFECT_OFFSET_PUFF_HIT also accept non-items. the offset
// puff can change the current matrix. if neither other nor struck_by supplies a
// unit, nothing starts
//
// the hit position can be uninitialized for ITEM_AR_MARIO, ITEM_SA_MARIO,
// ITEM_AB_MARIO, CHAR_WHIPW's ITEM_HAND and ITEM_T_SW with EFFECT_TITAN_SWORD
void hit_effect_start(unsigned char kind, Unit *unit, Unit *other,
                      unsigned char clash);
// a parry can use the regular, small or offset flash, with or without
// a tally. EFFECT_FULL_PARRY has no tallied version.
// CHAR_DOKU deflects thrown items and arrows with EFFECT_DEFLECT.
// if other is null, struck_by must name a unit. may change the current matrix
void parry_effect_start(Unit *unit, unsigned char kind, Unit *other);

#endif
