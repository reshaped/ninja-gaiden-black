// effect sounds, chosen by the kind setting and the surface the effect met, and
// the test for whether effects use a unit

#include "collision/mesh.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "math/vector.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/unit.h"

// the steps between sounds of EFFECT_UNIT_IN_WATER and EFFECT_SPLASH
#define WATER_SOUND_WAIT 9

void effect_sound(unsigned char kind, int sound, const Vector *position,
                  int unit_index, unsigned short surface)
{
    bool by_surface;
    if (sound <= 0) {
        return;
    }
    switch (kind) {
    case EFFECT_SHELL_CASING:
        if (effect_shell_casing_sound_on != 1) {
            return;
        }
        by_surface = true;
        break;
    case EFFECT_BLADE_SPARKS:
        if (effect_blade_sparks_sound_on != 1) {
            return;
        }
        by_surface = true;
        break;
    case EFFECT_UNIT_IN_WATER:
        if (water_sounds_on != 1 || water_sound_wait > 0) {
            return;
        }
        water_sound_wait = WATER_SOUND_WAIT;
        by_surface = true;
        break;
    case EFFECT_SPLASH:
        if (water_sounds_on != 1 || water_sound_wait > 0) {
            return;
        }
        water_sound_wait = WATER_SOUND_WAIT;
        by_surface = false;
        break;
    // @hack redundant: a case that does what the default does
    case EFFECT_SOHEI_MAGIC:
        by_surface = false;
        break;
    default:
        by_surface = false;
        break;
    case EFFECT_BULLET_HIT:
        if (effect_bullet_hit_sound_on != 1) {
            return;
        }
        by_surface = false;
        break;
    }
    int id = by_surface ? sound_on_surface(sound, SURFACE_MESH_KIND_OF(surface))
                        : sound_pick_variant(sound);
    if (id >= 0) {
        sound_start(id, unit_index, 0, position);
    }
}

int unit_is_used_by_effects(Unit *unit)
{
    return unit_used_by_effects[unit - units];
}
