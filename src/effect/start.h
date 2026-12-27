// the start functions, one for each kind that has one, with their argument
// types and the variants that a unit kind picks for some
#ifndef EFFECT_START_H
#define EFFECT_START_H

#include <d3d8types.h>

#include "math/vector.h"

struct Effect;
struct PointLight;
struct Unit;

// what EFFECT_IMPACT and EFFECT_ROD_HIT take. EFFECT_ROD_HIT reads the position
// and the direction alone
struct EffectImpactStart {
    Vector position;
    Vector direction;
    short variant;
    // the index of the unit's point that position was taken from, or below 0
    // for the variant's own point. no start reads it
    short point;
};

// ground contact from a sweep
struct EffectGroundImpactStart {
    Vector position;
    Vector normal;
    unsigned short variant;
    unsigned short surface; // the surface word probe_segment gives
};

struct EffectGroundBurstStart {
    Vector position;
    Vector normal; // the unit's own y axis, or its reverse
    unsigned short variant;
};

struct EffectHitDebrisStart {
    Vector position;
    Vector direction; // direction of the third burst
};

struct EffectLightStart {
    int unk_0; // set to 0. nothing reads it
    int group; // of the light, as in lighting/effect_light.h's PointLight
    int steps; // how long the light and the effect last
    short priority; // of the light, as in PointLight
    // an EFFECT_LIGHT_PRESET_ (effect/kind_records.h). others take no light
    unsigned short preset;
};

// override the default variant and lifetime for EFFECT_DEFEAT or
// EFFECT_CHARACTER_VARIANT
struct EffectVariantOverride {
    // EFFECT_DEFEAT takes 0 as the variant the unit's kind picks
    unsigned short variant;
    // in steps, or below 1 for the default. a variant's own life replaces it
    short life;
};

// tables of variants by unit kind, each ended by an entry of UNIT_KIND_END
#define UNIT_KIND_END 0xffff
struct UnitKindVariant {
    unsigned short unit_kind;
    unsigned short variant;
};

struct UnitKindVariantScale {
    unsigned short unit_kind;
    unsigned short variant;
    float scale;
};

// look up unit_kind or fall back to the UNIT_KIND_END entry. asking for
// UNIT_KIND_END itself returns null
UnitKindVariant *effect_defeat_variant_find(unsigned short unit_kind);
UnitKindVariantScale *effect_80_variant_find(unsigned short unit_kind);
UnitKindVariant *effect_blood_variant_find(unsigned short unit_kind);

extern D3DVECTOR effect_light_colors[6];

// the starts of EFFECT_ARMY_GUN_BURST, EFFECT_ARMY_GUN_SMOKE and
// EFFECT_KOTEI_SPIN alone. for the first two, a CHAR_S_ARM must carry or own an
// ITEM_SAMY_GUN, unchecked
void effect_army_gun_burst_start(Effect *effect, Unit *unit);
void effect_army_gun_smoke_start(Effect *effect, Unit *unit);
void effect_kotei_spin_start(Effect *effect, Unit *unit);
// throw EFFECT_HYOGA_PIECES's particles, with their sound. it throws none once
// the last step's draws passed EFFECT_LOAD_LIMIT
void effect_hyoga_pieces_emit(Effect *effect);

// initialise the slot allocated by effect_start or effect_start_at. most
// handlers release the slot on an invalid unit or payload. handlers that read
// data require a non-null pointer unless noted

// the caller has filled light's attenuation and priority, here and for
// EFFECT_GUN_BLAST and 0x5d
void effect_gunshot_start(Effect *effect, Unit *unit, PointLight *light);
// the wall blood probe must hit a surface. it raises both ends by 0.5 to 1.5
// and runs from two steps ago to ten steps ahead. a miss leaves the position
// and normal unset
void effect_wall_blood_start(Effect *effect, Unit *unit);
void effect_gun_blast_start(Effect *effect, Unit *unit, PointLight *light);
// a null level is 3, here and for EFFECT_KAEN_BALL. the item that an
// EFFECT_FIRE_NINPO follows must already be in EFFECT_FIRE_NINPO_ITEM_MOVE,
// unchecked
void effect_fire_ninpo_start(Effect *effect, Unit *unit,
                             const unsigned char *level);
// unit must be an ITEM_SARW, or an arrow other than ITEM_ARW00. by a shipped
// bug, the streak of any other item can draw a stray mesh
void effect_arrow_streak_start(Effect *effect, Unit *unit);
void effect_ground_blood_start(Effect *effect, Unit *unit);
// both carrier flashes search the full effects table for an existing flash
void effect_56_start(Effect *effect, Unit *unit, Effect *others);
// the rising impacts (except smoke), ground burst and long flashes read
// character data. blade runs need a TRAIL_BLADE with two points per step.
// neither requirement is checked
void effect_impact_start(Effect *effect, Unit *unit,
                         const EffectImpactStart *at);
void effect_5d_start(Effect *effect, Unit *unit, PointLight *light);
void effect_blast_scatter_start(Effect *effect, Unit *unit);
// pass two words, the variant and the skinned pass flag
void effect_sohei_magic_start(Effect *effect, Unit *unit,
                              const unsigned short *variant);
void effect_furau_ice_start(Effect *effect, Unit *unit,
                            const unsigned short *variant);
// also start an EFFECT_80_PILLAR
void effect_marub_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
// a null struck_part releases the effect. CHAR_S_A_F, CHAR_TAN_H and CHAR_TAN_K
// require a carrier. CHAR_TAN_K follows the carrier chain two levels deep.
// neither link is checked
void effect_hit_recolor_start(Effect *effect, Unit *unit,
                              const unsigned short *struck_part);
// both starts select a variant by unit kind if params is null
void effect_defeat_start(Effect *effect, Unit *unit,
                         const EffectVariantOverride *params);
void effect_80_start(Effect *effect, Unit *unit,
                     const EffectVariantOverride *params);
// null is variant 0
void effect_warp_start(Effect *effect, const short *variant);
void effect_revive_start(Effect *effect);
void effect_kaen_ball_start(Effect *effect, Unit *unit,
                            const unsigned char *level);
// null throws nothing
void effect_hit_debris_start(Effect *effect, Unit *unit,
                             const EffectHitDebrisStart *at);
void effect_kasek_debris_start(Effect *effect);
void effect_bomb_burst_start(Effect *effect, Unit *unit);
void effect_kage_puffs_start(Effect *effect, Unit *unit);
// null releases the effect
void effect_ground_impact_start(Effect *effect, Unit *unit,
                                const EffectGroundImpactStart *place);
// a null start takes no light
void effect_point_light_start(Effect *effect, Unit *unit,
                              const EffectLightStart *start);
void effect_da_stamp_start(Effect *effect);
void effect_onibi_start(Effect *effect, Unit *unit);
void effect_bone_tail_start(Effect *effect, Unit *unit);
void effect_bone_burst_start(Effect *effect, Unit *unit, Unit *other);
// null releases the effect
void effect_aruma_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
void effect_ground_burst_start(Effect *effect, Unit *unit,
                               const EffectGroundBurstStart *start);
void effect_weapon_overlay_start(Effect *effect, Unit *unit);
void effect_hyoga_start(Effect *effect, Unit *unit, const short *variant);
void effect_hyoga_pieces_start(Effect *effect, Unit *unit);
// draw the model of the unit passed as data to effect_start
void effect_a0_start(Effect *effect, Unit *unit);
// variant points to two words: the level, and the part it aims at
void effect_spark_bolt_start(Effect *effect, Unit *unit,
                             const unsigned short *variant);
void effect_spark_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
// setting must be 0. a higher one releases the effect, and a lower one reads
// before effect_fog_flashes. the effect runs until effect_systems_end
void effect_fog_flash_start(Effect *effect, const short *setting);
void effect_katana_swell_start(Effect *effect, Unit *unit);
// the effect moves to the item unit carries in slot 0. by a shipped bug, past
// 6,000 steps it sets and frees a light that another effect may hold
void effect_weapon_sparks_start(Effect *effect, Unit *unit);
// unit must be one of the glint items listed in effect/kinds.h or its ITEM_E_
// counterpart. the family is unchecked
void effect_glint_start(Effect *effect, Unit *unit);
// any variant but 0 releases the effect
void effect_pulsing_spurt_start(Effect *effect, const unsigned short *variant);
void effect_army_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
void effect_swat_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
void effect_ufo_start(Effect *effect, Unit *unit,
                      const unsigned short *variant);
// pass two words for either rear jet variant. only the thin jets use the second
// word, a speed in 1/50 distance units per step. a tank shell needs an item
// with a carrier or owner. neither requirement is checked
void effect_tank_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
void effect_heli_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
// start EFFECT_CHARGE_FULL on the item that unit, a CHAR_RYU, carries in slot
// 0. a CHAR_RYU must carry one. it also starts the screen's overlay
void effect_charge_full_start(Unit *unit, Effect *effect);
// a null variant selects EFFECT_MOTES_SPARSE
void effect_motes_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
void effect_zanba_start(Effect *effect, Unit *unit);
// for EFFECT_BOKU_LOW_HEALTH unit must have a carrier, unchecked
void effect_boku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
// a null variant releases the effect here and in effect_part_spurt_start
// an invalid state releases the flash but leaves a matrix on the stack
void effect_weapon_flash_start(Effect *effect, Unit *unit,
                               const unsigned short *variant);
// state 0 releases the effect on a one-part model and crashes on a model with
// no parts
void effect_part_spurt_start(Effect *effect, Unit *unit,
                             const unsigned short *variant);
void effect_kasek_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
void effect_doku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
// target is the original item. move the effect to the character passed as data
// to effect_start. for CHAR_S_A_F, transfer it again to the carrier. the
// carrier and its model must exist. neither is checked
void effect_deflect_start(Effect *effect, Unit *unit, Unit *target);
void effect_hitodama_start(Effect *effect, Unit *unit,
                           const unsigned short *variant);
void effect_kotei_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
void effect_sumau_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
// null leaves the effect as effect_start filled it, still running
void effect_fu_syuri_start(Effect *effect, Unit *unit,
                           const unsigned short *variant);
// a *sparks of 0 throws no sparks of the unit's record. null throws them
void effect_wreck_sparks_start(Effect *effect, Unit *unit, const int *sparks);
void effect_arw03_blast_start(Effect *effect, Unit *unit);
void effect_enmy_bl_start(Effect *effect, Unit *unit,
                          const unsigned short *variant);
void effect_yoto_start(Effect *effect, Unit *unit, const short *variant);
// state 4 takes a second word
void effect_truck_shot_start(Effect *effect, Unit *unit,
                             const unsigned short *variant);
// nothing reads linked. it may be null
void effect_wreck_burst_start(Effect *effect, Unit *unit, Effect *linked);
// unit is CHAR_DAINA or its item. transfer the effect to owner and emit the
// character's particles around it
void effect_daina_hit_start(Effect *effect, Unit *unit, Unit *owner);
void effect_kl_twist_start(Effect *effect, Unit *unit, const short *variant);
void effect_s_dok_start(Effect *effect, Unit *unit,
                        const unsigned short *variant);
void effect_unagi_ball_start(Effect *effect, Unit *unit,
                             const unsigned short *variant);
void effect_d1_start(Effect *effect, Unit *unit);
void effect_koku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant);
void effect_msquare_start(Effect *effect, Unit *unit,
                          const unsigned short *variant);
void effect_daina_player_start(Effect *effect, Unit *unit);
// for EFFECT_ITEM_GLOW_HAMMER and EFFECT_ITEM_GLOW_ZANBA unit must be the
// item that the state is named for, unchecked
void effect_item_glow_start(Effect *effect, Unit *unit, const short *variant);
// null leaves the effect at unit's position
void effect_bullet_burst_start(Effect *effect, Unit *unit, const float *at);
void effect_sm_sy_start(Effect *effect, Unit *unit);
// also start an EFFECT_80_DRAGN
void effect_dragn_start(Effect *effect, const int *variant);
// as effect_charge_full_start, for EFFECT_CHARGE_RISING
void effect_charge_rising_start(Unit *unit, Effect *effect);
// other is the unit that is hit
void effect_arw01_hit_start(Effect *effect, Unit *other);
// a null life is 180 steps
void effect_ray_flare_start(Effect *effect, Unit *unit, const short *life);
void effect_rod_hit_start(Effect *effect, Unit *unit,
                          const EffectImpactStart *at);
// *kind is the Drop.kind of what was collected
void effect_drop_collect_start(Effect *effect, Unit *unit,
                               const unsigned char *kind);
void effect_rod_rise_start(Effect *effect, Unit *unit);
void effect_rod_spread_start(Effect *effect, Unit *unit);
void effect_overhead_overlay_start(Effect *effect);
void effect_player_blood_burst_start(Effect *effect, Unit *unit);
void effect_toggle_off_flash_start(Effect *effect);
void effect_toggle_flash_start(Effect *effect);

#endif
