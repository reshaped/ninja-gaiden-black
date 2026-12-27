// the effects. a kind's start fills one, its update runs once a step, and its
// draw is queued once a frame
#ifndef EFFECT_EFFECT_H
#define EFFECT_EFFECT_H

#include "effect/kind_records.h"
#include "effect/kinds.h"
#include "math/vector.h"
#include "unit/unit.h"

struct Model;
struct ModelNode;

#define EFFECTS 40

// no kind: it starts nothing
#define EFFECT_NO_KIND 0xff

// Effect.light before the effect takes a light
#define EFFECT_NO_LIGHT 0xff
// no light available or the effect has released its light
#define EFFECT_LIGHT_NO_INDEX (-1)

// a unit whose alpha is below this has faded out
#define FADED_ALPHA 0.1F

// the least alpha of a unit that splashes, sprays or shows its trails
#define EFFECT_ALPHA_LEAST 0.05F

// effect_release doesn't stop an effect's sounds. whoever ends one of these
// kinds early stops them with channels_stop

#define EFFECT_SOHEI_MAGIC_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SOHEI, 5)
#define EFFECT_FURAU_ICE_TRAIL_SOUND                                           \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_FURAU, 0xc) |                \
     SOUND_CUT_BY_HIT)
#define EFFECT_ONIBI_SOUND                                                     \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ONIBI, 1) | SOUND_CUT_BY_HIT)
// EFFECT_HYOGA plays the first two as it starts
#define EFFECT_HYOGA_START_FIRST_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 1)
#define EFFECT_HYOGA_START_SECOND_SOUND                                        \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 4)
#define EFFECT_HYOGA_AGE_0_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 3)
#define EFFECT_HYOGA_BURST_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 0)
#define EFFECT_HYOGA_BURST_SECOND_SOUND                                        \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 2)
#define EFFECT_SPARK_START_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_SPARK_1, 0)
#define EFFECT_SPARK_STRIKE_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_SPARK_1, 1)
#define EFFECT_S_DOK_SOUND                                                     \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_DOK, 0x24)
#define EFFECT_FIRE_NINPO_START_SOUND                                          \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_NINPO_00, 3) | SOUND_CUT_BY_HIT)
#define EFFECT_KAEN_BALL_FORM_SOUND                                            \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_NINPO_00, 2) | SOUND_CUT_BY_HIT)
#define EFFECT_KAEN_BALL_FLIGHT_SOUND                                          \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_NINPO_00, 0) | SOUND_CUT_BY_HIT)
#define EFFECT_KAEN_BALL_FLASH_SOUND                                           \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_NINPO_00, 1) | SOUND_CUT_BY_HIT)
// of EFFECT_CHARGE_FULL and EFFECT_CHARGE_RISING
#define EFFECT_CHARGE_SOUND                                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_RYU, 0x35) | SOUND_CUT_BY_HIT)
#define EFFECT_KOTEI_SOUND                                                     \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_KOTEI, 0)
#define EFFECT_ENMY_BL_SOUND (0x99 | SOUND_KEPT) // in the common bank

// a bullet hit plays one of three sounds at random. these constants name the
// first sound in each set. an ITEM_M_BLT_ kind uses the set for the ITEM_BULLT_
// kind with the same trailing digits
#define EFFECT_BULLET_HIT_BULLT_00_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_AMY_GUN, 4)
#define EFFECT_BULLET_HIT_BULLT_02_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 4)
#define EFFECT_BULLET_HIT_BULLT_04_SOUND                                       \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SWAT, 9) | SOUND_CUT_BY_HIT)
#define EFFECT_BULLET_HIT_BULLT_08_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0xb)
#define EFFECT_BULLET_HIT_BULLT_10_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_FORT, 1)
#define EFFECT_BULLET_HIT_BULLT_11_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 4)

// the age at which EFFECT_BEAM_BURST bursts
#define EFFECT_BEAM_BURST_START 30
// the rumble EFFECT_BEAM_BURST and EFFECT_OK_LASER_BURST ask for
#define EFFECT_BEAM_BURST_RUMBLE_KIND 0xf3
#define EFFECT_BEAM_BURST_RUMBLE_PRIORITY 5
// ok_laser_burst_words.item_move when the burst becomes visible
#define EFFECT_OK_LASER_BURST_DRAWING 2

// both flares spin for 28 steps. only the first sets the unit's skinned pass at
// age 3
//
// on an item, the effect starts in SHOWN. move 9 triggers a fade. a request can
// trigger a fade or a burst. change_age records either transition
#define EFFECT_SOHEI_MAGIC_FLARE_SKINNED 0
#define EFFECT_SOHEI_MAGIC_SHOWN 1
#define EFFECT_SOHEI_MAGIC_FADING 2
#define EFFECT_SOHEI_MAGIC_BURST 3
#define EFFECT_SOHEI_MAGIC_FLARE 4

// EFFECT_DA_RAIL's variant is the index of the last ITEM_DA_RAIL in units, or
// this until one is found
#define EFFECT_DA_RAIL_NONE 0xffff
// starting in this motion sets a 25-step lifetime. during the motion mesh 0x43
// flickers on the screen
#define EFFECT_DA_RAIL_TIMED_MOTION 0x191

// the steps of the light that an EFFECT_80_WHIRL takes
#define EFFECT_80_WHIRL_LIGHT_STEPS 25
// the meshes kind_80_ripple_words.ripple_mesh runs through
#define EFFECT_80_RIPPLE_FIRST_MESH 10
#define EFFECT_80_RIPPLE_LAST_MESH 19

// EFFECT_KASEK_DEBRIS's variant is the index of the last CHAR_KASEK in units,
// or this until its update finds one
#define EFFECT_KASEK_DEBRIS_NO_UNIT 0xffff

// the variant is the carrier's motion, or this through the last 20 steps
#define EFFECT_WEAPON_OVERLAY_ENDING 0xffff

// EFFECT_SPARK's variant is its level. from this level up it runs longer
#define EFFECT_SPARK_LATE_LEVEL 3

// the scene in which an EFFECT_ARW01_TRAIL hits the first CHAR_HELI
#define EFFECT_ARW01_TRAIL_SCENE 0x11

// the swat_words.phase of an EFFECT_SWAT_BALL until its item reaches
// EFFECT_SWAT_BALL_THROWN_MOVE or EFFECT_SWAT_BALL_BURST_MOVE. the phase is
// then that move
#define EFFECT_SWAT_BALL_STARTED 6

// fire ninpo and kaen ball store the followed item index in variant, or
// EFFECT_FIRE_NINPO_NO_ITEM. the item must be in EFFECT_FIRE_NINPO_ITEM_MOVE.
// enemy fireballs follow an ITEM_E_KAEN_ item. the others follow ITEM_NINPO_00,
// ITEM_KAEN_1 or ITEM_KAEN_2
#define EFFECT_FIRE_NINPO_NO_ITEM 0xffff
#define EFFECT_FIRE_NINPO_ITEM_MOVE 12

// the steps the screen's overlay takes to fade out as an EFFECT_CHARGE_FULL or
// EFFECT_CHARGE_RISING ends
#define EFFECT_CHARGE_OVERLAY_FADE 20

// the carrier's motions in which EFFECT_ZANBA draws once and three times
#define EFFECT_ZANBA_MOTION_ONCE 0x7b9
#define EFFECT_ZANBA_MOTION_THREE_TIMES 0x7ba
#define EFFECT_ZANBA_LAST_STEPS 20 // the end of its life, as it fades

// EFFECT_BOKU's burst draws its early_ground_ meshes below the first of these
// ages, and its pair_ and upright_ meshes past the second
#define EFFECT_BOKU_BURST_EARLY_STEPS 20
#define EFFECT_BOKU_BURST_LATE_AGE 8

// the life of an EFFECT_ARW03_BLAST cut short, near the camera or once the
// loads are low, and its arw03_blast_words.burst_end_age
#define EFFECT_ARW03_BLAST_SHORT_LIFE 24
#define EFFECT_ARW03_BLAST_SHORT_BURST_END_AGE 5

// the unit's moves in which EFFECT_ENMY_BL draws. the first starts its sound
#define EFFECT_ENMY_BL_SOUND_MOVE 1
#define EFFECT_ENMY_BL_SWING_MOVE_4 4
#define EFFECT_ENMY_BL_SWING_MOVE_5 5

// an EFFECT_S_DOK_FIRE's turn about x, an angle of math/angle.h
#define EFFECT_S_DOK_FIRE_TILT 0xe38

// what becomes of an effect once its frame passes its kind's last
enum EffectAtEnd { EFFECT_END_AT_END, EFFECT_HOLD_AT_END, EFFECT_LOOP_AT_END };

// the length of Effect's vectors, nodes and words
#define EFFECT_ARRAY_LENGTH 12

// what vectors, words, size and variant hold depends on the kind, and for some
// kinds on the variant or the state. effect/kind_records.h has a view of
// vectors and words for each
struct Effect {
    Vector position;
    Vector color; // light colour or mesh tint
    Vector velocity; // what some kinds add to position each step
    // most kinds keep a mesh's scale in x, y and z, and its alpha in w
    union {
        Vector vectors[EFFECT_ARRAY_LENGTH];
        EffectGunshot gunshot;
        EffectKind26 kind_26;
        EffectKageGlow kage_glow;
        EffectSyuriCopies syuri_copies;
        EffectKind3b kind_3b;
        EffectGunBlast gun_blast;
        EffectBeamBurst beam_burst;
        EffectFireNinpo fire_ninpo;
        EffectBodyPuffs body_puffs;
        EffectArrowStreak arrow_streak;
        EffectKind56 kind_56;
        EffectImpact impact;
        EffectImpactGroundBurst impact_ground_burst;
        EffectImpactRuns impact_runs;
        EffectImpactStaggeredRuns impact_staggered_runs;
        EffectKind5d kind_5d;
        EffectKind67 kind_67;
        EffectKind69 kind_69;
        EffectBlastScatter blast_scatter;
        EffectSoheiMagicFlare sohei_magic_flare;
        EffectSoheiMagicItem sohei_magic_item;
        EffectSoheiScatter sohei_scatter;
        EffectYokuBeam yoku_beam;
        EffectDaRail da_rail;
        EffectFurauIce furau_ice;
        EffectMarubBall marub_ball;
        EffectMarubBallBurst marub_ball_burst;
        EffectMarubBeam marub_beam;
        EffectMarubFlash marub_flash;
        EffectMarubPillar marub_pillar;
        EffectMarubShrinkingBurst marub_shrinking_burst;
        EffectDefeat defeat;
        EffectKind80Ripple kind_80_ripple;
        EffectKind80Whirl kind_80_whirl;
        EffectWarp warp;
        EffectKatanaOverlay katana_overlay;
        EffectKaenBall kaen_ball;
        EffectHitDebris hit_debris;
        EffectKasekDebris kasek_debris;
        EffectBombBurst bomb_burst;
        EffectKagePuffs kage_puffs;
        EffectGroundImpact ground_impact;
        EffectDaStamp da_stamp;
        EffectOnibi onibi;
        EffectBoneTail bone_tail;
        EffectBoneBurst bone_burst;
        EffectArumaBall aruma_ball;
        EffectArumaGlow aruma_glow;
        EffectArumaLaser aruma_laser;
        EffectArumaMario aruma_mario;
        EffectArumaMarioHold aruma_mario_hold;
        EffectWeaponOverlay weapon_overlay;
        EffectHyoga hyoga;
        EffectHyogaPieces hyoga_pieces;
        EffectSparkBolt spark_bolt;
        EffectSpark spark;
        EffectKatanaSwell katana_swell;
        EffectGlint glint;
        EffectArmyGunBurst army_gun_burst;
        EffectArmyGunPuffs army_gun_puffs;
        EffectMuzzleFlash muzzle_flash;
        EffectArmyRocketFlight army_rocket_flight;
        EffectSwat swat;
        EffectUfo ufo;
        EffectUfoBeamHit ufo_beam_hit;
        EffectUfoTurningPair ufo_turning_pair;
        EffectHeliRocketFlight heli_rocket_flight;
        EffectZanba zanba;
        EffectBoku boku;
        EffectPartSpurt part_spurt;
        EffectKasek kasek;
        EffectDokuBurst doku_burst;
        EffectDokuFire doku_fire;
        EffectDokuFlash doku_flash;
        EffectDokuHoming doku_homing;
        EffectDeflect deflect;
        EffectHitodama hitodama;
        EffectKotei kotei;
        EffectSumauBall sumau_ball;
        EffectSumauBurst sumau_burst;
        EffectSumauFire sumau_fire;
        EffectSumauPulse sumau_pulse;
        EffectSumauWave sumau_wave;
        EffectFuSyuri fu_syuri;
        EffectWreckSparks wreck_sparks;
        EffectArw03Blast arw03_blast;
        EffectEnmyBl enmy_bl;
        EffectYoto yoto;
        EffectWreckBurst wreck_burst;
        EffectKlTwist kl_twist;
        EffectSDokFire s_dok_fire;
        EffectSDokFlash s_dok_flash;
        EffectSDokHoming s_dok_homing;
        EffectUnagiBall unagi_ball;
        EffectKindD1 kind_d1;
        EffectMsquare msquare;
        EffectItemGlowGlint item_glow_glint;
        EffectOkLaserBeam ok_laser_beam;
        EffectOkLaserBurst ok_laser_burst;
        EffectBulletBurst bullet_burst;
        EffectDragn dragn;
        EffectArw01Hit arw01_hit;
        EffectRayFlare ray_flare;
        EffectRodHit rod_hit;
        EffectDropCollect drop_collect;
        EffectRodRise rod_rise;
        EffectRodSpread rod_spread;
        EffectOverheadOverlay overhead_overlay;
    };
    Model *model; // unit model or shared effects model
    Unit *unit;
    Unit *other; // a second unit the effect follows, or null
    // nodes of model that the effect holds, and gives back at its release
    ModelNode *node;
    ModelNode *nodes[EFFECT_ARRAY_LENGTH];
    union {
        Effect *linked; // released with this one while ends_linked is set
        void *start_data; // effect_start's data, where a kind keeps it
    };
    float fade; // from 1 down to 0 over the life, or 1 without one
    float size;
    float angles[3]; // the turns about x, y and z, in radians
    // an effect light, EFFECT_NO_LIGHT or EFFECT_LIGHT_NO_INDEX. by a shipped
    // bug, some kinds keep the index of a light that has ended, and can change
    // or release the light taken there next
    int light;
    int unk_14c; // set to 1, or to 0 by some starts. nothing reads it
    int animates; // while set, effects_update steps frame through the kind's
    int ends_linked;
    short bound; // while set, the effect ends once unit is gone
    short life; // in steps, or 0 or less to run until released
    // in steps. it counts after the update, so the last draw sees life + 1
    unsigned short age;
    unsigned short variant;
    // most kinds keep their state in words[0]
    union {
        unsigned short words[EFFECT_ARRAY_LENGTH];
        EffectGunshotWords gunshot_words;
        EffectBodyPuffsWords body_puffs_words;
        EffectArrowStreakWords arrow_streak_words;
        EffectDaRailWords da_rail_words;
        EffectFurauIceWords furau_ice_words;
        EffectHitRecolorWords hit_recolor_words;
        EffectDefeatWords defeat_words;
        EffectKind80RippleWords kind_80_ripple_words;
        EffectWarpWords warp_words;
        EffectKaenBallWords kaen_ball_words;
        EffectBombBurstWords bomb_burst_words;
        EffectGroundImpactWords ground_impact_words;
        EffectDaStampWords da_stamp_words;
        EffectOnibiWords onibi_words;
        EffectArumaBallWords aruma_ball_words;
        EffectArumaGlowWords aruma_glow_words;
        EffectArumaMarioWords aruma_mario_words;
        EffectArumaMarioHoldWords aruma_mario_hold_words;
        EffectHyogaWords hyoga_words;
        EffectSparkBoltWords spark_bolt_words;
        EffectSparkWords spark_words;
        EffectKatanaSwellWords katana_swell_words;
        EffectGlintWords glint_words;
        EffectPulsingSpurtWords pulsing_spurt_words;
        EffectArmyWords army_words;
        EffectArmyGunPuffsWords army_gun_puffs_words;
        EffectMuzzleFlashWords muzzle_flash_words;
        EffectSwatWords swat_words;
        EffectUfoWords ufo_words;
        EffectUfoBeamHitWords ufo_beam_hit_words;
        EffectUfoTurningPairWords ufo_turning_pair_words;
        EffectTankWords tank_words;
        EffectHeliWords heli_words;
        EffectChargeWords charge_words;
        EffectMotesWords motes_words;
        EffectZanbaWords zanba_words;
        EffectBokuWords boku_words;
        EffectWeaponFlashWords weapon_flash_words;
        EffectPartSpurtWords part_spurt_words;
        EffectKasekWords kasek_words;
        EffectDokuWords doku_words;
        EffectDokuHomingWords doku_homing_words;
        EffectHitodamaWords hitodama_words;
        EffectKoteiWords kotei_words;
        EffectSumauWords sumau_words;
        EffectSumauBallWords sumau_ball_words;
        EffectSumauBurstWords sumau_burst_words;
        EffectSumauFireWords sumau_fire_words;
        EffectSumauPulseWords sumau_pulse_words;
        EffectSumauWaveWords sumau_wave_words;
        EffectFuSyuriWords fu_syuri_words;
        EffectWreckSparksWords wreck_sparks_words;
        EffectArw03BlastWords arw03_blast_words;
        EffectYotoWords yoto_words;
        EffectTruckShotWords truck_shot_words;
        EffectWreckBurstWords wreck_burst_words;
        EffectDainaHitWords daina_hit_words;
        EffectSDokWords s_dok_words;
        EffectSDokHomingWords s_dok_homing_words;
        EffectSDokSwordSoundWords s_dok_sword_sound_words;
        EffectSDokTrailWords s_dok_trail_words;
        EffectUnagiBallWords unagi_ball_words;
        EffectKindD1Words kind_d1_words;
        EffectKokuWords koku_words;
        EffectMsquareWords msquare_words;
        EffectItemGlowWords item_glow_words;
        EffectItemGlowGlintWords item_glow_glint_words;
        EffectOkLaserBurstWords ok_laser_burst_words;
        EffectBulletBurstWords bullet_burst_words;
        EffectSmSyWords sm_sy_words;
        EffectArw01HitWords arw01_hit_words;
        EffectDropCollectWords drop_collect_words;
        EffectBreathPulseWords breath_pulse_words;
        EffectToggleFlashWords toggle_flash_words;
    };
    char used; // 1 while the effect runs
    unsigned char frame; // the mesh of model the effect draws
    unsigned char kind;
    union {
        unsigned char at_end; // an EffectAtEnd, read while animates is set
        // for EFFECT_FIRE_NINPO, EFFECT_KAEN_BALL and EFFECT_HYOGA. an
        // EFFECT_HYOGA clears it as it starts to fade out
        unsigned char level;
        unsigned char skinned_pass_on; // used at age 3 by the skinned flare
        // for EFFECT_SPARK_BOLT, a part of a CHAR_KASEK or a CHAR_KAS_F
        unsigned char target_part;
        // for EFFECT_MARUB_BEAM_Y and EFFECT_MARUB_BEAM_X
        unsigned char second_frame;
        unsigned char dragn_variant; // for EFFECT_DRAGN
    };
    char pad_17c[4];
};

extern Effect effects[EFFECTS];

// while set, effect_request, effect_emit and effect_warp_variant_set do
// nothing. an effect slot of EFFECT_HOLD_EFFECTS sets it, until the next step
// at most
extern unsigned char effects_held;

// characters wait for HELD_EFFECT_DONE after defeat. starting EFFECT_DEFEAT
// clears the entry. ending it or EFFECT_WRECK_SPARKS sets the flag. early
// release leaves zero if the unit is no longer a character
extern int unit_held_effect_done[UNITS];
#define HELD_EFFECT_DONE 1

// set per unit for any step with a bound effect, particle, trail or decal
extern int unit_used_by_effects[UNITS];

// emit particles at a non-null unit. EFFECT_BODY_PUFFS starts an effect
// instead. return false while paused, while effects_held is set or if
// sounds_and_effects_off is 1. otherwise return true even for kinds without
// particles.
//
// with owned set, most kinds create an invisible particle that calls the same
// emitter with owned clear every effect_period steps.
//
// @hack link: declaring effect_emit before effect_start keeps all three
// arguments on the stack and preserves the callers' layout
bool effect_emit(unsigned char kind, Unit *unit, int owned);

// start at the unit position. bound effects use the unit model and end when the
// unit disappears. other effects use the shared effects model. some draws
// assume the model contains every requested mesh. EFFECT_BODY_PUFFS also
// requires a model with at least one part
//
// data normally matches the start function in start.h. the following kinds read
// data directly
//
// EFFECT_ITEM_HIT, EFFECT_BULLET_HIT, EFFECT_RYU_HIT_FLASH, EFFECT_BEAM_BURST,
// EFFECT_YOKU_BEAM_POINT and EFFECT_BURST_FLARE take a point as three floats.
// EFFECT_ARMED_FLASH also accepts null for the unit position
//
// EFFECT_YOKU_BEAM takes a point and EFFECT_OK_LASER_BEAM takes the unit
// itself. both retain the pointer for subsequent steps. EFFECT_WATER_RING reads
// a Particle for position and velocity. EFFECT_OK_LASER_BURST takes a unit.
// EFFECT_BODY_PUFFS takes a unit or null. EFFECT_GROUND_BURST takes an unsigned
// short variant
//
// EFFECT_VELOCITY_ALIGNED follows the unit passed as data. an invalid target
// returns 0 but leaves the effect active. a bound effect then dereferences a
// null target on update. other kinds without a start function ignore data
//
// return 0 for a full pool, null unit, EFFECT_NO_KIND, a second
// EFFECT_KASEK_DEBRIS or EFFECT_WRECK_SPARKS without a unit record.
// sounds_and_effects_off blocks all but EFFECT_KAGE_GLOW and EFFECT_BOKU.
// returning 1 includes starts that immediately release the slot
unsigned char effect_start(unsigned char kind, Unit *unit, void *data,
                           int bound);
// start at position or the world origin for null. supported kinds are
// EFFECT_STATIC_LOOP, EFFECT_WARP, EFFECT_BOMB_BURST, EFFECT_POINT_LIGHT,
// EFFECT_FOG_FLASH and EFFECT_WRECK_BURST. use bound = 0 for a null unit.
// otherwise data and bound follow effect_start.
//
// return 1 on success or 0 for a full pool, EFFECT_NO_KIND, a unit with
// sounds_and_effects_off set or a duplicate EFFECT_WARP on the same unit
unsigned char effect_start_at(unsigned char kind, const float *position,
                              void *data, Unit *unit, int bound);

// mark the slot free and set bound and animates to 1. color, velocity, size and
// life retain their old values
void effect_reset(Effect *effect);
// release the light and nodes, then reset the slot. ends_linked also releases
// effect->linked
void effect_release(Effect *effect);
// release effect and mark unit's held effect done
void effect_release_held(Effect *effect, Unit *unit);
void effects_end_but_item_glows(void);
// reserve a vector block for another effect, or return null if the pool is
// full. set life explicitly because the slot retains its previous value
Effect *effect_take(void);

// update active effects, advance animation and release expired slots. a
// defeated character fading out also ends its bound effects, except
// EFFECT_DEFEAT and EFFECT_WRECK_SPARKS
void effects_update(void);
// queue each effect's draw, and end each bound one whose unit is gone
void effects_queue(void);
// draw each UFO immediately in the mirror scene. release bound effects whose
// units are gone
void effects_ufo_immediate_draw(void);

// match either unit or other. state is words[0] and timed effects have life >
// 0. a null unit or EFFECT_NO_KIND does nothing and returns null or 0 where
// applicable
void effects_end_on_unit(unsigned char kind, Unit *unit);
void effects_end_on_unit_state(unsigned char kind, Unit *unit, short state);
void effects_end_untimed_on_unit(unsigned char kind, Unit *unit);
// end effects of kind whose unit and other are both of family and unit_kind
void effects_end_between(unsigned char kind, unsigned short unit_kind,
                         unsigned char family);
// end each EFFECT_IMPACT of variant
void effects_impact_end_variant(unsigned char variant);
// end each effect bound to unit or drawing from its model
void unit_effects_end(Unit *unit);
Effect *effect_find_oldest(unsigned char kind, short state);
// find the timed effect with the fewest steps left. a match one step past
// expiry resets the search and discards earlier matches
Effect *effect_find_soonest_ending(unsigned char kind, short state);
int effects_count(unsigned char kind, short state);
int effects_count_timed(unsigned char kind, short state);

// play a positive sound ID at position for unit_index or SOUND_NO_UNIT.
// per-kind settings in request.h can disable playback. water sounds also
// respect water_sound_wait. shell casings, blade sparks and units in water use
// the hit surface word to pick the sound variant
void effect_sound(unsigned char kind, int sound, const Vector *position,
                  int unit_index, unsigned short surface);
int unit_is_used_by_effects(Unit *unit);

// whether effect->unit is null, has no family or has no model
//
// @hack spelling: save the result of the family test in a flag and read it
// after the model test instead of joining all three tests with ||
inline int effect_unit_gone(Effect *effect)
{
    int gone = 0;
    if (!effect->unit) {
        return 1;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        gone = 1;
    }
    return !effect->unit->model || gone;
}

#endif
