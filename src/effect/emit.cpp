// effect_emit: a unit's particles, by effect kind

#include "effect/kinds.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/particle.h"
#include "unit/unit.h"

bool effect_emit(unsigned char kind, Unit *unit, int owned)
{
    // @hack redundant: the test of unit, which must not be null
    if (unit && unit->sounds_and_effects_off == 1) {
        return false;
    }
    if (world_paused) {
        return false;
    }
    if (effects_held) {
        return false;
    }
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &unit->positions[0]);
    particle.kind = kind;
    particle.unit = unit;
    if (owned) {
        particle.effect_unit = unit;
        particle.visible = 0;
        // @hack redundant: only particle_step_orbit_lit reads lease, on the
        // fire ninpo lists. none of these emitters use it
        particle.lease = 0xff;
    }
    switch (kind) {
    case EFFECT_DOWNWASH:
        effect_downwash_emit(&particle, unit, 0);
        break;
    case EFFECT_REAR_JETS:
        effect_rear_jets_emit(&particle, unit, 0);
        break;
    case EFFECT_FRONT_JETS:
        effect_front_jets_emit(&particle, unit, 0);
        break;
    case EFFECT_BLAST_SPARKS:
        effect_blast_sparks_emit(&particle);
        break;
    case EFFECT_STRIP_BURST:
        effect_strip_burst_emit(&particle);
        break;
    case EFFECT_FORWARD_PAIR:
        effect_0d_emit(&particle, unit);
        break;
    case EFFECT_PART_UPDRAFT:
        effect_a4_emit(&particle, unit);
        break;
    case EFFECT_BREATH:
        effect_breath_emit(&particle, unit);
        break;
    case EFFECT_PART_PUFF:
        effect_2f_emit(&particle, unit);
        break;
    case EFFECT_SHORT_PART_PUFF:
        effect_32_emit(&particle, unit);
        break;
    case EFFECT_FLICKER_SPARKS:
        effect_flicker_sparks_emit(&particle, unit);
        break;
    case EFFECT_FUSE_SPARKS:
        effect_fuse_sparks_emit(&particle, unit);
        break;
    case EFFECT_FUSE_PUFFS:
        effect_fuse_puffs_emit(&particle, unit);
        break;
    case EFFECT_RISING_DISTORTION:
        effect_13_emit(&particle, unit);
        break;
    case EFFECT_MUZZLE_DRIFT:
    case EFFECT_MUZZLE_DRIFT_40:
        effect_07_emit(&particle, unit);
        break;
    case EFFECT_OVERHEAD_DRIFT:
        effect_08_emit(&particle, unit);
        break;
    case EFFECT_RISING_PUFFS:
        effect_rising_puffs_emit(&particle);
        break;
    case EFFECT_ARROW_HIT:
        effect_arrow_hit_emit(&particle, unit);
        break;
    case EFFECT_GUNSHOT:
        effect_gunshot_emit(&particle, unit);
        break;
    case EFFECT_BLOOD:
    case EFFECT_BLOOD_2C:
    case EFFECT_BLOOD_36:
    case EFFECT_LASTING_BLOOD:
    case EFFECT_BLOOD_CC:
        effect_blood_emit(&particle, unit);
        break;
    case EFFECT_BROKEN_PIECE:
        effect_broken_piece_emit(&particle, unit);
        break;
    case EFFECT_SPLASH:
        effect_splash_emit(&particle, unit);
        break;
    case EFFECT_BODY_PUFFS:
        effect_start(EFFECT_BODY_PUFFS, unit, 0, 0);
        break;
    case EFFECT_S_DOK:
        effect_s_dok_emit(&particle, unit);
        break;
    }
    return true;
}
