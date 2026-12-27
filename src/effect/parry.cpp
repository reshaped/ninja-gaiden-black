// the effects of a parry, which pending_effects_run starts

#include "camera/rig.h"
#include "character/info.h"
#include "effect/effect.h"
#include "effect/hit.h"
#include "effect/request.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "lighting/effect_light.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "screen/overlay.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/unit.h"

// local origin for parry impacts and streaks on CHAR_RYU, CHAR_MURAI, CHAR_DOKU
// and CHAR_E_RYU
float parry_point[4] = {
#include "effect/parry/parry_point.inc"
};

// local direction of the parry impacts, streaks and sparks
float parry_direction[4] = {
#include "effect/parry/parry_direction.inc"
};

// return whether other's blow on unit shows a parry. an ITEM_SYURI on a
// CHAR_M_SWA loses its trail's samples here. a thrown item or an arrow on a
// CHAR_DOKU starts an EFFECT_DEFLECT here, in place of the parry
unsigned char parry_pair_start_and_allow(Unit *unit, Unit *other)
{
    unsigned short other_kind = other->kind;
    if (other_kind == ITEM_SPRAY) {
        return 0;
    }
    switch (unit->kind) {
    case CHAR_M_SWA:
        if (other_kind == ITEM_SYURI) {
            effect_request(EFFECT_RIBBON_TRAIL, other, 0, TRAIL_SET_CLEAR);
        }
        break;
    case CHAR_SWAT:
        return unit->coloring != 0;
    case CHAR_DOKU:
        // @hack link: units_near_camera_splash checks the same nine items in a
        // different order. a shared inline changes both functions
        if (other_kind == ITEM_SYURI || other_kind == ITEM_EX_SYURI ||
            other_kind == ITEM_ARW00 || other_kind == ITEM_ARW01 ||
            other_kind == ITEM_ARW02 || other_kind == ITEM_ARW03 ||
            other_kind == ITEM_SARW || other_kind == ITEM_FU_SYURI ||
            other_kind == ITEM_E_SYURI) {
            effect_start(EFFECT_DEFLECT, other, unit, 1);
            return 0;
        }
        break;
    case CHAR_YOKU:
    case CHAR_KAGE:
    case CHAR_KAGEX:
    case CHAR_YONIN:
    case CHAR_FISH:
    case CHAR_KASEK:
    case CHAR_FURAU:
    case CHAR_ARUMA:
    case CHAR_MARUB:
    case CHAR_HYUDO:
    case CHAR_HYU_R:
    case CHAR_HYU_L:
    case CHAR_SUMAU:
    case CHAR_SMU_F:
    case CHAR_KAS_F:
    case CHAR_S_KOT:
    case CHAR_S_KOH:
    case CHAR_S_ARU:
    case CHAR_S_A_F:
    case CHAR_BON_A:
    case CHAR_WHIP:
    case CHAR_ARUB:
    case CHAR_S_KAG:
    case CHAR_B_FISH:
        return 0;
    }
    return 1;
}

#define PARRY_PARTICLES 10
#define M_SWA_PARRY_SOUND 0xa2 // sound in common_bank
#define TALLIED_PARRY_SHAKE 22
#define TALLIED_PARRY_SOUND                                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_RYU, 0x3c) | SOUND_CUT_BY_HIT)

void parry_effect_start(Unit *unit, unsigned char kind, Unit *other)
{
    int ryu = 0;
    int from_own_point = 0;
    if (!unit || unit->family != UNIT_CHARACTER) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    // @hack redundant: info tested for null, which it never is
    if (!info) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    if (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) {
        ryu = 1;
    }
    if (unit->kind == CHAR_RYU || unit->kind == CHAR_MURAI ||
        unit->kind == CHAR_DOKU || unit->kind == CHAR_E_RYU) {
        from_own_point = 1;
    }
    // effect_request resolves a null other before queuing a parry
    Unit *target = other ? other : &units[info->struck_by[0].unit];
    if (!parry_pair_start_and_allow(unit, target)) {
        return;
    }
    unit_trails_clash_end(target);
    if (unit->kind == CHAR_MURAI && unit->motion == 0x1ea) {
        return;
    }
    switch (kind) {
    case EFFECT_PARRY:
    case EFFECT_FULL_PARRY:
    case EFFECT_SMALL_PARRY:
    case EFFECT_OFFSET_PARRY:
    case EFFECT_TALLIED_PARRY:
    case EFFECT_SMALL_TALLIED_PARRY:
    case EFFECT_OFFSET_TALLIED_PARRY:
        break;
    default:
        return;
    }
    unsigned short target_kind = target->kind;
    // @hack redundant: tests of what parry_pair_start_and_allow has refused
    if (target_kind == ITEM_SPRAY || unit->kind == CHAR_YONIN) {
        return;
    }
    if (unit->kind == CHAR_M_SWA &&
        (target_kind == ITEM_SYURI || target_kind == ITEM_EX_SYURI ||
         target_kind == ITEM_FU_SYURI)) {
        sound_start(M_SWA_PARRY_SOUND, unit - units, 0, &unit->positions[0]);
    }
    // @hack redundant: the unit position replaces the target position before
    // use
    Vector at = target->positions[0];
    particle.position.x = at.x;
    particle.position.y = at.y;
    particle.position.z = at.z;
    Vector direction;
    matrix_push(&target->matrices[0]);
    // @hack redundant: reread target->kind instead of using target_kind
    switch (target->kind) {
    case ITEM_SYURI_02:
    case ITEM_BULLT_00:
    case ITEM_BULLT_01:
    case ITEM_BULLT_02:
    case ITEM_BEAM_00:
    case ITEM_CMNHAND:
    case ITEM_BULLT_04:
    case ITEM_BULLT_08:
    case ITEM_BULLT_10:
    case ITEM_BULLT_11:
    case ITEM_M_BLT_04:
    case ITEM_M_BLT_00:
    case ITEM_M_BLT_10:
        vector_set_length(&direction, &target->velocities[0], -1.0F);
        break;
    case ITEM_SYURI:
    case ITEM_EX_SYURI:
    case ITEM_E_SYURI:
    case ITEM_E_EX_SYU:
        vector_subtract(&direction, &target->positions[0],
                        &target->positions[2]);
        vector_set_length(&direction, &direction, -0.1F);
        break;
    default:
        vector_set(&direction, 1.0F, 0.0F, 0.0F, 1.0F);
        matrix_current_transform_direction_in_place(&direction.x);
        vector_set_length(&direction, &direction, 0.1F);
        break;
    }
    matrix_pop(1);
    vector_copy3(&particle.velocity, &direction);
    vector_copy3(&particle.position, &unit->positions[0]);
    particle.position.y += 1.0F;
    // @hack redundant: unit's family tested again
    if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_TITAN &&
        unit->motion == 0x1a5) {
        particle.position.x = unit->points[9].x + unit->points[6].x;
        particle.position.y = unit->points[9].y + unit->points[6].y;
        particle.position.z = unit->points[9].z + unit->points[6].z;
        vector_scale(&particle.position, &particle.position, 0.5F);
        particle.position.y += 0.2F;
        vector_subtract(&particle.velocity, &particle.position,
                        &unit->points[2]);
        vector_set_length(&particle.velocity, &particle.velocity, 0.1F);
    }
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    particle.life = 15;
    if (ryu) {
        particle.color = 0xffffffff;
    } else {
        particle.color = color_pack(effect_colors[1]);
    }
    particle.fall = 1.2F;
    particle.kind = EFFECT_PARRY;
    particle.trail_count = 5;
    particle.effect_unit = unit;
    for (int i = 0; i < particle.trail_count; i++) {
        vector_copy3(&particle.trail[i], &particle.position);
    }
    if (from_own_point) {
        EffectImpactStart start;
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_current_transform_point(&start.position.x, parry_point);
        matrix_current_transform_direction(&start.direction.x, parry_direction);
        vector_set_length(&start.direction, &start.direction, 0.1F);
        vector_copy3(&particle.velocity, &start.direction);
        if (kind == EFFECT_SMALL_PARRY || kind == EFFECT_SMALL_TALLIED_PARRY) {
            start.variant = EFFECT_IMPACT_HALF_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_streaks_emit(target, EFFECT_STREAKS_SMALL_PARRY, 1,
                                &start.position, &start.direction);
        } else {
            start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_streaks_emit(target, EFFECT_STREAKS_PARRY, 1,
                                &start.position, &start.direction);
        }
        if (kind == EFFECT_TALLIED_PARRY ||
            kind == EFFECT_SMALL_TALLIED_PARRY ||
            kind == EFFECT_OFFSET_TALLIED_PARRY) {
            EffectOverlayOnUnitRequest overlay;
            overlay.frames = 1;
            overlay.scale = 1.2F;
            effect_request(EFFECT_OVERLAY_ON_UNIT, unit, &overlay, 1);
            screen_overlay.alpha = 240;
            screen_overlay_fade_out(40);
            camera_rig_shake_at(camera_system.current, TALLIED_PARRY_SHAKE,
                                unit->position);
            start.variant = EFFECT_IMPACT_PARRY_BURST;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            start.variant = EFFECT_IMPACT_TINTED_CROSSED;
            effect_request(EFFECT_IMPACT, unit, &start.variant, 1);
            start.variant = EFFECT_IMPACT_LONG_FLASH;
            effect_request(EFFECT_IMPACT, unit, &start.variant, 1);
            start.variant = EFFECT_IMPACT_SHADE_FLASH;
            effect_request(EFFECT_IMPACT, unit, &start.variant, 1);
            sound_start(TALLIED_PARRY_SOUND, unit - units, 0,
                        &unit->positions[0]);
        }
    }
    for (int i = 0; i < PARRY_PARTICLES; i++) {
        particle_emit(trail_particles, &particle, &spread.x);
    }
    PointLight light;
    if (ryu) {
        light.color_vector = effect_light_colors[1];
    } else {
        light.color_vector = effect_light_colors[0];
    }
    light.position[0] = particle.position.x;
    light.position[1] = particle.position.y;
    light.position[2] = particle.position.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 1;
    effect_light_take(&light, 9);
}
