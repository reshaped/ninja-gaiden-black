// effect requests from scripts, moves and units
#ifndef EFFECT_REQUEST_H
#define EFFECT_REQUEST_H

#include "effect/kinds.h"

struct Unit;

// per-kind sound switches read by effect_sound
extern int effect_shell_casing_sound_on;
extern int effect_blade_sparks_sound_on;
extern int water_sounds_on; // EFFECT_UNIT_IN_WATER's and EFFECT_SPLASH's
extern int effect_bullet_hit_sound_on;
// the steps before effect_sound plays another of the water sounds
extern short water_sound_wait;
// the shuriken copies request sets this flag before testing it, so clearing the
// flag never suppresses the copies
extern int effect_syuri_copies_on;

// effect_settings_set's groups
#define EFFECT_SETTINGS_SOUND 0 // the sound setting of kind
#define EFFECT_SETTINGS_DECALS_AGE 1 // decals_age, for a kind of decal
// value 1 restores the map defaults regardless of kind
#define EFFECT_SETTINGS_RESET 3
#define EFFECT_SETTINGS_SYURI_COPIES_ON 4 // for EFFECT_SYURI_TRAIL

// the low byte of the request short selects the impact variant. the point flag
// has no effect because the test uses | instead of &. on always supplies the
// point index
//
// for a ground burst with nonzero move_class, the ground must be within 10
// units below the unit. a failed probe leaves the burst position unset
#define EFFECT_IMPACT_POINT_GIVEN 0x100

// EFFECT_OVERLAY_ON_UNIT parameters. while SCREEN_CAPTURED is set, the request
// changes the existing overlay's zoom without starting a new one
struct EffectOverlayOnUnitRequest {
    int frames; // the frames the overlay's alpha eases in over
    float scale; // the zoom about the unit's first point
};

// most requests start an effect of the same kind. others emit particles, set
// trails or queue effects. id determines the layout of data
//
// on usually starts (1) or stops (0) the effect. ribbon, line and numbered
// blade trails take a TRAIL_SET_ value. impacts take a point index. unit may be
// null for screen flashes and when ending a point light
//
// requests return 0 while the world is paused, effects are held or the unit has
// sounds_and_effects_off set. a return of 1 can still mean the handler rejected
// the unit
//
// stopping EFFECT_FOG_FLASH leaves it active until effect_systems_end. starting
// EFFECT_DA_RAIL with every slot occupied by other kinds writes through null
unsigned char effect_request(unsigned char id, Unit *unit, void *data,
                             unsigned char on);

// unsupported group and kind combinations have no effect
void effect_settings_set(unsigned char kind, unsigned char group,
                         unsigned char value);
// set the variant of every EFFECT_WARP, and return true. kind must be
// EFFECT_WARP, or nothing changes. it returns false with nothing changed while
// world_paused or effects_held is set
bool effect_warp_variant_set(unsigned char kind, unsigned char variant);

#endif
