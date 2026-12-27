// the skinned pass: a unit's meshes drawn over again with the skinned shaders.
// a unit has the pass while it holds a record of EFFECT_SKINNED_PASS
#ifndef EFFECT_SKINNED_H
#define EFFECT_SKINNED_H

struct Unit;

// queue unit's meshes for the pass, with those of the items in its slots before
// the first empty one, and fade it to an alpha of 0.1. a unit that is null,
// hidden, without a model or at an alpha of 0 queues nothing
void unit_skinned_pass_queue(Unit *unit);
// queue every unit with the pass. an item goes with the unit that carries it
void units_skinned_pass_queue(void);
// give unit the pass when on is 1, if a record is free. any other value takes
// the pass away, and fades unit back to an alpha of 1. unit must have the pass
// then, unchecked: without it, memory past the records is cleared
void unit_skinned_pass_set(Unit *unit, int on);
#define SKINNED_PASS_TAG 0x10 // a Unit.tag that counts as having the pass
// whether unit has the pass, or SKINNED_PASS_TAG. an item also has it when its
// carrier does, or, without a carrier, when its first owner does. it returns
// false for a null unit
bool unit_has_skinned_pass(Unit *unit);

#endif
