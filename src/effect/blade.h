// surface impacts from blades, hammers and CHAR_DINO, including sparks, sounds
// and controller rumble
#ifndef EFFECT_BLADE_H
#define EFFECT_BLADE_H

#include "math/vector.h"

struct Unit;

// sweep the blade from one point to another along direction. the surface
// determines whether contact triggers sound and sparks. a wall hit can rumble
// the player's pad even if an enemy holds the blade. blades and hammers share a
// cooldown measured in sweep calls for sound and rumble.
//
// skip the sweep if the blade barely moved last step. for a character, the
// sound lookup uses the character kind as an item ID
void blade_sweep_stage(Unit *unit, const float *to, const float *from,
                       const Vector *direction);
// emit six EFFECT_BLADE_SPARKS at the contact point. their velocity is -0.3
// times direction on impact and 0.4 times direction as the blade leaves.
// glancing and square hits send sparks along the normal instead. katanas and
// sabers also emit a mesh
void blade_sparks_emit(const Vector *direction, const float *point,
                       const Vector *normal, Unit *unit);

// these functions ignore null units and mismatched unit or carrier kinds

// when an ITEM_ONO or ITEM_G_FL hits the floor, the request targets its
// CHAR_GUURU carrier. EFFECT_GROUND_IMPACT only accepts items or CHAR_DINO, so
// the impact never draws
void effect_ground_impact_under_guuru_item(Unit *unit);
// for a CHAR_DINO, start an EFFECT_GROUND_IMPACT on a floor less than 0.5 under
// dino_probe_from, a point in the space of its part 5. it starts none while the
// unit's last one runs. by a shipped bug, the effect's variant is undefined
void effect_ground_impact_under_dino(Unit *unit);
// sweep the hammer head for CHAR_RYU or CHAR_E_RYU. on floor contact, the
// carrier's motion selects EFFECT_IMPACT alone, a pair with
// EFFECT_GROUND_IMPACT, a ring of five pairs or no extra effect
void hammer_sweep_stage(Unit *unit);

#endif
