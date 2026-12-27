// queue meshes by effect kind, variant or state. many draw functions
// dereference null if the model lacks a requested mesh node or the start
// function ran out of nodes
#ifndef EFFECT_DRAW_H
#define EFFECT_DRAW_H

#include "math/vector.h"

struct Effect;

// two runs of meshes of the effects' file. several draws show a run's meshes in
// turn as the effect ages, and then hold its last
#define EFFECT_EARLIER_RUN_FIRST_MESH 0x6e
#define EFFECT_EARLIER_RUN_LAST_MESH 0x74
#define EFFECT_RUN_FIRST_MESH 0x75
#define EFFECT_RUN_LAST_MESH 0x7b
#define EFFECT_DISTORTED_MESH 0x7d // of the effects' file

// all deflect draws use the same age limits. the first meshes stop at
// EFFECT_DEFLECT_FIRST_STEPS and the rest at EFFECT_DEFLECT_LATER_STEPS
#define EFFECT_DEFLECT_FIRST_STEPS 10
#define EFFECT_DEFLECT_LATER_STEPS 15
#define EFFECT_DEFLECT_RUN_FADE_AGE 9
#define EFFECT_DEFLECT_DISTORTION_FADE_AGE 10

// copies of a mesh at even turns round an effect's point, which turn about y
struct EffectRing {
    // x, y and z place a copy from the point, before its tilt and its turn
    float x;
    float y;
    float z;
    float w; // nothing reads it
    float scale; // of a copy, in x and z
    float tilt; // of a copy about x, in degrees
    float period; // the steps in which the ring turns half way round
    int count;
};

// EFFECT_SPARK's pieces are the first meshes of its model. they stand at the
// effect's point, or at level 3 at the player's position
#define EFFECT_SPARK_PIECES 18
// range of random y rotations, centred on zero
#define EFFECT_SPARK_YAW_SPREAD (TURN_RADIANS / 72)
// some pieces have a mesh beside them that faces the camera. it stands this
// much further round at each piece
#define EFFECT_SPARK_PIECE_TURN (TURN_RADIANS / EFFECT_SPARK_PIECES)

// EFFECT_BURST_FLARE aims at the last point used to start drawing
// EFFECT_BEAM_BURST, EFFECT_GROUND_IMPACT or EFFECT_OK_LASER_BURST
extern Vector effect_burst_point;

// the draws of single variants

// draw either sohei flare
void effect_sohei_magic_flare_draw(Effect *effect);
// draw EFFECT_SOHEI_MAGIC_SHOWN, EFFECT_SOHEI_MAGIC_FADING and
// EFFECT_SOHEI_MAGIC_BURST
void effect_sohei_magic_item_draw(Effect *effect);
void effect_furau_ice_piece_draw(Effect *effect);
void effect_furau_ice_stand_draw(Effect *effect);
void effect_marub_ball_draw(Effect *effect);
void effect_marub_ball_burst_draw(Effect *effect);
// draw EFFECT_MARUB_BEAM_Y and EFFECT_MARUB_BEAM_X
void effect_marub_beam_draw(Effect *effect);
void effect_marub_flash_draw(Effect *effect);
void effect_marub_shrinking_burst_draw(Effect *effect);
void effect_marub_pillar_draw(Effect *effect);

// the draws a kind's own draw picks by level, by state or by its unit's kind

void effect_spark_level_3_draw(Effect *effect);
// draw EFFECT_ARMY_MUZZLE_FLASH, EFFECT_TANK_MUZZLE_FLASH,
// EFFECT_HELI_MUZZLE_FLASH and EFFECT_TRUCK_SHOT_MUZZLE_FLASH
void effect_muzzle_flash_draw(Effect *effect);
void effect_army_gun_burst_draw(Effect *effect);
void effect_army_gun_smoke_draw(Effect *effect);
void effect_swat_flash_draw(Effect *effect);
void effect_boku_low_health_draw(Effect *effect);
// draw EFFECT_DOKU_BURST for kind CHAR_DRAGN without checking the family
void effect_doku_burst_dragn_draw(Effect *effect);
// draw EFFECT_DOKU_DEFLECT, and EFFECT_DEFLECT on a CHAR_DOKU
void effect_doku_deflect_draw(Effect *effect);
void effect_doku_homing_draw(Effect *effect);
void effect_hitodama_pulse_draw(Effect *effect);
void effect_sumau_pulse_draw(Effect *effect);
void effect_deflect_marub_draw(Effect *effect);
// draw an EFFECT_UFO_TURNING_PAIR now, without the draw queue
void effect_ufo_immediate_draw(Effect *effect);

// the kinds' draws. some release an effect whose state, variant or unit they
// have no draw for

// also draw EFFECT_BULLET_HIT, EFFECT_ARROW_HIT and EFFECT_ITEM_HIT_FLASH
void effect_item_hit_draw(Effect *effect);
void effect_water_ring_draw(Effect *effect);
void effect_gunshot_draw(Effect *effect);
// also draw kind 0x26
void effect_kage_glow_draw(Effect *effect);
void effect_blade_glint_draw(Effect *effect);
void effect_wall_blood_draw(Effect *effect);
void effect_syuri_copies_draw(Effect *effect);
void effect_3b_draw(Effect *effect);
// also draw EFFECT_BLAST_SCATTER
void effect_gun_blast_draw(Effect *effect);
void effect_beam_burst_draw(Effect *effect);
void effect_fire_ninpo_draw(Effect *effect);
void effect_arrow_streak_draw(Effect *effect);
void effect_ground_blood_draw(Effect *effect);
void effect_56_draw(Effect *effect);
void effect_impact_draw(Effect *effect);
void effect_slash_haze_draw(Effect *effect);
void effect_5d_draw(Effect *effect);
void effect_armed_flash_draw(Effect *effect);
void effect_ryu_hit_flash_draw(Effect *effect);
void effect_stick_glow_draw(Effect *effect);
void effect_67_draw(Effect *effect);
void effect_69_draw(Effect *effect);
void effect_sohei_mesh_draw(Effect *effect);
void effect_sohei_scatter_draw(Effect *effect);
void effect_yoku_beam_draw(Effect *effect);
void effect_da_rail_draw(Effect *effect);
void effect_defeat_draw(Effect *effect);
void effect_80_draw(Effect *effect);
void effect_warp_draw(Effect *effect);
void effect_katana_overlay_draw(Effect *effect);
void effect_kaen_ball_draw(Effect *effect);
void effect_hit_debris_draw(Effect *effect);
void effect_bomb_burst_draw(Effect *effect);
void effect_kage_puffs_draw(Effect *effect);
void effect_ground_impact_draw(Effect *effect);
void effect_s_dok_aura_draw(Effect *effect);
void effect_doku_aura_draw(Effect *effect);
void effect_da_stamp_draw(Effect *effect);
void effect_onibi_draw(Effect *effect);
void effect_bone_tail_draw(Effect *effect);
void effect_bone_burst_draw(Effect *effect);
void effect_aruma_draw(Effect *effect);
void effect_weapon_overlay_draw(Effect *effect);
void effect_hyoga_draw(Effect *effect);
void effect_hyoga_pieces_draw(Effect *effect);
void effect_a0_draw(Effect *effect);
void effect_spark_bolt_draw(Effect *effect);
void effect_spark_draw(Effect *effect);
void effect_katana_swell_draw(Effect *effect);
void effect_glint_draw(Effect *effect);
void effect_army_draw(Effect *effect);
void effect_swat_draw(Effect *effect);
void effect_ufo_draw(Effect *effect);
void effect_tank_draw(Effect *effect);
void effect_heli_draw(Effect *effect);
void effect_zanba_draw(Effect *effect);
void effect_boku_draw(Effect *effect);
void effect_weapon_flash_draw(Effect *effect);
void effect_kasek_draw(Effect *effect);
void effect_doku_draw(Effect *effect);
void effect_deflect_draw(Effect *effect);
void effect_hitodama_draw(Effect *effect);
void effect_kotei_draw(Effect *effect);
void effect_sumau_draw(Effect *effect);
void effect_fu_syuri_draw(Effect *effect);
void effect_wreck_sparks_draw(Effect *effect);
void effect_enmy_bl_draw(Effect *effect);
void effect_yoto_draw(Effect *effect);
void effect_truck_shot_draw(Effect *effect);
void effect_wreck_burst_draw(Effect *effect);
void effect_kl_twist_draw(Effect *effect);
void effect_s_dok_draw(Effect *effect);
void effect_unagi_ball_draw(Effect *effect);
void effect_d1_draw(Effect *effect);
void effect_koku_draw(Effect *effect);
void effect_msquare_draw(Effect *effect);
void effect_item_glow_draw(Effect *effect);
void effect_ok_laser_beam_draw(Effect *effect);
void effect_ok_laser_burst_draw(Effect *effect);
void effect_burst_flare_draw(Effect *effect);
void effect_bullet_burst_draw(Effect *effect);
void effect_dragn_draw(Effect *effect);
void effect_arw01_hit_draw(Effect *effect);
void effect_ray_flare_draw(Effect *effect);
void effect_rod_hit_draw(Effect *effect);
void effect_drop_collect_draw(Effect *effect);
void effect_rod_rise_draw(Effect *effect);
void effect_rod_spread_draw(Effect *effect);
void effect_overhead_overlay_draw(Effect *effect);

#endif
