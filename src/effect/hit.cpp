// hit effects by weapon and wielder

#include "actor/actor.h"
#include "camera/fade.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/query.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/hit.h"
#include "effect/pending.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/slot.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "item/unit.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/unit.h"

// with weapon and victim both in water, HIT_PLAIN turns into HIT_PLAIN_WET, and
// for the items listed with ITEM_KATANA, HIT_CLASH into HIT_CLASH_WET
enum HitAnswer {
    HIT_NONE,
    HIT_PLAIN, // particles on the list of unit's EFFECT_BLOOD
    HIT_PLAIN_WET, // FISH_HIT_SCRIPT on a CHAR_FISH or a CHAR_B_FISH
    // a clash on the trails of some items, and EFFECT_RYU_HIT_FLASH on a
    // CHAR_RYU or a CHAR_E_RYU
    HIT_CLASH,
    // HIT_PLAIN_WET's script for some items, and HIT_CLASH's flash
    HIT_CLASH_WET,
    HIT_DEBRIS, // EFFECT_HIT_DEBRIS for some items
    HIT_SPARKS, // a light and EFFECT_BLADE_SPARKS
    HIT_DAINA = 8, // EFFECT_DAINA_HIT on the unit struck
    HIT_SUMAU, // EFFECT_SUMAU_HIT on the player
    HIT_STOP // nothing at all
};

// Ryu and his double share these weapon hit effects
#define RYU_MOTION_HEAVY_ONLY 0x1d1
#define RYU_MOTION_HEAVY_1D3 0x1d3
#define RYU_MOTION_HEAVY_1D5 0x1d5
#define RYU_MOTION_HEAVY_1EA 0x1ea
#define RYU_MOTION_HEAVY_1EE 0x1ee
#define RYU_MOTION_SHADE_FLASH_547 0x547
#define RYU_MOTION_SHADE_FLASH_548 0x548
#define RYU_MOTION_SHADE_FLASH_549 0x549
#define RYU_MOTION_HEAVY_IMPACT_9 0x54f
#define RYU_MOTION_CAMERA_SHAKE 0x595
#define RYU_MOTION_HEAVY_6D6 0x6d6
#define RYU_MOTION_DOUBLE_IMPACT 0x7ab
#define RYU_MOTION_HEAVY_FROM_36 0x863
#define RYU_MOTION_HEAVY_FROM_79 0x865

#define FISH_HIT_SCRIPT 0x10 // fish struck underwater
#define WHIPW_HIT_SCRIPT 0x8150 // CHAR_WHIPW's, when its ITEM_HAND hits
#define TITAN_HIT_SCRIPT 0x8050 // the carrier's, when its ITEM_T_SW hits

// starting point of EFFECT_OFFSET_PUFF_HIT, in weapon space
Vector effect_5a_offset = {
#include "effect/hit/effect_5a_offset.inc"
};

// @hack link: wrapping matrix_multiply keeps the strike loop in
// hit_effect_place_and_choose
inline void matrix_multiply_wrapped(const Matrix *matrix)
{
    matrix_multiply(matrix);
}

// find where target (the weapon) hit unit (the victim). carrier is the wielder
// or owner, if any. the three hit strengths give particles a direction of
// length 0.1. EFFECT_OFFSET_PUFF_HIT leaves the weapon transform in
// matrix_current
//
// ITEM_SYURI also starts EFFECT_DEFLECT on CHAR_WHIP
//
// @hack type: return a short instead of the full HitAnswer enum
short hit_effect_place_and_choose(Unit *target, Vector *position,
                                  Vector *direction, unsigned char kind,
                                  Unit *unit, Unit *carrier)
{
    UnitKindVariant *entry = effect_blood_variant_find(unit->kind);
    Vector *target_position = &target->positions[0];
    int wet = point_in_water(&target_position->x);
    int unit_wet = point_in_water(&unit->positions[0].x);
    int result;
    wet &= unit_wet;
    switch (entry->variant) {
    case EFFECT_BLOOD_DEBRIS:
        result = HIT_DEBRIS;
        break;
    case EFFECT_BLOOD_SPARKS:
        result = HIT_SPARKS;
        switch (target->kind) {
        case ITEM_NCHAK:
        case ITEM_MCHAK:
        case ITEM_BOKU:
        case ITEM_BOKUX:
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_NCHAK:
        case ITEM_E_BOKU:
        case ITEM_E_BOKUX:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            result = HIT_NONE;
            break;
        }
        break;
    default:
        result = HIT_PLAIN + wet;
        // @bug uninitialized: ITEM_HAND on CHAR_WHIPW, ITEM_T_SW with
        // EFFECT_TITAN_SWORD and the three MARIO items can return HIT_NONE with
        // both vectors unset. hit_effect_start still tests the volume at
        // position and can spawn puffs, offset puffs, an EFFECT_RYU_HIT_FLASH
        // or an armed flash there
        switch (target->kind) {
        case ITEM_CMNHAND:
            if (carrier) {
                int carrier_kind = carrier->kind;
                if (carrier_kind == CHAR_KAGE || carrier_kind == CHAR_KAGEX ||
                    carrier_kind == CHAR_S_KAG) {
                    result = HIT_CLASH;
                }
            }
            break;
        case ITEM_AMY_GUN:
        case ITEM_NINJATOU:
        case ITEM_NCHAK:
        case ITEM_SAI:
        case ITEM_ONO:
        case ITEM_G_FL:
        case ITEM_HAMMER:
        case ITEM_SPEAR:
        case ITEM_DO_SW:
        case ITEM_MCHAK:
        case ITEM_MU_SW:
        case ITEM_SD_SW:
        case ITEM_SM_SW:
        case ITEM_SAMY_GUN:
        case ITEM_ZANBA:
        case ITEM_S_SPR:
        case ITEM_JYONINTO:
        case ITEM_FLAIL:
        case ITEM_BOKU:
        case ITEM_KOKU:
        case ITEM_BOKUX:
        case ITEM_KUROTO:
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_HANINTO:
        case ITEM_M_A_GUN:
        case ITEM_E_NCHAK:
        case ITEM_E_HAMMER:
        case ITEM_E_ZANBA:
        case ITEM_E_FLAIL:
        case ITEM_E_BOKU:
        case ITEM_E_KOKU:
        case ITEM_E_BOKUX:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
        case ITEM_E_HAMMER2:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
        case ITEM_E_FLAIL2:
        case ITEM_AKATOU:
        case ITEM_GINTOU:
            result = HIT_CLASH;
            break;
        case ITEM_FL_LASER:
            result = HIT_STOP;
            break;
        case ITEM_HAND:
            if (carrier && carrier->kind == CHAR_WHIPW) {
                actor_take(carrier, WHIPW_HIT_SCRIPT, 0, 0, 0);
                return HIT_NONE;
            }
            break;
        case ITEM_DA_STAMP:
        case ITEM_DA_RAIL:
            result = HIT_DAINA;
            break;
        case ITEM_SG_FIRE:
        case ITEM_SG_BALL:
            result = HIT_SUMAU;
            break;
        case ITEM_KATANA:
        case ITEM_SKATA:
        case ITEM_YOTO:
        case ITEM_SABER:
        case ITEM_YOTO2:
        case ITEM_SSABE:
        case ITEM_E_KATA:
        case ITEM_E_SKATA:
        case ITEM_E_YOTO:
        case ITEM_E_SABER:
        case ITEM_E_YOTO2:
        case ITEM_E_SSABE:
        case ITEM_YOTO_1:
        case ITEM_YOTO_3:
            result = HIT_CLASH + wet;
            break;
        case ITEM_T_SW: {
            Effect *effect = effects;
            for (int i = 0; i < EFFECTS; i++, effect++) {
                if (carrier && effect->used == 1 && effect->unit == carrier &&
                    effect->kind == EFFECT_TITAN_SWORD) {
                    actor_take(carrier, TITAN_HIT_SCRIPT, 0, 0, 0);
                    return HIT_NONE;
                }
            }
            break;
        }
        case ITEM_AR_MARIO:
        case ITEM_SA_MARIO:
        case ITEM_AB_MARIO:
            return HIT_NONE;
        }
        break;
    }
    switch (kind) {
    case EFFECT_PUFF_HIT:
        vector_copy3(position, target_position);
        break;
    case EFFECT_OFFSET_PUFF_HIT:
        matrix_load_at(&target->matrices[0], &target_position->x);
        matrix_current_transform_point(&position->x, &effect_5a_offset.x);
        break;
    case EFFECT_HIT:
    case EFFECT_STRONG_HIT:
    case EFFECT_HEAVY_HIT: {
        vector_copy3(position, target_position);
        position->w = 1.0F;
        matrix_push(&target->matrices[0]);
        matrix_current_transform_direction(&direction->x, &axis_x.x);
        vector_set_length(direction, direction, -0.1F);
        Matrix matrix;
        switch (target->kind) {
        case ITEM_SAI:
            vector_copy3(position, &target->points[0]);
            break;
        case ITEM_SAMY_GUN:
            matrix_copy(&matrix, &target->matrices[0]);
            matrix.m[12] = position->x;
            matrix.m[13] = position->y;
            matrix.m[14] = position->z;
            point_transform(&position->x, &effect_muzzle_point.x, &matrix);
            break;
        case ITEM_CMNHAND:
            if (carrier) {
                int carrier_kind = carrier->kind;
                if (carrier_kind == CHAR_KAGE || carrier_kind == CHAR_KAGEX ||
                    carrier_kind == CHAR_S_KAG) {
                    break;
                }
            }
            vector_subtract(direction, &target->positions[1],
                            &target->positions[2]);
            vector_set_length(direction, direction, -0.1F);
            break;
        case ITEM_SYURI:
        case ITEM_EX_SYURI:
        case ITEM_SYURI_02:
        case ITEM_BULLT_01:
        case ITEM_BEAM_00:
        case ITEM_E_SYURI:
        case ITEM_E_EX_SYU:
            vector_normalize(direction, &target->velocities[0]);
            vector_scale(direction, direction, -0.1F);
            if (target->kind == ITEM_SYURI && unit->kind == CHAR_WHIP) {
                effect_start(EFFECT_DEFLECT, target, unit, 1);
            }
            break;
        case ITEM_BULLT_00:
        case ITEM_BULLT_02:
        case ITEM_BULLT_04:
        case ITEM_BULLT_08:
        case ITEM_BULLT_10:
        case ITEM_BULLT_11:
        case ITEM_M_BLT_04:
        case ITEM_M_BLT_00:
        case ITEM_M_BLT_10:
            vector_normalize(direction, &target->velocities[0]);
            vector_scale(direction, direction, 0.1F);
            break;
        case ITEM_NCHAK:
        case ITEM_MCHAK:
        case ITEM_FLAIL:
        case ITEM_E_NCHAK:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            // use the item's first point unless a strike involves part 0 or 1.
            // the last such strike puts the point 0.2 from that part's origin
            // along its z axis, backward for part 0 and forward for part 1. the
            // striker can be a different item
            vector_copy3(position, &target->points[0]);
            for (int i = 0; i < CONTACT_STRIKES; i++) {
                if (unit->contacts[0].strikes[i].used) {
                    Vector offsets[2];
                    vector_set(&offsets[0], 0.0F, 0.0F, -0.2F, 1.0F);
                    vector_set(&offsets[1], 0.0F, 0.0F, 0.2F, 1.0F);
                    unsigned short part =
                        unit->contacts[0].strikes[i].striker_part;
                    if (part < 2) {
                        matrix_load_at(&target->matrices[0],
                                       &target_position->x);
                        matrix_multiply_wrapped(
                            &target->matrices[UNIT_OWN_MATRICES + part]);
                        matrix_current_transform_point(&position->x,
                                                       &offsets[part].x);
                    }
                }
            }
            break;
        case ITEM_AMY_GUN:
        case ITEM_M_A_GUN:
            matrix_copy(&matrix, &target->matrices[0]);
            matrix.m[12] = position->x;
            matrix.m[13] = position->y;
            matrix.m[14] = position->z;
            point_transform(&position->x, &effect_muzzle_point.x, &matrix);
            break;
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            for (int i = 0; i < CONTACT_STRIKES; i++) {
                if (unit->contacts[0].strikes[i].used) {
                    vector_copy3(position, &unit->contacts[0].strikes[i].point);
                    break;
                }
            }
            break;
        case ITEM_KATANA:
        case ITEM_NINJATOU:
        case ITEM_ONO:
        case ITEM_SM_SW:
        case ITEM_ZANBA:
        case ITEM_JYONINTO:
        case ITEM_SKATA:
        case ITEM_BOKU:
        case ITEM_YOTO:
        case ITEM_KOKU:
        case ITEM_SABER:
        case ITEM_YOTO2:
        case ITEM_BOKUX:
        case ITEM_SSABE:
        case ITEM_KUROTO:
        case ITEM_HANINTO:
        case ITEM_E_KATA:
        case ITEM_E_ZANBA:
        case ITEM_E_SKATA:
        case ITEM_E_BOKU:
        case ITEM_E_YOTO:
        case ITEM_E_KOKU:
        case ITEM_E_SABER:
        case ITEM_E_YOTO2:
        case ITEM_E_BOKUX:
        case ITEM_E_SSABE:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
        case ITEM_AKATOU:
        case ITEM_YOTO_1:
        case ITEM_YOTO_3:
            break;
        default:
            if (carrier) {
                if (carrier->kind != CHAR_BAT) {
                    vector_copy3(position, &unit->points[0]);
                    vector_subtract(direction, &target->positions[1],
                                    &target->positions[2]);
                    vector_set_length(direction, direction, -0.1F);
                } else {
                    vector_copy3(position, &carrier->points[2]);
                    vector_subtract(direction, &carrier->positions[1],
                                    &carrier->positions[2]);
                    vector_set_length(direction, direction, -0.1F);
                }
            } else {
                if (target->kind == ITEM_TM_TOGEK) {
                    vector_copy3(position, &unit->points[0]);
                    vector_set(direction, 0.0F, -0.1F, 0.0F, 0.0F);
                    matrix_pop(1);
                    return result;
                }
                vector_copy3(position, &unit->points[0]);
                vector_subtract(direction, &target->positions[1],
                                &target->positions[2]);
                vector_set_length(direction, direction, -0.1F);
            }
            break;
        }
        matrix_pop(1);
        break;
    }
    }
    return result;
}

#define SARW_HIT_SOUND                                                         \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_SGUN, 5) | SOUND_CUT_BY_HIT)

// play the dry hit sound for ITEM_SARW
void hit_sarw_sound(unsigned char kind, Unit *item, unsigned char volume_kind)
{
    if (item->kind == ITEM_SARW && volume_kind != VOLUME_WATER &&
        volume_kind != VOLUME_SPLASH) {
        effect_sound(kind, SARW_HIT_SOUND, &item->positions[0], item - units,
                     0);
    }
}

// record the hit on the weapon trail. clash enables blood from the victim
//
// @hack link: __forceinline keeps the search in hit_effect_start
__forceinline void trail_clash_set(Unit *target, unsigned short trail_kind,
                                   int clash, Unit *unit, unsigned char kind)
{
    Trail *trail = unit_trail_wrapped(target, trail_kind);
    if (trail) {
        trail->clash = clash;
        trail->clash_unit = unit;
        trail->clash_kind = kind;
    }
}

// @hack link: __forceinline keeps the start in hit_effect_start
__forceinline void haze_trail_start(Unit *target)
{
    Trail *trail = trail_start(target, TRAIL_HAZE, 2, 0);
    if (trail) {
        trail->held = 1;
        trail->life = 10;
        trail->color = 8;
        trail->effect_kind = EFFECT_SLASH_HAZE;
        trail->clash = 0;
        trail->clash_unit = 0;
    }
}

// @hack link: __forceinline keeps each start in hit_effect_start
__forceinline void effect_hit_debris_start_at(Unit *unit,
                                              const Vector *position,
                                              const Vector *direction)
{
    EffectHitDebrisStart at;
    vector_copy3(&at.position, position);
    vector_copy3(&at.direction, direction);
    effect_start(EFFECT_HIT_DEBRIS, unit, &at, 0);
}

#define HIT_5A_SHAKE 34
#define HIT_FLASH_SHAKE 25
#define HIT_MOTION_595_SHAKE 35

// CPU load thresholds for skipping rod impact particles and streaks
#define ROD_IMPACT_LOAD 95.0F
#define ROD_STREAKS_LOAD 105.0F
#define HIT_SPARKS_PARTICLES 10
#define HIT_PLAIN_SHOT_PARTICLES 6 // for a bullet or an ITEM_EX_SYURI
#define HIT_PLAIN_PARTICLES 3

void hit_effect_start(unsigned char kind, Unit *unit, Unit *other,
                      unsigned char clash)
{
    if (!unit || unit->family != UNIT_CHARACTER) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    Unit *target;
    if (other) {
        target = other;
    } else {
        if (info->struck_by[0].unit == UNIT_NONE) {
            return;
        }
        target = &units[info->struck_by[0].unit];
    }
    Unit *carrier = item_unit_carrier_or_owner(target);
    Vector position;
    Vector direction;
    unsigned short answer;
    if (target->family != UNIT_ITEM) {
        vector_copy3(&position, &unit->points[0]);
        vector_subtract(&direction, &target->positions[1],
                        &target->positions[2]);
        vector_set_length(&direction, &direction, 0.1F);
        answer = HIT_PLAIN;
    } else {
#ifdef NGB_ARM64
        // HIT_NONE leaves position unset. the xbox value is unknown, so choose
        // the item's own place
        vector_copy3(&position, &target->positions[0]);
#endif
        answer = hit_effect_place_and_choose(target, &position, &direction,
                                             kind, unit, carrier);
        if (answer == HIT_STOP) {
            return;
        }
    }
    hit_sarw_sound(kind, target, volumes_kind_at_up_y(&position.x, 0, 0));
    unit_trails_clash_end(target);
    if ((unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) &&
        unit_is_camera_faded(unit)) {
        effect_slot_start(EFFECT_RED_FLASH, 10, 1, 0, 0);
    }

    switch (kind) {
    case EFFECT_PUFF_HIT:
        vector_copy3(&particle.position, &position);
        particle.kind = EFFECT_PUFF_HIT;
        effect_rising_puffs_emit(&particle);
        if (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) {
            effect_request(EFFECT_RYU_HIT_FLASH, target, &particle.position, 1);
        }
        break;
    case EFFECT_OFFSET_PUFF_HIT: {
        EffectImpactStart start;
        vector_copy3(&particle.position, &position);
        particle.kind = EFFECT_OFFSET_PUFF_HIT;
        effect_rising_puffs_emit(&particle);
        if (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) {
            effect_request(EFFECT_RYU_HIT_FLASH, target, &particle.position, 1);
        }
        if (carrier &&
            (carrier->kind == CHAR_RYU || carrier->kind == CHAR_MURAI ||
             carrier->kind == CHAR_E_RYU)) {
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &particle.position,
                            &target->positions[0]);
            vector_normalize(&start.direction, &start.direction);
            start.variant = EFFECT_IMPACT_UNIT_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            camera_rig_shake_at(camera_system.current, HIT_5A_SHAKE,
                                &particle.position.x);
        }
        unsigned short variant = unit->contacts[0].strikes[0].part;
        effect_start(EFFECT_HIT_RECOLOR, unit, &variant, 0);
        if (!carrier || carrier->kind != CHAR_RYU ||
            !item_unit_owner_holds(0, ITEM_BG_PHYSI) ||
            !item_unit_in_listed_move(target, carrier)) {
            return;
        }
        // align the flash and streaks with the weapon's motion
        //
        // @hack redundant: several branches below set particle.velocity and
        // start.variant again before the streaks. the emitter reads neither
        vector_copy3(&start.position, &particle.position);
        vector_subtract(&start.direction, &target->positions[1],
                        &target->positions[2]);
        vector_normalize(&start.direction, &start.direction);
        vector_copy3(&direction, &start.direction);
        start.variant = EFFECT_IMPACT_LIT_FLASH;
        effect_start(EFFECT_IMPACT, target, &start, 0);
        effect_rising_puffs_emit(&particle);
        vector_set_length(&particle.velocity, &start.direction, 0.01F);
        start.variant = EFFECT_IMPACT_DOUBLE_RISE;
        effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                            &start.direction);
        camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                            &particle.position.x);
        return;
    }
    case EFFECT_HIT:
    case EFFECT_STRONG_HIT:
    case EFFECT_HEAVY_HIT:
        if (target->family != UNIT_ITEM || target->kind == ITEM_SPRAY) {
            return;
        }
        vector_copy3(&particle.position, &position);
        matrix_push(&target->matrices[0]);
        switch (target->kind) {
        case ITEM_MCHAK: {
            if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, 0, unit, kind);
            }
            if (!carrier || carrier->kind != CHAR_MURAI) {
                break;
            }
            EffectImpactStart start;
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &target->positions[1],
                            &target->positions[2]);
            vector_normalize(&start.direction, &start.direction);
            vector_copy3(&direction, &start.direction);
            start.variant = EFFECT_IMPACT_LIT_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_rising_puffs_emit(&particle);
            vector_set_length(&particle.velocity, &start.direction, 0.01F);
            start.variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                                &start.direction);
            camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                &particle.position.x);
            if (carrier->motion != 0x1b0) {
                break;
            }
            start.variant = EFFECT_IMPACT_CHARGE_TILTED;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
            heavy_hit_wait = HEAVY_HIT_WAIT;
            break;
        }
        case ITEM_CMNHAND:
            if (!carrier) {
                break;
            }
            switch (carrier->kind) {
            case CHAR_KAGE:
            case CHAR_KAGEX:
            case CHAR_S_KAG:
                if (answer != HIT_CLASH) {
                    break;
                }
                trail_clash_set(target, TRAIL_HAND, clash, unit, kind);
                trail_clash_set(target, TRAIL_OTHER_HAND, clash, unit, kind);
                break;
            }
            break;
        case ITEM_HAND: {
            if (!carrier) {
                break;
            }
            EffectImpactStart start;
            if ((carrier->kind == CHAR_CAT || carrier->kind == CHAR_G_CAT) &&
                carrier->motion == 0x1ae && heavy_hit_wait <= 0) {
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_PERPENDICULAR_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                start.variant = EFFECT_IMPACT_STAGGERED_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
            }
            if (carrier->kind != CHAR_MURAI || carrier->motion != 0x1b0) {
                break;
            }
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &target->positions[1],
                            &target->positions[2]);
            vector_normalize(&start.direction, &start.direction);
            vector_copy3(&direction, &start.direction);
            start.variant = EFFECT_IMPACT_CHARGE_TILTED;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
            heavy_hit_wait = HEAVY_HIT_WAIT;
            break;
        }
        case ITEM_ARW01:
            effect_start(EFFECT_ARW01_HIT, target, unit, 0);
            break;
        case ITEM_KATANA:
        case ITEM_HAMMER:
        case ITEM_SM_SW:
        case ITEM_ZANBA:
        case ITEM_SKATA:
        case ITEM_YOTO:
        case ITEM_KOKU:
        case ITEM_SABER:
        case ITEM_YOTO2:
        case ITEM_SSABE:
        case ITEM_E_KATA:
        case ITEM_E_HAMMER:
        case ITEM_E_ZANBA:
        case ITEM_E_SKATA:
        case ITEM_E_YOTO:
        case ITEM_E_KOKU:
        case ITEM_E_SABER:
        case ITEM_E_YOTO2:
        case ITEM_E_SSABE:
        case ITEM_E_HAMMER2:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
        case ITEM_YOTO_1:
        case ITEM_YOTO_3: {
            switch (answer) {
            case HIT_DEBRIS:
                effect_hit_debris_start_at(unit, &particle.position,
                                           &direction);
                break;
            case HIT_CLASH_WET:
                if (unit->kind == CHAR_FISH || unit->kind == CHAR_B_FISH) {
                    actor_start(unit, FISH_HIT_SCRIPT,
                                unit->contacts[0].strikes[0].part);
                }
                break;
            case HIT_CLASH:
                trail_clash_set(target, TRAIL_BLADE, clash, unit, kind);
                break;
            }
            if (target->kind == ITEM_KATANA || target->kind == ITEM_SKATA ||
                target->kind == ITEM_ZANBA || target->kind == ITEM_SABER ||
                target->kind == ITEM_SSABE || target->kind == ITEM_E_KATA ||
                target->kind == ITEM_E_SKATA || target->kind == ITEM_E_ZANBA ||
                target->kind == ITEM_E_ZANBA2 ||
                target->kind == ITEM_E_ZANBA3 || target->kind == ITEM_E_SABER ||
                target->kind == ITEM_E_SSABE) {
                if (!carrier) {
                    break;
                }
                if ((carrier->kind == CHAR_RYU && carrier->motion != 0x1a2) ||
                    (carrier->kind == CHAR_E_RYU && carrier->motion != 0x1a2)) {
                    haze_trail_start(target);
                }
            }
            break;
        }
        case ITEM_FLAIL:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            switch (answer) {
            case HIT_DEBRIS:
                effect_hit_debris_start_at(unit, &particle.position,
                                           &direction);
                break;
            case HIT_CLASH:
                trail_clash_set(target, TRAIL_BOTH_ENDS, clash, unit, kind);
                trail_clash_set(target, TRAIL_FIRST_PART, clash, unit, kind);
                trail_clash_set(target, TRAIL_SECOND_PART, clash, unit, kind);
                break;
            }
            if (carrier &&
                (carrier->kind == CHAR_RYU || carrier->kind == CHAR_E_RYU)) {
                EffectImpactStart start;
                vector_copy3(&start.position, &particle.position);
                vector_subtract(&start.direction, &target->positions[1],
                                &target->positions[2]);
                vector_normalize(&start.direction, &start.direction);
                vector_copy3(&direction, &start.direction);
                start.variant = EFFECT_IMPACT_LIT_FLASH;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                effect_rising_puffs_emit(&particle);
                vector_set_length(&particle.velocity, &start.direction, 0.01F);
                start.variant = EFFECT_IMPACT_DOUBLE_RISE;
                effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1,
                                    &start.position, &start.direction);
                camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                    &particle.position.x);
                if (carrier->motion == 0x6d3) {
                    start.variant = EFFECT_IMPACT_FACING_RUNS;
                    effect_start(EFFECT_IMPACT, target, &start, 0);
                    pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                    heavy_hit_wait = HEAVY_HIT_WAIT;
                }
            }
            haze_trail_start(target);
            break;
        case ITEM_NCHAK:
        case ITEM_E_NCHAK: {
            if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, 0, unit, kind);
            }
            if (!carrier ||
                (carrier->kind != CHAR_RYU && carrier->kind != CHAR_E_RYU)) {
                break;
            }
            EffectImpactStart start;
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &target->positions[1],
                            &target->positions[2]);
            vector_normalize(&start.direction, &start.direction);
            vector_copy3(&direction, &start.direction);
            start.variant = EFFECT_IMPACT_LIT_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_rising_puffs_emit(&particle);
            vector_set_length(&particle.velocity, &start.direction, 0.01F);
            start.variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                                &start.direction);
            camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                &particle.position.x);
            if (carrier->motion != 0x6d3) {
                break;
            }
            start.variant = EFFECT_IMPACT_FACING_RUNS;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
            heavy_hit_wait = HEAVY_HIT_WAIT;
            break;
        }
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3: {
            if (target->kind == ITEM_ROD3 || target->kind == ITEM_ROD2 ||
                target->kind == ITEM_E_ROD3 || target->kind == ITEM_E_ROD2) {
                switch (answer) {
                case HIT_CLASH:
                    trail_clash_set(target, TRAIL_BLADE, clash, unit, kind);
                    if (!carrier) {
                        break;
                    }
                    if ((carrier->motion == 0x83b || carrier->motion == 0x83d ||
                         carrier->motion == 0x850) &&
                        unit->contacts[0].strikes[0].used == 1) {
                        Vector offsets[2] = {{0.0F, -1.5F, 0.0F, 1.0F},
                                             {0.0F, 1.5F, 0.0F, 1.0F}};
                        unsigned char part =
                            unit->contacts[0].strikes[0].striker_part;
                        if (part < 2) {
                            Vector *offset = &offsets[part];
                            Vector aim;
                            matrix_push(0);
                            matrix_load_at(&target->matrices[0],
                                           &target->positions[0].x);
                            matrix_multiply(
                                &target->matrices[UNIT_OWN_MATRICES]);
                            matrix_current_transform_direction(&aim.x,
                                                               &offset->x);
                            matrix_current_transform_point(&offset->x,
                                                           &offset->x);
                            matrix_pop(1);
                            effect_hit_emit(&aim, unit, offset);
                        }
                    }
                    break;
                case HIT_DEBRIS:
                    effect_hit_debris_start_at(unit, &particle.position,
                                               &direction);
                    break;
                }
            } else if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, 0, unit, kind);
            }
            if (carrier &&
                (carrier->kind == CHAR_RYU || carrier->kind == CHAR_E_RYU)) {
                EffectImpactStart start;
                vector_copy3(&start.position, &particle.position);
                vector_subtract(&start.direction, &target->positions[1],
                                &target->positions[2]);
                vector_normalize(&start.direction, &start.direction);
                vector_copy3(&direction, &start.direction);
                start.variant = EFFECT_IMPACT_LIT_FLASH;
                if (system_state.cpu_load < ROD_IMPACT_LOAD) {
                    effect_start(EFFECT_IMPACT, target, &start, 0);
                    effect_rising_puffs_emit(&particle);
                    vector_set_length(&particle.velocity, &start.direction,
                                      0.01F);
                }
                if (system_state.cpu_load < ROD_STREAKS_LOAD) {
                    start.variant = EFFECT_IMPACT_DOUBLE_RISE;
                    effect_streaks_emit(target, EFFECT_STREAKS_ROD_HIT, 1,
                                        &start.position, &start.direction);
                }
                effect_start(EFFECT_ROD_HIT, target, &start, 0);
                camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                    &particle.position.x);
            }
            break;
        }
        case ITEM_BOKU:
        case ITEM_E_BOKU: {
            if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, 0, unit, kind);
            }
            if (!carrier ||
                (carrier->kind != CHAR_RYU && carrier->kind != CHAR_E_RYU)) {
                break;
            }
            EffectImpactStart start;
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &target->positions[1],
                            &target->positions[2]);
            vector_normalize(&start.direction, &start.direction);
            vector_copy3(&direction, &start.direction);
            start.variant = EFFECT_IMPACT_LIT_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_rising_puffs_emit(&particle);
            vector_set_length(&particle.velocity, &start.direction, 0.01F);
            start.variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                                &start.direction);
            camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                &particle.position.x);
            break;
        }
        case ITEM_BOKUX:
        case ITEM_E_BOKUX: {
            if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, 0, unit, kind);
            }
            if (!carrier ||
                (carrier->kind != CHAR_RYU && carrier->kind != CHAR_E_RYU)) {
                break;
            }
            EffectImpactStart start;
            vector_copy3(&start.position, &particle.position);
            vector_subtract(&start.direction, &particle.position,
                            &target->positions[0]);
            vector_normalize(&start.direction, &start.direction);
            vector_copy3(&direction, &start.direction);
            short variant = EFFECT_WEAPON_FLASH_GROW;
            effect_request(EFFECT_WEAPON_FLASH, &units[0], &variant, 1);
            vector_set_length(&particle.velocity, &start.direction, 0.01F);
            start.variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                                &start.direction);
            camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                &particle.position.x);
            break;
        }
        case ITEM_FU_SYURI:
        case ITEM_FU_SYU2:
        case ITEM_E_FU_SYU: {
            if (!carrier ||
                (carrier->kind != CHAR_RYU && carrier->kind != CHAR_HANIN &&
                 carrier->kind != CHAR_E_RYU)) {
                break;
            }
            EffectImpactStart start;
            vector_copy3(&start.position, &target->positions[0]);
            vector_subtract(&start.direction, &target->positions[1],
                            &target->positions[2]);
            vector_normalize(&start.direction, &start.direction);
            start.variant = EFFECT_IMPACT_LIT_FLASH;
            effect_start(EFFECT_IMPACT, target, &start, 0);
            effect_rising_puffs_emit(&particle);
            vector_set_length(&particle.velocity, &start.direction, 0.01F);
            start.variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_streaks_emit(target, EFFECT_STREAKS_HIT, 1, &start.position,
                                &start.direction);
            camera_rig_shake_at(camera_system.current, HIT_FLASH_SHAKE,
                                &particle.position.x);
            break;
        }
        case ITEM_AMY_GUN:
        case ITEM_NINJATOU:
        case ITEM_SAI:
        case ITEM_ONO:
        case ITEM_G_FL:
        case ITEM_SPEAR:
        case ITEM_DO_SW:
        case ITEM_MU_SW:
        case ITEM_SD_SW:
        case ITEM_SAMY_GUN:
        case ITEM_S_SPR:
        case ITEM_JYONINTO:
        case ITEM_KUROTO:
        case ITEM_HANINTO:
        case ITEM_M_A_GUN:
        case ITEM_AKATOU:
        case ITEM_GINTOU:
            if (answer == HIT_CLASH) {
                trail_clash_set(target, TRAIL_BLADE, clash, unit, kind);
            }
            break;
        }
        matrix_pop(1);
        vector_copy3(&particle.velocity, &direction);
        if (carrier &&
            (carrier->kind == CHAR_RYU || carrier->kind == CHAR_E_RYU)) {
            EffectImpactStart start;
            switch (carrier->motion) {
            case RYU_MOTION_SHADE_FLASH_547:
            case RYU_MOTION_SHADE_FLASH_548:
            case RYU_MOTION_SHADE_FLASH_549:
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction,
                                 (Vector *)&carrier->matrices[0]._31);
                start.variant = EFFECT_IMPACT_LAYERED_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                start.variant = EFFECT_IMPACT_FACING_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                effect_slot_start(EFFECT_SHADE_FLASH, 8, 0, 0, 0);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            case RYU_MOTION_HEAVY_IMPACT_9:
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_FACING_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            case RYU_MOTION_HEAVY_ONLY:
            case RYU_MOTION_HEAVY_1D3:
            case RYU_MOTION_HEAVY_1D5:
            case RYU_MOTION_HEAVY_1EA:
            case RYU_MOTION_HEAVY_1EE:
            case RYU_MOTION_HEAVY_6D6:
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_LAYERED_RUNS;
                if (carrier->motion != RYU_MOTION_HEAVY_ONLY) {
                    effect_start(EFFECT_IMPACT, target, &start, 0);
                }
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            case RYU_MOTION_CAMERA_SHAKE:
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_TILTED;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                camera_rig_shake_at(camera_system.current, HIT_MOTION_595_SHAKE,
                                    &start.position.x);
                break;
            case RYU_MOTION_DOUBLE_IMPACT:
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_LAYERED_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                start.variant = EFFECT_IMPACT_FACING_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            // both delays use the player's move timer regardless of who carries
            // the weapon
            case RYU_MOTION_HEAVY_FROM_79:
                if (unit_move_steps_at(0) < 79) {
                    break;
                }
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_FACING_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            case RYU_MOTION_HEAVY_FROM_36:
                if (unit_move_steps_at(0) < 36) {
                    break;
                }
                if (heavy_hit_wait > 0) {
                    break;
                }
                vector_copy3(&start.position, &target->positions[0]);
                vector_normalize(&start.direction, &carrier->velocities[0]);
                start.variant = EFFECT_IMPACT_FACING_RUNS;
                effect_start(EFFECT_IMPACT, target, &start, 0);
                pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 5, &start);
                heavy_hit_wait = HEAVY_HIT_WAIT;
                break;
            }
            unsigned short variant = unit->contacts[0].strikes[0].part;
            effect_start(EFFECT_HIT_RECOLOR, unit, &variant, 0);
        }
        if (hit_flash_armed) {
            effect_start(EFFECT_ARMED_FLASH, target, &particle.position, 0);
            hit_flash_armed = 0;
        }
        if (carrier && kind == EFFECT_HEAVY_HIT && heavy_hit_wait <= 0) {
            pending_effect_add(EFFECT_HEAVY_HIT, carrier, 1, 3, other);
            heavy_hit_wait = HEAVY_HIT_WAIT;
        }
        Vector spread;
        Vector along;
        switch (answer) {
        case HIT_DAINA:
            effect_request(EFFECT_DAINA_HIT_OTHER, target, unit, 1);
            break;
        case HIT_SUMAU: {
            short variant = EFFECT_SUMAU_HIT;
            effect_request(EFFECT_SUMAU, target, &variant, 1);
            break;
        }
        case HIT_CLASH:
        case HIT_CLASH_WET:
            if (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) {
                effect_request(EFFECT_RYU_HIT_FLASH, target, &particle.position,
                               1);
            }
            break;
        case HIT_SPARKS: {
            EffectLightStart light;
            light.preset = EFFECT_LIGHT_PRESET_YELLOW;
            light.group = 0;
            light.priority = 0;
            light.unk_0 = 0;
            light.steps = 9;
            effect_start_at(EFFECT_POINT_LIGHT, &particle.position.x, &light, 0,
                            0);
            vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
            particle.kind = EFFECT_BLADE_SPARKS;
            particle.life = 20;
            particle.color = color_pack(effect_colors[2]);
            particle.fall = 1.2F;
            particle.trail_count = 2;
            particle.model = burst_strips->model;
            particle.meshes = burst_strips->meshes;
            for (int i = 0; i < particle.trail_count; i++) {
                vector_copy3(&particle.trail[i], &particle.position);
            }
            for (int i = 0; i < HIT_SPARKS_PARTICLES; i++) {
                particle_emit(burst_strips, &particle, &spread.x);
            }
            break;
        }
        case HIT_PLAIN_WET:
            if (unit->kind == CHAR_FISH || unit->kind == CHAR_B_FISH) {
                actor_start(unit, FISH_HIT_SCRIPT,
                            unit->contacts[0].strikes[0].part);
            }
            break;
        case HIT_PLAIN: {
            EffectBloodRecord *record =
                (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
            if (!record) {
                return;
            }
            ParticleList *list = record->list;
            if (!list) {
                return;
            }
            unsigned short count;
            switch (target->kind) {
            case ITEM_EX_SYURI:
            case ITEM_BULLT_00:
            case ITEM_BULLT_01:
            case ITEM_BULLT_02:
            case ITEM_BULLT_04:
            case ITEM_BULLT_08:
            case ITEM_BULLT_10:
            case ITEM_BULLT_11:
            case ITEM_M_BLT_04:
            case ITEM_M_BLT_00:
            case ITEM_M_BLT_10:
            case ITEM_E_EX_SYU:
                vector_copy3(&particle.position, &unit->positions[0]);
                particle.position.y += 1.0F;
                count = HIT_PLAIN_SHOT_PARTICLES;
                break;
            default:
                vector_add(&particle.position, &particle.position,
                           &target->velocities[0]);
                count = HIT_PLAIN_PARTICLES;
                break;
            }
            vector_scale(&spread, &particle.velocity, 10.0F);
            particle.color = color_pack(effect_colors[0]);
            particle.fall = 0.1F;
            // null for plain blood and the CC variant
            particle.unit = record->unit;
            unsigned char particle_kind = record->kind;
            particle.kind = particle_kind;
            particle.model = list->model;
            if (particle_kind != EFFECT_BLOOD_UNIT_MODEL_EFFECT) {
                particle.meshes = list->meshes;
                particle.collides = 1;
                particle.mesh = particle.meshes->first;
                particle.life = particle.meshes->life;
            } else {
                particle.meshes = 0;
                particle.collides = 0;
                particle.mesh = 0x3f;
                particle.life = 30;
            }
            vector_set(&particle.size, 1.6F, 1.6F, 1.6F, 0.0F);
            // @hack redundant: these three items normalize along twice
            if (target->kind == ITEM_FU_SYURI || target->kind == ITEM_FU_SYU2 ||
                target->kind == ITEM_E_FU_SYU) {
                vector_set_length(&along, &particle.velocity, 1.0F);
            } else {
                vector_subtract(&along, &target->positions[2],
                                &target->positions[1]);
            }
            vector_normalize(&along, &along);
            // tilt the particles toward the camera while keeping up
            // perpendicular to along
            {
                Vector to_camera;
                vector_subtract(&to_camera, &camera.position,
                                &target->positions[1]);
                Vector side;
                // @bug arithmetic: matrix_angle_radians_xyz expects rows of
                // length 1. leaving side unnormalized skews the y rotation
                // unless side.z is zero or side already has length 1
                vector_cross(&side, &along, &to_camera);
                Vector up;
                vector_cross(&up, &side, &along);
                vector_normalize(&up, &up);
                Matrix facing;
                matrix_current_get(&facing);
                facing._21 = along.x;
                facing._22 = along.y;
                facing._23 = along.z;
                facing._11 = side.x;
                facing._12 = side.y;
                facing._13 = side.z;
                facing._31 = up.x;
                facing._32 = up.y;
                facing._33 = up.z;
                float angles[3];
                matrix_angle_radians_xyz(angles, &facing);
                particle.angles.x = angles[0];
                particle.angles.y = angles[1];
                particle.angles.z = angles[2];
            }
            for (int i = 0; i < count; i++) {
                particle_emit(list, &particle, &spread.x);
            }
            break;
        }
        }
        break;
    }
}
