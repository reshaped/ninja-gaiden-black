// update functions by effect kind, variant and state
#ifndef EFFECT_UPDATE_H
#define EFFECT_UPDATE_H

#include "effect/effect.h"
#include "math/vector.h"

// hold level between 0 and 1
#define LEVEL_CLAMP(level)                                                     \
    do {                                                                       \
        (level) = (level) > 1.0F ? 1.0F : (level);                             \
        (level) = 0.0F > (level) ? 0.0F : (level);                             \
    } while (0)
// hold level between 0 and most
#define LEVEL_CLAMP_TO(level, most)                                            \
    do {                                                                       \
        (level) = (level) > (most) ? (most) : (level);                         \
        (level) = 0.0F > (level) ? 0.0F : (level);                             \
    } while (0)

// some effects throw fewer particles, or none, once the last step queued this
// share of MESH_DRAWS or of PART_DRAWS
#define EFFECT_LOAD_LIMIT 0.95F

// the meshes in each of the runs that Particle.mesh_run picks
#define EFFECT_MESH_RUN_MESHES 18

// the first update per variant advances its model textures and sets the flag.
// other effects of that variant skip animation even on different models.
// frame_task_place clears the flags next step
extern int effect_furau_ice_piece_animated;
extern int effect_furau_ice_stand_animated;
extern int effect_marub_beam_animated;

// the updates of single variants
void effect_furau_ice_piece_update(Effect *effect);
void effect_furau_ice_stand_update(Effect *effect);
void effect_furau_ice_trail_update(Effect *effect);
void effect_marub_ball_update(Effect *effect);
void effect_marub_ball_burst_update(Effect *effect);
// update EFFECT_MARUB_BEAM_Y and EFFECT_MARUB_BEAM_X
void effect_marub_beam_update(Effect *effect);
void effect_marub_flash_update(Effect *effect);
void effect_marub_shrinking_burst_update(Effect *effect);
void effect_marub_part_drift_update(Effect *effect);
// update EFFECT_ARUMA_SHORT_GLOW, with or without EFFECT_ARUMA_S_ARU
void effect_aruma_short_glow_update(Effect *effect);
// update EFFECT_DEFEAT_PUFFS and EFFECT_80_PUFFS
void effect_defeat_puffs_update(Effect *effect);
// throw a step's flakes, for EFFECT_DEFEAT_FLAKES and EFFECT_80_FLAKES
void effect_flakes_throw(Effect *effect);
// update EFFECT_ARMY_MUZZLE_FLASH, EFFECT_TANK_MUZZLE_FLASH,
// EFFECT_HELI_MUZZLE_FLASH and EFFECT_TRUCK_SHOT_MUZZLE_FLASH
void effect_muzzle_flash_update(Effect *effect);

// the kinds' updates. effects_update has already set fade and stepped frame

void effect_gunshot_update(Effect *effect);
void effect_kage_glow_update(Effect *effect);
void effect_blade_glint_update(Effect *effect);
void effect_syuri_copies_update(Effect *effect);
void effect_3b_update(Effect *effect);
void effect_beam_burst_update(Effect *effect);
void effect_fire_ninpo_update(Effect *effect);
void effect_body_puffs_update(Effect *effect);
void effect_arrow_streak_update(Effect *effect);
void effect_impact_update(Effect *effect);
void effect_stick_glow_update(Effect *effect);
void effect_sohei_magic_update(Effect *effect);
void effect_sohei_mesh_update(Effect *effect);
void effect_yoku_beam_update(Effect *effect);
void effect_da_rail_update(Effect *effect);
void effect_hit_recolor_update(Effect *effect);
void effect_defeat_update(Effect *effect);
void effect_80_update(Effect *effect);
void effect_warp_update(Effect *effect);
void effect_revive_update(Effect *effect);
void effect_katana_overlay_update(Effect *effect);
void effect_kaen_ball_update(Effect *effect);
void effect_kasek_debris_update(Effect *effect);
void effect_bomb_burst_update(Effect *effect);
void effect_kage_puffs_update(Effect *effect);
void effect_ground_impact_update(Effect *effect);
void effect_point_light_update(Effect *effect);
void effect_s_dok_aura_update(Effect *effect);
void effect_doku_aura_update(Effect *effect);
void effect_da_stamp_update(Effect *effect);
void effect_onibi_update(Effect *effect);
void effect_bone_tail_update(Effect *effect);
void effect_bone_burst_update(Effect *effect);
void effect_aruma_update(Effect *effect);
void effect_weapon_overlay_update(Effect *effect);
void effect_hyoga_update(Effect *effect);
void effect_hyoga_pieces_update(Effect *effect);
void effect_a0_update(Effect *effect);
void effect_spark_update(Effect *effect);
void effect_katana_swell_update(Effect *effect);
void effect_weapon_sparks_update(Effect *effect);
void effect_pulsing_spurt_update(Effect *effect);
void effect_army_update(Effect *effect);
void effect_swat_update(Effect *effect);
void effect_ufo_update(Effect *effect);
void effect_tank_update(Effect *effect);
void effect_heli_update(Effect *effect);
void effect_charge_full_update(Effect *effect);
void effect_motes_update(Effect *effect);
void effect_zanba_update(Effect *effect);
void effect_boku_update(Effect *effect);
void effect_part_spurt_update(Effect *effect);
void effect_kasek_update(Effect *effect);
void effect_doku_update(Effect *effect);
void effect_hitodama_update(Effect *effect);
void effect_kotei_update(Effect *effect);
void effect_sumau_update(Effect *effect);
void effect_fu_syuri_update(Effect *effect);
void effect_wreck_sparks_update(Effect *effect);
void effect_arw03_blast_update(Effect *effect);
void effect_enmy_bl_update(Effect *effect);
void effect_yoto_update(Effect *effect);
void effect_truck_shot_update(Effect *effect);
void effect_wreck_burst_update(Effect *effect);
void effect_daina_hit_update(Effect *effect);
void effect_kl_twist_update(Effect *effect);
void effect_s_dok_update(Effect *effect);
void effect_unagi_ball_update(Effect *effect);
void effect_d1_update(Effect *effect);
void effect_koku_update(Effect *effect);
void effect_msquare_update(Effect *effect);
void effect_blast_00_update(Effect *effect);
void effect_item_glow_update(Effect *effect);
void effect_ok_laser_beam_update(Effect *effect);
void effect_ok_laser_burst_update(Effect *effect);
void effect_bullet_burst_update(Effect *effect);
void effect_sm_sy_update(Effect *effect);
void effect_dragn_update(Effect *effect);
void effect_charge_rising_update(Effect *effect);
void effect_arw01_trail_update(Effect *effect);
void effect_arw01_hit_update(Effect *effect);
void effect_ray_flare_update(Effect *effect);
void effect_t_fire_update(Effect *effect);
void effect_drop_collect_update(Effect *effect);
void effect_rod_rise_update(Effect *effect);
void effect_rod_spread_update(Effect *effect);
void effect_breath_pulse_update(Effect *effect);
void effect_scene_blood_update(Effect *effect);
void effect_overhead_overlay_update(Effect *effect);
void effect_player_blood_spray_update(Effect *effect);
void effect_toggle_off_flash_update(Effect *effect);
void effect_toggle_flash_update(Effect *effect);
void effect_titan_sword_update(Effect *effect);

#define EFFECT_HOME_REACH_SQUARED 0.45F
// the length that effect_home adds to the velocity at each step. it is
// EFFECT_HOME_SLOW_STEP for an effect's first EFFECT_HOME_SLOW_STEPS
#define EFFECT_HOME_SLOW_STEP 0.1F
#define EFFECT_HOME_STEP 0.3F
#define EFFECT_HOME_SLOW_STEPS 10

// speed effect up toward target, move it by its velocity, and return true. it
// returns false, with nothing moved, once effect is within reach of target
//
// @hack link: __forceinline rather than inline keeps the homing inlined in
// effect_s_dok_homing_update and effect_doku_homing_update, as the game has it
__forceinline bool effect_home(Effect *effect, const Vector *target)
{
    Vector toward;
    vector_subtract(&toward, target, &effect->position);
    if (vector_dot_inline(&toward, &toward) > EFFECT_HOME_REACH_SQUARED) {
        if (effect->age < EFFECT_HOME_SLOW_STEPS) {
            vector_set_length(&toward, &toward, EFFECT_HOME_SLOW_STEP);
        } else {
            vector_set_length(&toward, &toward, EFFECT_HOME_STEP);
        }
        vector_add(&effect->velocity, &effect->velocity, &toward);
        vector_add(&effect->position, &effect->velocity, &effect->position);
        return true;
    }
    return false;
}

#endif
