// the effects themselves: their release, and each kind's update and draw

#include "effect/kinds.h"
#include "character/defeat.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/update.h"
#include "game/frame.h"
#include "lighting/effect_light.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/meshes.h"
#include "unit/unit.h"

static inline void effect_update_nothing(Effect *effect)
{
}
// @hack redundant: a Vector cleared for nothing
static inline void effect_draw_nothing(Effect *effect)
{
    Vector unread = {};
}

void effects_end_but_item_glows(void)
{
    for (int i = 0; i < EFFECTS; i++) {
        if (effects[i].kind != EFFECT_ITEM_GLOW) {
            effect_release(&effects[i]);
        }
    }
}

void effect_release(Effect *effect)
{
    if (effect->light != EFFECT_NO_LIGHT) {
        effect_light_release(effect->light);
    }
    if (effect->node && effect->model->nodes.first) {
        node_remove(&effect->model->nodes, effect->node);
    }
    for (int i = 0; i < EFFECT_ARRAY_LENGTH; i++) {
        if (effect->nodes[i] && effect->model->nodes.first) {
            node_remove(&effect->model->nodes, effect->nodes[i]);
        }
    }
    if (effect->ends_linked && effect->linked) {
        effect_release(effect->linked);
    }
    if (effect->unit &&
        (effect->kind == EFFECT_DEFEAT ||
         effect->kind == EFFECT_WRECK_SPARKS) &&
        effect->unit->family == UNIT_CHARACTER) {
        unit_held_effect_done[effect->unit - units] = HELD_EFFECT_DONE;
    }
    if (effect->other &&
        (effect->kind == EFFECT_DEFEAT ||
         effect->kind == EFFECT_WRECK_SPARKS) &&
        effect->other->family == UNIT_CHARACTER) {
        unit_held_effect_done[effect->other - units] = HELD_EFFECT_DONE;
    }
    if (effect->kind == EFFECT_DEFEAT &&
        effect->variant == EFFECT_DEFEAT_GROWING_SHAPES) {
        frame_rate_request_60();
    }
    effect_reset(effect);
}

void effect_reset(Effect *effect)
{
    effect->used = 0;
    effect->bound = 1;
    effect->unk_14c = 1;
    effect->animates = 1;
    effect->age = 0;
    effect->frame = 0;
    effect->kind = 0;
    effect->unit = 0;
    effect->other = 0;
    effect->position.x = 0.0F;
    effect->position.y = 0.0F;
    effect->position.z = 0.0F;
    effect->position.w = 0.0F;
    effect->fade = 1.0F;
    effect->at_end = EFFECT_END_AT_END;
    effect->variant = 0;
    effect->angles[0] = 0.0F;
    effect->angles[1] = 0.0F;
    effect->angles[2] = 0.0F;
    effect->model = 0;
    effect->ends_linked = 0;
    effect->light = EFFECT_NO_LIGHT;
    effect->node = 0;
    effect->linked = 0;
    for (int i = 0; i < EFFECT_ARRAY_LENGTH; i++) {
        vector_set(&effect->vectors[i], 0.0F, 0.0F, 0.0F, 0.0F);
        effect->words[i] = 0;
        effect->nodes[i] = 0;
    }
}

// the alpha that each mesh loses a step, and the scale the growing one gains
#define EFFECT_HIT_DEBRIS_STEP 0.1F
#define EFFECT_ROD_HIT_TURN_STEP 0.15F // in radians
#define EFFECT_ROD_HIT_MOVE_STEP 0.05F

void effects_update(void)
{
    // @hack spelling: a pointer beside the count in place of effects[i]
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->used != 1) {
            continue;
        }
        if (effect->bound) {
            if (effect->kind == EFFECT_WRECK_SPARKS ||
                effect->kind == EFFECT_DEFEAT) {
                unit_used_by_effects[effect->unit - units] = 1;
            } else {
                Unit *unit = effect->unit;
                if (unit->family == UNIT_CHARACTER &&
                    unit->alpha < FADED_ALPHA && !unit_undefeated(unit)) {
                    // the step continues to write to the freed slot. the next
                    // start or effect_take resets those fields
                    effect_release(effect);
                } else {
                    unit_used_by_effects[unit - units] = 1;
                }
            }
        }
        if (effect->life > 0 && effect->age > effect->life) {
            if (effect->kind == EFFECT_DEFEAT ||
                effect->kind == EFFECT_WRECK_SPARKS) {
                unit_held_effect_done[effect->unit - units] = HELD_EFFECT_DONE;
            }
            effect_release(effect);
        } else {
            if (effect->life > 0) {
                // @hack spelling: multiply by the reciprocal before
                // subtracting, in place of age / life
                effect->fade = 1.0F - (1.0F / effect->life) * effect->age;
            } else {
                effect->fade = 1.0F;
            }
            if (effect->animates) {
                // @bug memory: a kind from EFFECT_MESH_KINDS up reads past
                // effect_meshes. EFFECT_PLAYER_BLOOD_BURST finds a period of 0
                // there, and ends at its first update. EFFECT_WEAPON_FLASH,
                // EFFECT_KASEK, EFFECT_BLAST_00, EFFECT_ROD_HIT and 0xed find
                // a last frame below their first, and never advance
                EffectMeshes *meshes = &EFFECT_KIND_MESHES(effect->kind);
                if (effect->frame <= meshes->last) {
                    if (!meshes->period) {
                        effect_release(effect);
                        continue;
                    }
                    // @bug logic: advancing at age zero ends effects with
                    // EFFECT_END_AT_END one period early. both single-mesh
                    // carrier flashes end on the first update and draw at most
                    // once
                    if (effect->age % meshes->period == 0) {
                        effect->frame++;
                        if (effect->frame > meshes->last) {
                            switch (effect->at_end) {
                            case EFFECT_END_AT_END:
                                effect_release(effect);
                                continue;
                            case EFFECT_HOLD_AT_END:
                                effect->frame = meshes->last;
                                break;
                            case EFFECT_LOOP_AT_END:
                                effect->frame = meshes->first;
                                break;
                            }
                        }
                    }
                }
            }
            switch (effect->kind) {
            case EFFECT_SOHEI_MAGIC:
                effect_sohei_magic_update(effect);
                break;
            case EFFECT_SOHEI_MESH:
                effect_sohei_mesh_update(effect);
                break;
            case EFFECT_WEAPON_OVERLAY:
                effect_weapon_overlay_update(effect);
                break;
            case EFFECT_KATANA_OVERLAY:
                effect_katana_overlay_update(effect);
                break;
            case EFFECT_KATANA_SWELL:
                effect_katana_swell_update(effect);
                break;
            case EFFECT_WEAPON_SPARKS:
                effect_weapon_sparks_update(effect);
                break;
            case EFFECT_DA_STAMP:
                effect_da_stamp_update(effect);
                break;
            case EFFECT_DA_RAIL:
                effect_da_rail_update(effect);
                break;
            case EFFECT_DAINA_HIT:
                effect_daina_hit_update(effect);
                break;
            case EFFECT_DAINA_PLAYER:
                effect_daina_player_emit_shapes(effect->model);
                break;
            case EFFECT_PART_FLICKER:
                effect_d1_update(effect);
                break;
            case EFFECT_KAGE_PUFFS:
                effect_kage_puffs_update(effect);
                break;
            case EFFECT_KAGE_GLOW:
                effect_kage_glow_update(effect);
                break;
            case EFFECT_SYURI_COPIES:
                effect_syuri_copies_update(effect);
                break;
            case EFFECT_STRETCH_FADE:
                effect_3b_update(effect);
                break;
            case EFFECT_ARROW_STREAK:
                effect_arrow_streak_update(effect);
                break;
            case EFFECT_ARW03_BLAST:
                effect_arw03_blast_update(effect);
                break;
            case EFFECT_BLADE_GLINT:
                effect_blade_glint_update(effect);
                break;
            case EFFECT_BULLET_BURST:
                effect_bullet_burst_update(effect);
                break;
            case EFFECT_ARW01_TRAIL:
                effect_arw01_trail_update(effect);
                break;
            case EFFECT_ARW01_HIT:
                effect_arw01_hit_update(effect);
                break;
            case EFFECT_GUNSHOT:
                effect_gunshot_update(effect);
                break;
            case EFFECT_STICK_GLOW:
                effect_stick_glow_update(effect);
                break;
            case EFFECT_MARUB:
                switch (effect->variant) {
                case EFFECT_MARUB_BALL:
                    effect_marub_ball_update(effect);
                    break;
                case EFFECT_MARUB_BALL_BURST:
                    effect_marub_ball_burst_update(effect);
                    break;
                case EFFECT_MARUB_BEAM_Y:
                case EFFECT_MARUB_BEAM_X:
                    effect_marub_beam_update(effect);
                    break;
                case EFFECT_MARUB_FLASH:
                    effect_marub_flash_update(effect);
                    break;
                case EFFECT_MARUB_SHRINKING_BURST:
                    effect_marub_shrinking_burst_update(effect);
                    break;
                case EFFECT_MARUB_PART_DRIFT:
                    effect_marub_part_drift_update(effect);
                    break;
                }
                break;
            case EFFECT_ARUMA:
                effect_aruma_update(effect);
                break;
            case EFFECT_FURAU_ICE:
                switch (effect->variant) {
                case EFFECT_FURAU_ICE_PIECE:
                    effect_furau_ice_piece_update(effect);
                    break;
                case EFFECT_FURAU_ICE_STAND:
                    effect_furau_ice_stand_update(effect);
                    break;
                case EFFECT_FURAU_ICE_TRAIL:
                    effect_furau_ice_trail_update(effect);
                    break;
                }
                break;
            case EFFECT_BONE_TAIL:
                effect_bone_tail_update(effect);
                break;
            case EFFECT_BONE_BURST:
                effect_bone_burst_update(effect);
                break;
            case EFFECT_YOKU_BEAM:
                effect_yoku_beam_update(effect);
                break;
            case EFFECT_BEAM_BURST:
                effect_beam_burst_update(effect);
                break;
            case EFFECT_BLAST_00:
                effect_blast_00_update(effect);
                break;
            case EFFECT_OK_LASER_BEAM:
                effect_ok_laser_beam_update(effect);
                break;
            case EFFECT_OK_LASER_BURST:
                effect_ok_laser_burst_update(effect);
                break;
            case EFFECT_DEFEAT:
                effect_defeat_update(effect);
                break;
            case EFFECT_CHARACTER_VARIANT:
                effect_80_update(effect);
                break;
            case EFFECT_MSQUARE:
                effect_msquare_update(effect);
                break;
            case EFFECT_WARP:
                effect_warp_update(effect);
                break;
            case EFFECT_REVIVE:
                effect_revive_update(effect);
                break;
            case EFFECT_FIRE_NINPO:
                effect_fire_ninpo_update(effect);
                break;
            case EFFECT_KAEN_BALL:
                effect_kaen_ball_update(effect);
                break;
            case EFFECT_ONIBI:
                effect_onibi_update(effect);
                break;
            case EFFECT_PLAYER_BILLBOARDS:
                effect_a0_update(effect);
                break;
            case EFFECT_HYOGA:
                effect_hyoga_update(effect);
                break;
            case EFFECT_HYOGA_PIECES:
                effect_hyoga_pieces_update(effect);
                break;
            case EFFECT_SPARK:
                effect_spark_update(effect);
                break;
            case EFFECT_KL_TWIST:
                effect_kl_twist_update(effect);
                break;
            case EFFECT_HIT_DEBRIS:
                effect->hit_debris.still_mesh_scale.w -= EFFECT_HIT_DEBRIS_STEP;
                effect->hit_debris.growing_mesh_scale.x +=
                    EFFECT_HIT_DEBRIS_STEP;
                effect->hit_debris.growing_mesh_scale.y +=
                    EFFECT_HIT_DEBRIS_STEP;
                effect->hit_debris.growing_mesh_scale.z +=
                    EFFECT_HIT_DEBRIS_STEP;
                effect->hit_debris.growing_mesh_scale.w -=
                    EFFECT_HIT_DEBRIS_STEP;
                break;
            case EFFECT_KASEK_DEBRIS:
                effect_kasek_debris_update(effect);
                break;
            case EFFECT_IMPACT:
                effect_impact_update(effect);
                break;
            // @hack redundant: explicit cases for kinds with no update
            case EFFECT_RYU_HIT_FLASH:
            case EFFECT_SPARK_BOLT:
            case EFFECT_GLINT:
            case EFFECT_WEAPON_FLASH:
            case EFFECT_DEFLECT:
            case EFFECT_EMPTY:
                effect_update_nothing(effect);
                break;
            case EFFECT_BOMB_BURST:
                effect_bomb_burst_update(effect);
                break;
            case EFFECT_WRECK_BURST:
                effect_wreck_burst_update(effect);
                break;
            case EFFECT_POINT_LIGHT:
                effect_point_light_update(effect);
                break;
            case EFFECT_DOKU_AURA:
                effect_doku_aura_update(effect);
                break;
            case EFFECT_S_DOK_AURA:
                effect_s_dok_aura_update(effect);
                break;
            case EFFECT_PULSING_SPURT:
                effect_pulsing_spurt_update(effect);
                break;
            case EFFECT_SWAT:
                effect_swat_update(effect);
                break;
            case EFFECT_ARMY:
                effect_army_update(effect);
                break;
            case EFFECT_UFO:
                effect_ufo_update(effect);
                break;
            case EFFECT_TANK:
                effect_tank_update(effect);
                break;
            case EFFECT_HELI:
                effect_heli_update(effect);
                break;
            case EFFECT_TRUCK_SHOT:
                effect_truck_shot_update(effect);
                break;
            case EFFECT_DOKU:
                effect_doku_update(effect);
                break;
            case EFFECT_S_DOK:
                effect_s_dok_update(effect);
                break;
            case EFFECT_CHARGE_FULL:
                effect_charge_full_update(effect);
                break;
            case EFFECT_CHARGE_RISING:
                effect_charge_rising_update(effect);
                break;
            case EFFECT_MOTES:
                effect_motes_update(effect);
                break;
            case EFFECT_HIT_RECOLOR:
                effect_hit_recolor_update(effect);
                break;
            case EFFECT_PART_SPURT:
                effect_part_spurt_update(effect);
                break;
            case EFFECT_KASEK:
                effect_kasek_update(effect);
                break;
            case EFFECT_ZANBA:
                effect_zanba_update(effect);
                break;
            case EFFECT_BOKU:
                effect_boku_update(effect);
                break;
            case EFFECT_YOTO:
                effect_yoto_update(effect);
                break;
            case EFFECT_SM_SY:
                effect_sm_sy_update(effect);
                break;
            case EFFECT_DRAGN:
                effect_dragn_update(effect);
                break;
            case EFFECT_KOKU:
                effect_koku_update(effect);
                break;
            case EFFECT_FU_SYURI:
                effect_fu_syuri_update(effect);
                break;
            case EFFECT_HITODAMA:
                effect_hitodama_update(effect);
                break;
            case EFFECT_KOTEI:
                effect_kotei_update(effect);
                break;
            case EFFECT_SUMAU:
                effect_sumau_update(effect);
                break;
            case EFFECT_UNAGI_BALL:
                effect_unagi_ball_update(effect);
                break;
            case EFFECT_GROUND_IMPACT:
                effect_ground_impact_update(effect);
                break;
            case EFFECT_WRECK_SPARKS:
                effect_wreck_sparks_update(effect);
                break;
            case EFFECT_RAY_FLARE:
                effect_ray_flare_update(effect);
                break;
            case EFFECT_ENMY_BL:
                effect_enmy_bl_update(effect);
                break;
            case EFFECT_ITEM_GLOW:
                effect_item_glow_update(effect);
                break;
            case EFFECT_BODY_PUFFS:
                effect_body_puffs_update(effect);
                break;
            case EFFECT_ROD_HIT:
                effect->rod_hit.turn += EFFECT_ROD_HIT_TURN_STEP;
                effect->rod_hit.offset.y += EFFECT_ROD_HIT_MOVE_STEP;
                break;
            case EFFECT_DROP_COLLECT:
                effect_drop_collect_update(effect);
                break;
            case EFFECT_ROD_RISE:
                effect_rod_rise_update(effect);
                break;
            case EFFECT_ROD_SPREAD:
                effect_rod_spread_update(effect);
                break;
            case EFFECT_BREATH_PULSE:
                effect_breath_pulse_update(effect);
                break;
            case EFFECT_SCENE_BLOOD:
                effect_scene_blood_update(effect);
                break;
            case EFFECT_OVERHEAD_OVERLAY:
                effect_overhead_overlay_update(effect);
                break;
            case EFFECT_PLAYER_BLOOD_SPRAY:
                effect_player_blood_spray_update(effect);
                break;
            case EFFECT_TOGGLE_OFF_FLASH:
                effect_toggle_off_flash_update(effect);
                break;
            case EFFECT_TOGGLE_FLASH:
                effect_toggle_flash_update(effect);
                break;
            case EFFECT_TITAN_SWORD:
                effect_titan_sword_update(effect);
                break;
            case EFFECT_T_FIRE:
                effect_t_fire_update(effect);
                break;
            }
        }
        effect->age++;
    }
}

void effects_queue(void)
{
    // @hack spelling: a pointer beside the count in place of effects[i]
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->used != 1) {
            continue;
        }
        if (effect->bound && effect_unit_gone(effect)) {
            effect_release(effect);
            continue;
        }
        switch (effect->kind) {
        // @hack redundant: explicit cases for kinds with no draw, here and for
        // EFFECT_MARUB_PART_DRIFT
        case EFFECT_SCATTERED_LIGHT:
        case EFFECT_STATIC_LOOP:
        case EFFECT_YOKU_BEAM_POINT:
        case EFFECT_REVIVE:
        case EFFECT_KASEK_DEBRIS:
        case EFFECT_WEAPON_SPARKS:
        case EFFECT_PULSING_SPURT:
        case EFFECT_CHARGE_FULL:
        case EFFECT_MOTES:
        case EFFECT_PART_SPURT:
        case EFFECT_ARW03_BLAST:
        case EFFECT_DAINA_HIT:
        case EFFECT_SM_SY:
        case EFFECT_CHARGE_RISING:
        case EFFECT_EMPTY:
            effect_draw_nothing(effect);
            break;
        case EFFECT_DA_STAMP:
            effect_da_stamp_draw(effect);
            break;
        case EFFECT_DA_RAIL:
            effect_da_rail_draw(effect);
            break;
        case EFFECT_PART_FLICKER:
            effect_d1_draw(effect);
            break;
        case EFFECT_SOHEI_SCATTER:
            effect_sohei_scatter_draw(effect);
            break;
        case EFFECT_SOHEI_MESH:
            effect_sohei_mesh_draw(effect);
            break;
        case EFFECT_WEAPON_OVERLAY:
            effect_weapon_overlay_draw(effect);
            break;
        case EFFECT_KATANA_OVERLAY:
            effect_katana_overlay_draw(effect);
            break;
        case EFFECT_KATANA_SWELL:
            effect_katana_swell_draw(effect);
            break;
        case EFFECT_GLINT:
            effect_glint_draw(effect);
            break;
        case EFFECT_SOHEI_MAGIC:
            switch (effect->variant) {
            case EFFECT_SOHEI_MAGIC_FLARE_SKINNED:
            case EFFECT_SOHEI_MAGIC_FLARE:
                effect_sohei_magic_flare_draw(effect);
                break;
            case EFFECT_SOHEI_MAGIC_SHOWN:
            case EFFECT_SOHEI_MAGIC_FADING:
            case EFFECT_SOHEI_MAGIC_BURST:
                effect_sohei_magic_item_draw(effect);
                break;
            }
            break;
        case EFFECT_VELOCITY_ALIGNED:
            effect_69_draw(effect);
            break;
        case EFFECT_IMPACT:
            effect_impact_draw(effect);
            break;
        case EFFECT_BOMB_BURST:
            effect_bomb_burst_draw(effect);
            break;
        case EFFECT_WRECK_BURST:
            effect_wreck_burst_draw(effect);
            break;
        case EFFECT_MARUB:
            switch (effect->variant) {
            case EFFECT_MARUB_BALL:
                effect_marub_ball_draw(effect);
                break;
            case EFFECT_MARUB_BALL_BURST:
                effect_marub_ball_burst_draw(effect);
                break;
            case EFFECT_MARUB_BEAM_Y:
            case EFFECT_MARUB_BEAM_X:
                effect_marub_beam_draw(effect);
                break;
            case EFFECT_MARUB_FLASH:
                effect_marub_flash_draw(effect);
                break;
            case EFFECT_MARUB_SHRINKING_BURST:
                effect_marub_shrinking_burst_draw(effect);
                break;
            case EFFECT_MARUB_PILLAR:
                effect_marub_pillar_draw(effect);
                break;
            case EFFECT_MARUB_PART_DRIFT:
                effect_draw_nothing(effect);
                break;
            }
            break;
        case EFFECT_ARUMA:
            effect_aruma_draw(effect);
            break;
        case EFFECT_FURAU_ICE:
            switch (effect->variant) {
            case EFFECT_FURAU_ICE_PIECE:
                effect_furau_ice_piece_draw(effect);
                break;
            case EFFECT_FURAU_ICE_STAND:
                effect_furau_ice_stand_draw(effect);
                break;
            }
            break;
        case EFFECT_BONE_TAIL:
            effect_bone_tail_draw(effect);
            break;
        case EFFECT_BONE_BURST:
            effect_bone_burst_draw(effect);
            break;
        case EFFECT_YOKU_BEAM:
            effect_yoku_beam_draw(effect);
            break;
        case EFFECT_BEAM_BURST:
            effect_beam_burst_draw(effect);
            break;
        case EFFECT_OK_LASER_BEAM:
            effect_ok_laser_beam_draw(effect);
            break;
        case EFFECT_OK_LASER_BURST:
            effect_ok_laser_burst_draw(effect);
            break;
        case EFFECT_BURST_FLARE:
            effect_burst_flare_draw(effect);
            break;
        case EFFECT_ITEM_HIT:
        case EFFECT_BULLET_HIT:
        case EFFECT_ARROW_HIT:
        case EFFECT_ITEM_HIT_FLASH:
            effect_item_hit_draw(effect);
            break;
        case EFFECT_BULLET_BURST:
            effect_bullet_burst_draw(effect);
            break;
        case EFFECT_ARW01_HIT:
            effect_arw01_hit_draw(effect);
            break;
        case EFFECT_STICK_GLOW:
            if (effect->variant) {
                effect_stick_glow_draw(effect);
            }
            break;
        case EFFECT_LIT_BURST:
            effect_5d_draw(effect);
            break;
        case EFFECT_GUNSHOT:
            effect_gunshot_draw(effect);
            break;
        case EFFECT_GUN_BLAST:
        case EFFECT_BLAST_SCATTER:
            effect_gun_blast_draw(effect);
            break;
        case EFFECT_SYURI_COPIES:
            effect_syuri_copies_draw(effect);
            break;
        case EFFECT_KAGE_PUFFS:
            effect_kage_puffs_draw(effect);
            break;
        case EFFECT_KAGE_GLOW_26:
        case EFFECT_KAGE_GLOW:
            effect_kage_glow_draw(effect);
            break;
        case EFFECT_WATER_RING:
            effect_water_ring_draw(effect);
            break;
        case EFFECT_GROUND_BLOOD:
            effect_ground_blood_draw(effect);
            break;
        case EFFECT_RYU_HIT_FLASH:
            effect_ryu_hit_flash_draw(effect);
            break;
        case EFFECT_SLASH_HAZE:
            effect_slash_haze_draw(effect);
            break;
        case EFFECT_ARMED_FLASH:
            effect_armed_flash_draw(effect);
            break;
        case EFFECT_ARROW_STREAK:
            effect_arrow_streak_draw(effect);
            break;
        case EFFECT_CARRIER_FLASH_1:
            effect_56_draw(effect);
            break;
        case EFFECT_CARRIER_FLASH_2:
            effect_67_draw(effect);
            break;
        case EFFECT_DEFLECT:
            effect_deflect_draw(effect);
            break;
        case EFFECT_STRETCH_FADE:
            effect_3b_draw(effect);
            break;
        case EFFECT_BLADE_GLINT:
            effect_blade_glint_draw(effect);
            break;
        case EFFECT_WALL_BLOOD:
            effect_wall_blood_draw(effect);
            break;
        case EFFECT_DEFEAT:
            effect_defeat_draw(effect);
            break;
        case EFFECT_CHARACTER_VARIANT:
            effect_80_draw(effect);
            break;
        case EFFECT_MSQUARE:
            effect_msquare_draw(effect);
            break;
        case EFFECT_WARP:
            effect_warp_draw(effect);
            break;
        case EFFECT_FIRE_NINPO:
            effect_fire_ninpo_draw(effect);
            break;
        case EFFECT_KAEN_BALL:
            effect_kaen_ball_draw(effect);
            break;
        case EFFECT_ONIBI:
            effect_onibi_draw(effect);
            break;
        case EFFECT_PLAYER_BILLBOARDS:
            effect_a0_draw(effect);
            break;
        case EFFECT_HYOGA:
            effect_hyoga_draw(effect);
            break;
        case EFFECT_HYOGA_PIECES:
            effect_hyoga_pieces_draw(effect);
            break;
        case EFFECT_SPARK:
            effect_spark_draw(effect);
            break;
        case EFFECT_SPARK_BOLT:
            effect_spark_bolt_draw(effect);
            break;
        case EFFECT_KL_TWIST:
            effect_kl_twist_draw(effect);
            break;
        case EFFECT_HIT_DEBRIS:
            effect_hit_debris_draw(effect);
            break;
        case EFFECT_DOKU_AURA:
            effect_doku_aura_draw(effect);
            break;
        case EFFECT_S_DOK_AURA:
            effect_s_dok_aura_draw(effect);
            break;
        case EFFECT_SWAT:
            effect_swat_draw(effect);
            break;
        case EFFECT_ARMY:
            effect_army_draw(effect);
            break;
        case EFFECT_UFO:
            effect_ufo_draw(effect);
            break;
        case EFFECT_TANK:
            effect_tank_draw(effect);
            break;
        case EFFECT_HELI:
            effect_heli_draw(effect);
            break;
        case EFFECT_TRUCK_SHOT:
            effect_truck_shot_draw(effect);
            break;
        case EFFECT_DOKU:
            effect_doku_draw(effect);
            break;
        case EFFECT_S_DOK:
            effect_s_dok_draw(effect);
            break;
        case EFFECT_WEAPON_FLASH:
            effect_weapon_flash_draw(effect);
            break;
        case EFFECT_KASEK:
            effect_kasek_draw(effect);
            break;
        case EFFECT_ZANBA:
            effect_zanba_draw(effect);
            break;
        case EFFECT_BOKU:
            effect_boku_draw(effect);
            break;
        case EFFECT_YOTO:
            effect_yoto_draw(effect);
            break;
        case EFFECT_DRAGN:
            effect_dragn_draw(effect);
            break;
        case EFFECT_KOKU:
            effect_koku_draw(effect);
            break;
        case EFFECT_FU_SYURI:
            effect_fu_syuri_draw(effect);
            break;
        case EFFECT_HITODAMA:
            effect_hitodama_draw(effect);
            break;
        case EFFECT_KOTEI:
            effect_kotei_draw(effect);
            break;
        case EFFECT_SUMAU:
            effect_sumau_draw(effect);
            break;
        case EFFECT_UNAGI_BALL:
            effect_unagi_ball_draw(effect);
            break;
        case EFFECT_GROUND_IMPACT:
            effect_ground_impact_draw(effect);
            break;
        case EFFECT_WRECK_SPARKS:
            effect_wreck_sparks_draw(effect);
            break;
        case EFFECT_RAY_FLARE:
            effect_ray_flare_draw(effect);
            break;
        case EFFECT_ENMY_BL:
            effect_enmy_bl_draw(effect);
            break;
        case EFFECT_ITEM_GLOW:
            effect_item_glow_draw(effect);
            break;
        case EFFECT_ROD_HIT:
            effect_rod_hit_draw(effect);
            break;
        case EFFECT_DROP_COLLECT:
            effect_drop_collect_draw(effect);
            break;
        case EFFECT_ROD_RISE:
            effect_rod_rise_draw(effect);
            break;
        case EFFECT_ROD_SPREAD:
            effect_rod_spread_draw(effect);
            break;
        case EFFECT_OVERHEAD_OVERLAY:
            effect_overhead_overlay_draw(effect);
            break;
        }
    }
}

void effects_ufo_immediate_draw(void)
{
    for (Effect *effect = effects; effect < effects + EFFECTS; effect++) {
        if (effect->used != 1) {
            continue;
        }
        if (effect->bound && effect_unit_gone(effect)) {
            effect_release(effect);
        } else if (effect->kind == EFFECT_UFO) {
            effect_ufo_immediate_draw(effect);
        }
    }
}
