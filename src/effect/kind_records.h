// each record overlays Effect.vectors unless its name ends in Words, in which
// case it overlays Effect.words. a single kind can use different layouts for
// different states or variants
//
// the unit is Effect.unit and other is Effect.other. angles are in radians,
// ages in steps. scale.w usually sets mesh alpha unless the draw gets alpha
// elsewhere
//
// unk_ fields receive values the draw never reads. pad_ fields stay zero
#ifndef EFFECT_RECORDS_H
#define EFFECT_RECORDS_H

#include "math/matrix.h"
#include "math/vector.h"

// effect_blood_variant_find selects by unit kind
#define EFFECT_BLOOD_PLAIN 0
#define EFFECT_BLOOD_VARIANT_CC 1 // emits EFFECT_BLOOD_CC
#define EFFECT_BLOOD_DEBRIS 2 // throws EFFECT_HIT_DEBRIS
#define EFFECT_BLOOD_SPARKS 3 // for machines
#define EFFECT_BLOOD_UNIT_MODEL 4 // blood drawn from the unit's own model

struct EffectGunshot {
    Vector flash_scale;
    Vector unk_10[4];
    Vector pad_50[2];
    float growing_turn;
    float shrinking_turn;
    float steady_turn;
    float pad_7c;
};

struct EffectGunshotWords {
    unsigned short pad_0[2];
    unsigned short flash_mesh;
};

// both Kage glows, shuriken copies and onibi keep this many recent positions
#define EFFECT_PAST_POINTS 10

struct EffectKind26 {
    Vector past_points[EFFECT_PAST_POINTS]; // newest first
};

struct EffectKageGlow {
    Vector past_points[EFFECT_PAST_POINTS]; // newest first
};

struct EffectSyuriCopies {
    Vector past_points[EFFECT_PAST_POINTS]; // newest first
};

#define EFFECT_3B_PART 11 // part followed by EFFECT_STRETCH_FADE

struct EffectKind3b {
    Vector part_offset; // in the space of EFFECT_3B_PART
};

#define EFFECT_GUN_BLAST_COPIES 5

struct EffectGunBlast {
    // the matrix that placed the effect. nothing reads it
    Vector space_rows[4];
    Vector aim; // the unit's x axis, negated
    float copy_turns[2 * EFFECT_GUN_BLAST_COPIES];
    float pad_78[6];
    Vector muzzle_offset;
};

struct EffectBeamBurst {
    Vector mesh_scale;
    Vector mesh_point;
    Vector throw_point;
    Vector pad_30;
    float height_growth;
};

struct EffectFireNinpo {
    Vector flash_point;
    // the effect's level decides which meshes each scale is for. the draw
    // doesn't read mesh_scales[5]
    Vector mesh_scales[6];
    float pad_70[3];
    float flash_alpha;
    float flash_turns[3]; // about x, y and z
    float flash_scale;
    float pad_90[3];
    // below level 3, how far the flash's two extra copies of mesh 0x15 have
    // faded. they show only while this is between 0 and 1
    float flash_share;
};

// the most parts of its unit that an EFFECT_BODY_PUFFS throws from
#define EFFECT_BODY_PUFFS_PARTS 3
#define EFFECT_BODY_PUFFS_NO_PART 0xffff

struct EffectBodyPuffs {
    Vector part_points[EFFECT_BODY_PUFFS_PARTS]; // each in its part's space
};

struct EffectBodyPuffsWords {
    // EFFECT_BODY_PUFFS_NO_PART if no part has a shape
    unsigned short parts[EFFECT_BODY_PUFFS_PARTS];
};

struct EffectArrowStreak {
    Vector muzzle;
    Vector aim;
};

struct EffectArrowStreakWords {
    unsigned short pad_0;
    unsigned short shown;
};

struct EffectKind56 {
    Vector pad_0;
    Vector forward_step; // 0.1 long
};

// EFFECT_IMPACT variants. a run plays a sequence of meshes. a pair draws
// the same mesh twice, a quarter turn apart for crossed pairs and a
// sixteenth of a turn apart for tilted pairs
#define EFFECT_IMPACT_UNIT_FLASH 0 // aligned to the unit's y axis
#define EFFECT_IMPACT_LAYERED_RUNS 1
#define EFFECT_IMPACT_BLADE_RUNS 2 // oriented by the last two blade samples
#define EFFECT_IMPACT_CROSSED 3
#define EFFECT_IMPACT_RISE 4
#define EFFECT_IMPACT_TILTED 5
#define EFFECT_IMPACT_DOUBLE_RISE 6
#define EFFECT_IMPACT_FAINT_RISE 7
#define EFFECT_IMPACT_RISE_EACH_STEP 8 // advance one mesh per step
#define EFFECT_IMPACT_FACING_RUNS 9
#define EFFECT_IMPACT_STAGGERED_RUNS 10
#define EFFECT_IMPACT_GROUND_BURST 11
#define EFFECT_IMPACT_CHARGE_CROSSED 12
#define EFFECT_IMPACT_CHARGE_TILTED 13
#define EFFECT_IMPACT_DIRECTED_FLASH 14
#define EFFECT_IMPACT_ARM_FLASH 15 // toggle hit_flash_armed
#define EFFECT_IMPACT_CIRCLE_RISE 16 // double rise with a circle of puffs
#define EFFECT_IMPACT_TIPPED_RUNS 17
#define EFFECT_IMPACT_LIT_FLASH 18
#define EFFECT_IMPACT_LONG_FLASH_DISTORTED 19
#define EFFECT_IMPACT_FULL_CROSSED 20
#define EFFECT_IMPACT_FULL_TILTED 21
#define EFFECT_IMPACT_QUEUE_HEAVY_HIT 22
#define EFFECT_IMPACT_DOKU_CROSSED 23
#define EFFECT_IMPACT_DOKU_TILTED 24
#define EFFECT_IMPACT_S_MUR_CROSSED 25
#define EFFECT_IMPACT_S_MUR_TILTED 26
#define EFFECT_IMPACT_FLAT 27
#define EFFECT_IMPACT_CHARGE_FLAT 28
#define EFFECT_IMPACT_FULL_FLAT 29
#define EFFECT_IMPACT_FACING_FLASH 30
#define EFFECT_IMPACT_CROSSED_ALT 31 // use the alternate queue helper
#define EFFECT_IMPACT_TILTED_ALT 32 // same distinction as CROSSED_ALT
#define EFFECT_IMPACT_LONG_CHARGE_CROSSED 33
#define EFFECT_IMPACT_LONG_CHARGE_TILTED 34
#define EFFECT_IMPACT_LONG_FULL_CROSSED 35
#define EFFECT_IMPACT_LONG_FULL_TILTED 36
#define EFFECT_IMPACT_HOLD_EFFECTS 37 // also starts a shade flash
#define EFFECT_IMPACT_SMALL_CROSSED 38
#define EFFECT_IMPACT_SMALL_TILTED 39
#define EFFECT_IMPACT_HALF_FLASH 40
#define EFFECT_IMPACT_PARRY_BURST 41
#define EFFECT_IMPACT_PLAYER_CROSSED 42
#define EFFECT_IMPACT_SHADE_FLASH 43
#define EFFECT_IMPACT_PERPENDICULAR_RUNS 44
#define EFFECT_IMPACT_DISTORTION 45
#define EFFECT_IMPACT_LONG_FLASH 46 // skips the distortion pass
#define EFFECT_IMPACT_TINTED_CROSSED 47
#define EFFECT_IMPACT_TITAN_CROSSED 48
#define EFFECT_IMPACT_TITAN_TILTED 49
#define EFFECT_IMPACT_SMOKE_DISTORTION 50
#define EFFECT_IMPACT_SMOKE_RISE 51 // world up, independent of unit rotation

// shared layout for impacts without a second origin or a ground burst
struct EffectImpact {
    Vector pad_0;
    // the step by which the start moves the effect. a variant that the start
    // doesn't move keeps the direction from EffectImpactStart
    Vector direction;
};

struct EffectImpactGroundBurst {
    Vector pad_0;
    Vector direction; // the start moves the effect by this, 0.02 long
    Vector spin_turns;
    Vector still_turns;
    Vector unk_40[4];
};

// the facing runs leave point_ahead unset. the tipped runs leave both
// point_ahead and second_point unset
struct EffectImpactRuns {
    float second_point[3];
    float run_scale;
    Vector direction;
    Vector point_ahead;
};

struct EffectImpactStaggeredRuns {
    Vector pad_0;
    Vector direction; // the start moves the effect by this, 0.02 long
    Vector second_point;
};

struct EffectKind5d {
    Vector space_rows[4]; // the matrix that places the effect
};

struct EffectKind67 {
    Vector pad_0;
    Vector forward_step; // 0.1 long
};

struct EffectKind69 {
    Vector pad_0;
    // velocity of the original unit argument. Effect.unit follows the unit
    // passed as data to effect_start
    Vector start_velocity;
};

#define EFFECT_BLAST_SCATTER_POINTS 4

struct EffectBlastScatter {
    Vector points[EFFECT_BLAST_SCATTER_POINTS];
    Vector point_sizes[EFFECT_BLAST_SCATTER_POINTS]; // x and y hold a size
    float point_turns[EFFECT_BLAST_SCATTER_POINTS];
};

// both sohei flares share these rotations
struct EffectSoheiMagicFlare {
    Vector spin_turns[3]; // the draw reads the first two
    Vector start_turns[4]; // random turns. the draw reads the first two
};

// the marks an EFFECT_SOHEI_MAGIC leaves as it bursts
#define EFFECT_SOHEI_MAGIC_MARKS 5

// the item shares this layout while shown, fading or bursting
struct EffectSoheiMagicItem {
    Vector unk_0[2];
    float pad_20[3];
    float change_age; // when the variant last changed
    // a mark's x and y are its offsets from other along the world's x and z
    // axes. it turns about z by its z, and then about x by its w
    Vector marks[EFFECT_SOHEI_MAGIC_MARKS];
};

struct EffectSoheiScatter {
    Vector mesh_scale;
};

struct EffectYokuBeam {
    Vector ends[4]; // newest first
};

struct EffectDaRail {
    Vector turns[2]; // w is what each step adds to x, y and z
    Vector rail_position;
};

struct EffectDaRailWords {
    unsigned short pad_0;
    unsigned short start_motion;
};

#define EFFECT_FURAU_ICE_PIECE 0 // one shard left by a moving trail
#define EFFECT_FURAU_ICE_STAND 1 // stationary ice on ITEM_YT_ICE
#define EFFECT_FURAU_ICE_TRAIL 2 // ITEM_YT_ICE2 emits a shard every three steps

struct EffectFurauIce {
    Vector mesh_scale; // w is the size the mesh grows from, not an alpha
    float grown_mesh_alpha;
    float pad_14[3];
    Vector pad_20[2];
    Vector mesh_turns;
    float crossed_mesh_alpha; // set to 0, and nothing raises it
    float pad_54[3];
    Vector unk_60;
    float pad_70;
    float grown_mesh_turn;
};

struct EffectFurauIceWords {
    unsigned short pad_0;
    unsigned short last_move;
};

// EFFECT_MARUB's variants
#define EFFECT_MARUB_BALL 0
#define EFFECT_MARUB_BALL_BURST 1
#define EFFECT_MARUB_BEAM_Y 2 // along the unit's y axis
#define EFFECT_MARUB_BEAM_X 3 // along its x axis
#define EFFECT_MARUB_FLASH 4
// throws EFFECT_MARUB_BURST's particles, and shows a mesh that shrinks
#define EFFECT_MARUB_SHRINKING_BURST 5
#define EFFECT_MARUB_PILLAR 6
#define EFFECT_MARUB_PART_DRIFT 7
#define EFFECT_MARUB_BURST 8 // particles alone, with no mesh

// EFFECT_MARUB_BALL
struct EffectMarubBall {
    float copy_turn;
    float other_copy_turn;
    float pad_8[2];
};

// EFFECT_MARUB_BALL_BURST
struct EffectMarubBallBurst {
    float unk_0;
    float unk_4;
    float unk_8;
    float facing_column_width;
    // x and z grow to 0.8 of w, which is not an alpha
    Vector spread_scale;
    Vector pair_scale;
    Vector column_turns;
    float column_widths[4];
    Vector column_turn_steps;
    float pair_turn;
    float other_pair_turn;
    float pad_68[2];
    float spread_alpha;
    float unk_74;
    float pair_alpha;
    float column_alpha;
    float unk_80;
    float unk_84;
    float unk_88;
    float flat_mesh_alpha;
    float unk_90;
};

// EFFECT_MARUB_BEAM_Y and EFFECT_MARUB_BEAM_X
struct EffectMarubBeam {
    Vector ends[2];
    float beam_turn;
    // each copy applies the same angle about z, then y, then x
    float end_copy_turns[2];
    float pad_2c;
    float beam_turn_step;
    float end_copy_turn_steps[2];
    float unk_3c;
    Vector beam_scale;
};

// EFFECT_MARUB_FLASH
struct EffectMarubFlash {
    Vector burst_point;
    Vector near_point;
    Vector widening_scale;
    Vector facing_copy_scale;
    Vector widening_facing_copy_scale;
};

// EFFECT_MARUB_PILLAR
struct EffectMarubPillar {
    Vector pad_0;
    float pillar_size;
};

// EFFECT_MARUB_SHRINKING_BURST
struct EffectMarubShrinkingBurst {
    Vector burst_point;
    Vector mesh_scale;
};

struct EffectHitRecolorWords {
    unsigned short struck_part;
    unsigned short color_set; // set on a CHAR_KASEK or CHAR_KAS_F alone
    unsigned short hit_coloring;
    unsigned short rest_coloring;
    unsigned short fade_there_steps;
    unsigned short fade_back_steps;
    unsigned short pad_c;
    // color_set_count and the two after it are set on a CHAR_KOTEI alone.
    // nothing reads first_color_set or second_color_set
    unsigned short color_set_count;
    unsigned short first_color_set;
    unsigned short second_color_set;
};

// EFFECT_DEFEAT's variants
#define EFFECT_DEFEAT_SHAPES 1
#define EFFECT_DEFEAT_MESH_RUNS 2
#define EFFECT_DEFEAT_PUFFS 3
#define EFFECT_DEFEAT_BURSTS 4
#define EFFECT_DEFEAT_SPATTER 5
#define EFFECT_DEFEAT_FLAKES 7
#define EFFECT_DEFEAT_WRECK_SPARKS 8 // only starts an EFFECT_WRECK_SPARKS
// runs the game at 30 frames a second for part of a CHAR_YOKU's defeat. its
// release asks for 60 again
#define EFFECT_DEFEAT_GROWING_SHAPES 9
#define EFFECT_DEFEAT_DRAGN 10 // released as it starts

// variants of EFFECT_CHARACTER_VARIANT
#define EFFECT_80_WHIRL 1
#define EFFECT_80_FLAKES 2
#define EFFECT_80_PILLAR 3 // becomes an EFFECT_MARUB_PILLAR as it starts
#define EFFECT_80_RIPPLE 4
#define EFFECT_80_PUFFS 5
#define EFFECT_80_DRAGN 6 // becomes an EFFECT_DRAGN as it starts

// EFFECT_DEFEAT_FLAKES and EFFECT_80_FLAKES. EFFECT_DEFEAT's other variants set
// some of Effect.vectors too, but nothing reads them
struct EffectDefeat {
    float flake_scale;
};

// EFFECT_DEFEAT_SPATTER. EFFECT_DEFEAT_MESH_RUNS sets both and reads neither
struct EffectDefeatWords {
    // when the next pair of shapes is thrown, in steps from the first pair
    unsigned short next_pair_step;
    unsigned short pair_interval; // in steps
};

// EFFECT_80_RIPPLE
struct EffectKind80Ripple {
    float meshes_2_5_scale[3];
    float meshes_1_5_alpha;
    float meshes_1_4_8_9_scale[3];
    float mesh_2_alpha;
    float meshes_0_3_scale[3];
    float meshes_3_4_8_9_alpha;
    // the scales of mesh 6's copies. first_copy.w is also mesh 0's alpha
    Vector first_copy;
    Vector second_copy;
    Vector third_copy;
    Vector pad_60;
    Vector rest_normal;
};

struct EffectKind80RippleWords {
    unsigned short first_growth_end_age;
    unsigned short later_growth_steps;
    unsigned short first_copy_after_age;
    unsigned short second_copy_after_age;
    unsigned short third_copy_after_age;
    unsigned short ripple_mesh;
    unsigned short has_ripple_textures; // nothing reads it
};

// EFFECT_80_WHIRL. a copy holds its turns in degrees, and its size in w
struct EffectKind80Whirl {
    Vector upright_copy;
    Vector opposite_upright_copy;
    Vector slow_copy;
    Vector slow_copy_back;
    Vector middle_copy;
    Vector middle_copy_back;
    Vector fast_copy;
    Vector fast_copy_back;
    float slow_copy_alpha;
    float middle_copy_alpha;
    float fast_copy_alpha;
    float mesh_1_late_size;
    float slow_copy_back_alpha;
    float middle_copy_back_alpha;
    float fast_copy_back_alpha;
    float mesh_1_late_turn; // in degrees
};

// EFFECT_WARP's variants. EFFECT_WARP_SURGING is EFFECT_WARP_OPEN with more
// particles, and it starts surge_steps counting. while it counts, two more
// meshes show and then fade out
#define EFFECT_WARP_OPENING 0
#define EFFECT_WARP_CLOSING 1 // fades out, and ends
#define EFFECT_WARP_OPEN 2
#define EFFECT_WARP_SURGING 3

// a copy's x is its width and y its height. z is how far it turns each step, in
// degrees, and w is its alpha
struct EffectWarp {
    Vector mesh_5_scale;
    // x, y and z size mesh 0's culling sphere. the mesh is drawn unscaled
    Vector mesh_0_culling_scale;
    Vector mesh_1_scale;
    Vector meshes_2_3_scale;
    Vector pad_40;
    Vector mesh_4_scale;
    Vector mesh_6_fast_copy;
    Vector mesh_7_fast_copy;
    Vector mesh_6_slow_copy;
    Vector mesh_7_slow_copy;
};

struct EffectWarpWords {
    unsigned short surge_steps; // 0 until the surge begins
};

struct EffectKatanaOverlay {
    Vector mesh_scale;
};

struct EffectKaenBall {
    Vector ball_point; // w is the alpha of the ball's meshes
    float ball_scale;
    float near_mesh_peak_alpha;
    float near_mesh_alpha;
    float near_mesh_scale;
    Vector pad_20[4];
    // in degrees. the two turn opposite ways. the draw reads neither turns nor
    // carrier_angles
    Vector turns[2];
    Vector carrier_angles;
    float pad_90[2];
    float unk_98;
    float unk_9c;
};

// the moves of EFFECT_KAEN_BALL's item in which the ball flies and ends
#define EFFECT_KAEN_BALL_FLIGHT_MOVE 2
#define EFFECT_KAEN_BALL_END_MOVE 4

struct EffectKaenBallWords {
    unsigned short end_steps; // 0 until the ball's end begins
    unsigned short touched; // 1 once the item in flight touches something
};

struct EffectHitDebris {
    Vector direction;
    Vector direction_angles; // nothing reads them
    Vector still_mesh_scale;
    Vector growing_mesh_scale;
};

// part counts through a CHAR_KASEK's parts, and on through a CHAR_KAS_F's. part
// and EffectKasekDebris.kas_f_index are each an index plus 0.1, which truncates
// to the index
struct EffectKasekDebrisThrower {
    float pad_0[3];
    float part;
    float pad_10[3];
    float wait_steps; // until it throws
    float pad_20[3];
    float throw_steps; // it throws in about 3 of every 4 of them
};

#define EFFECT_KASEK_DEBRIS_THROWERS 2

struct EffectKasekDebris {
    EffectKasekDebrisThrower throwers[EFFECT_KASEK_DEBRIS_THROWERS];
    float pad_60[15];
    // the index in units of the last CHAR_KAS_F found. until one is found, it
    // is the player's
    float kas_f_index;
};

struct EffectBombBurst {
    Vector copies[3]; // a copy's point, with its turn about z in w
};

struct EffectBombBurstWords {
    unsigned short pad_0;
    unsigned short copy_count;
    unsigned short copy_interval; // in steps
    unsigned short falling_end_age;
    unsigned short rising_after_age;
};

struct EffectKagePuffs {
    float scale;
    float turn;
    float turn_step;
    float alpha;
    float pad_10;
    // the draw reads this in place of turn. nothing sets it
    float drawn_turn;
};

// RISE lifts one mesh. other ground impacts splash in water or throw puffs and
// fragments on dry ground. unlisted variants behave like
// EFFECT_GROUND_IMPACT_THROW
#define EFFECT_GROUND_IMPACT_THROW 0
#define EFFECT_GROUND_IMPACT_RISE 3
#define EFFECT_GROUND_IMPACT_THROW_LESS 4
#define EFFECT_GROUND_IMPACT_PUFFS 6 // throws no pieces

struct EffectGroundImpact {
    Vector ground_normal; // nothing reads it
    Vector mesh_point;
    Vector mesh_scale;
};

struct EffectGroundImpactWords {
    unsigned short variant; // the variant. a splash in water leaves it 0
    unsigned short steps_per_mesh;
};

// EFFECT_POINT_LIGHT's variants, each a colour, an attenuation and a range
#define EFFECT_LIGHT_PRESET_YELLOW 0
// these two start white, and the first update gives them their colour
#define EFFECT_LIGHT_PRESET_PALE_YELLOW 1
#define EFFECT_LIGHT_PRESET_PALE_BLUE 2
#define EFFECT_LIGHT_PRESET_BURST 3 // for the bursts
#define EFFECT_LIGHT_PRESET_BLUE 4 // also sets the effect's unit
#define EFFECT_LIGHT_PRESET_SPARK 5 // for EFFECT_SPARK
#define EFFECT_LIGHT_PRESET_ORANGE 6 // also sets the effect's unit

struct EffectDaStamp {
    Vector first_scale;
    Vector pad_10;
    Vector second_scale;
    Vector pad_30;
    Vector tall_scale;
    Vector unk_50;
    Vector pad_60[3];
    Vector facing_scale;
};

struct EffectDaStampWords {
    unsigned short pad_0;
    unsigned short fade_age; // 0 until the fade begins
};

struct EffectOnibi {
    Vector past_points[EFFECT_PAST_POINTS]; // newest first
};

struct EffectOnibiWords {
    unsigned short pad_0;
    unsigned short ending;
};

// the draw reads only tail_scale
struct EffectBoneTail {
    Vector tail_scale;
    Vector late_scales[2];
    // unit position when each late scale began growing
    Vector late_points[2];
};

struct EffectBoneBurst {
    Vector first_scale;
    Vector pad_10;
    Vector second_scale;
    Vector pad_30;
    Vector tall_scale; // no draw reads it
    Vector unk_50;
    Vector direction;
};

// EFFECT_ARUMA's variants. on a CHAR_S_ARU the variant is one of these plus
// EFFECT_ARUMA_S_ARU. that unit's model numbers the same meshes 4 higher
#define EFFECT_ARUMA_BALL 0
#define EFFECT_ARUMA_LASER 1
#define EFFECT_ARUMA_MARIO 2
// unless EFFECT_ARUMA_S_ARU is set, the hold ends early if the struck unit and
// the character wielding the weapon have different kinds
#define EFFECT_ARUMA_MARIO_HOLD 3
#define EFFECT_ARUMA_LONG_GLOW 4
#define EFFECT_ARUMA_SHORT_GLOW 5
#define EFFECT_ARUMA_BALL_BURST 6
#define EFFECT_ARUMA_LASER_BURST 7
#define EFFECT_ARUMA_S_ARU 8

// EFFECT_ARUMA_BALL
struct EffectArumaBall {
    Vector pad_0;
    float launch_point[3]; // where the item was launched
    float stretch_alpha;
    Vector pad_20[2];
    float pad_40[2];
    float turn;
    float pulse_alpha;
};

struct EffectArumaBallWords {
    unsigned short pad_0;
    unsigned short launch_age;
};

// EFFECT_ARUMA_LONG_GLOW and EFFECT_ARUMA_SHORT_GLOW
struct EffectArumaGlow {
    float fixed_scale;
    float unk_4;
    float unk_8;
    float glow_alpha;
    Vector glow_scale;
};

struct EffectArumaGlowWords {
    unsigned short opaque_age;
    unsigned short fade_out_age;
    unsigned short start_motion; // nothing reads it
    unsigned short cut_short;
};

// EFFECT_ARUMA_LASER
struct EffectArumaLaser {
    Vector pad_0[4];
    float pad_40[2];
    float turn;
    float pulse_alpha;
};

// EFFECT_ARUMA_MARIO
struct EffectArumaMario {
    Vector facing_scale;
    Vector still_mesh_scale;
    Vector animated_scale;
};

struct EffectArumaMarioWords {
    unsigned short fade_out_age; // 0 until the item is in move 5
};

// EFFECT_ARUMA_MARIO_HOLD
struct EffectArumaMarioHold {
    Vector pad_0;
    Vector first_pair_scale;
    Vector second_pair_scale;
    Vector facing_pair_scale;
};

struct EffectArumaMarioHoldWords {
    unsigned short fading_out;
};

struct EffectWeaponOverlay {
    Vector scale;
};

struct EffectHyoga {
    Vector facing_scale;
    Vector upright_scale;
    Vector spin_scale;
    float first_spin;
    float first_spin_step;
    float second_spin;
    float second_spin_step;
    float ground_turn;
    float ground_turn_step;
    float unk_48;
    float pad_4c;
    Vector full_scale;
    Vector ground_scale;
    Vector rest_normal;
    Vector rising_scale;
    // x is the radius and y the turn. z, the turn between meshes, stays 0
    Vector orbit;
};

struct EffectHyogaWords {
    unsigned short burst_age;
    unsigned short burst_pieces; // how many the burst throws
    unsigned short impact_age;
    // how many steps after burst_age an effect of level 3 bursts. always 0
    unsigned short burst_delay;
    unsigned short burst_count; // nothing reads it
};

struct EffectHyogaPieces {
    float placement_count; // how many of placements are set
    float pad_4;
    // two copies of mesh 0x10 stand at these shares of each piece's length
    float first_share;
    float second_share;
    // a piece's x picks its mesh, and its y the unit's part it stands at. it
    // turns about z by its z, and then about x by its w
    Vector placements[3];
};

struct EffectSparkBolt {
    Matrix aim; // each bolt turns it at random for its own aim
    Vector target;
    Vector pad_50[4];
    Vector rest_normal;
};

struct EffectSparkBoltWords {
    unsigned short bolt_steps;
};

struct EffectSpark {
    float unk_0;
    float pad_4[3];
    float ground_full_scale;
    float ground_scale;
    float ground_alpha;
    float facing_alpha;
    // no draw reads ring_full_scale or ring_scale. effect_spark_ring.scale
    // sizes the ring instead
    float ring_full_scale;
    float ring_scale;
    float ring_alpha;
    float pad_2c;
    // the values of ring_full_scale, ring_scale and ring_alpha over again
    float unk_30;
    float unk_34;
    float unk_38;
    float pad_3c;
    float facing_full_width;
    float facing_width;
    float facing_full_height;
    float facing_height;
    Vector pad_50[3];
    float piece_scale_x;
    float piece_scale_y;
    float piece_scale_z;
    // how high part 1 of the player stood above part 3 at the start
    float start_height;
    Vector rest_normal;
};

struct EffectSparkWords {
    unsigned short struck;
    unsigned short ending;
    unsigned short ending_age;
    unsigned short shown;
};

struct EffectKatanaSwell {
    Vector facing_scale;
    Vector pad_10;
    Vector spin_scale;
    float first_spin;
    float first_spin_step;
    float second_spin;
    float second_spin_step;
    Vector pad_40;
    Vector unk_50;
    Vector pad_60;
    Vector carrier_normal;
};

struct EffectKatanaSwellWords {
    unsigned short pad_0;
    unsigned short start_motion;
};

struct EffectGlint {
    Vector scale;
};

struct EffectGlintWords {
    unsigned short pad_0;
    unsigned short hammer_level;
};

struct EffectPulsingSpurtWords {
    unsigned short state;
    unsigned short throwing;
};

// EFFECT_ARMY's states
#define EFFECT_ARMY_GRENADE 0 // waits for its item to burst
#define EFFECT_ARMY_ROCKET_FLIGHT 1 // ends in an EFFECT_ARMY_ROCKET_BURST
#define EFFECT_ARMY_ROCKET_BURST 2
#define EFFECT_ARMY_MUZZLE_FLASH 4
#define EFFECT_ARMY_GUN_BURST 5 // bursts as EFFECT_GUN_BLAST does
#define EFFECT_ARMY_GUN_SMOKE 6

// EFFECT_ARMY_GRENADE and EFFECT_ARMY_ROCKET_BURST
struct EffectArmyWords {
    unsigned short state;
    unsigned short burst_steps; // since the burst began
    unsigned short ground_found; // 1 where the burst's last probe met ground
};

// EFFECT_ARMY_GUN_BURST
struct EffectArmyGunBurst {
    Vector unk_0[5];
    float copy_turns[2 * EFFECT_GUN_BLAST_COPIES];
    float pad_78[6];
    Vector muzzle_offset;
};

#define EFFECT_ARMY_GUN_SMOKE_PUFFS 4

// EFFECT_ARMY_GUN_SMOKE
struct EffectArmyGunPuffs {
    Vector puff_points[EFFECT_ARMY_GUN_SMOKE_PUFFS];
    Vector puff_sizes[EFFECT_ARMY_GUN_SMOKE_PUFFS]; // x and y hold a size
    float puff_turns[EFFECT_ARMY_GUN_SMOKE_PUFFS];
    Vector muzzle_offset;
};

struct EffectArmyGunPuffsWords {
    unsigned short state;
    unsigned short puff_meshes[EFFECT_ARMY_GUN_SMOKE_PUFFS];
};

// EFFECT_ARMY_MUZZLE_FLASH, EFFECT_TANK_MUZZLE_FLASH, EFFECT_HELI_MUZZLE_FLASH
// and EFFECT_TRUCK_SHOT_MUZZLE_FLASH, which share an update and a draw. the
// draw shows flash_mesh for EFFECT_ARMY and EFFECT_HELI alone
struct EffectMuzzleFlash {
    Vector flash_scale;
    Vector unk_10[7]; // six scales, and turns in the last
    Vector pad_80;
    Vector muzzle_offset;
};

struct EffectMuzzleFlashWords {
    unsigned short state;
    unsigned short pad_2;
    unsigned short flash_mesh;
    unsigned short glow_mesh;
    unsigned short muzzle_corner; // for EFFECT_ARMY alone
};

// EFFECT_ARMY_ROCKET_FLIGHT
struct EffectArmyRocketFlight {
    Vector facing_scale;
    Vector tail_scale;
    Vector pad_20[7];
    Vector nozzle_offset;
};

// EFFECT_SWAT's states
#define EFFECT_SWAT_FLIGHT 0 // smoke off a grenade
#define EFFECT_SWAT_FLASH 1
#define EFFECT_SWAT_SPURT 2 // blood that spurts off the player
#define EFFECT_SWAT_STICK 3 // the glow of a carried stick
#define EFFECT_SWAT_BALL 4

// the moves of its item that an EFFECT_SWAT_BALL follows
#define EFFECT_SWAT_BALL_THROWN_MOVE 1
#define EFFECT_SWAT_BALL_BURST_MOVE 2
#define EFFECT_SWAT_BALL_SPARKS 4

// EFFECT_SWAT_BALL
struct EffectSwat {
    Vector every_phase_scale;
    Vector started_scale; // mesh 6 takes its alpha from every_phase_scale
    Vector thrown_scale;
    // about z. mesh_0_turn is for the first of mesh 0's copies
    float mesh_3_turn;
    float mesh_6_turn;
    float mesh_0_turn;
    float pad_3c;
    // offsets from the effect along the world's axes, with an alpha in w
    Vector sparks[EFFECT_SWAT_BALL_SPARKS];
};

struct EffectSwatWords {
    unsigned short state;
    // EFFECT_SWAT_BALL_STARTED at first. once the item comes to
    // EFFECT_SWAT_BALL_THROWN_MOVE or EFFECT_SWAT_BALL_BURST_MOVE, this is
    // that move
    unsigned short phase;
    unsigned short spark_count;
    unsigned short burst_steps;
    unsigned short touched_player;
};

// EFFECT_UFO's states
#define EFFECT_UFO_BEAM 0
#define EFFECT_UFO_BEAM_HIT 1 // on the player
#define EFFECT_UFO_TURNING_PAIR 2

// EFFECT_UFO_BEAM
#define EFFECT_UFO_BEAM_LENGTH 25.0F
#define EFFECT_UFO_STRIP_POINTS_MOST 6
struct EffectUfo {
    // beam tip positions. heads[0] is next, heads[1] is current, then newest to
    // oldest
    Vector heads[EFFECT_UFO_STRIP_POINTS_MOST + 1];
    Vector muzzle_scale; // the draw reads only w of this and of end_scale
    Vector end_scale;
    Vector muzzle_offset;
};

struct EffectUfoWords {
    unsigned short state;
    unsigned short strip_points; // how many of heads the strip runs through
};

// EFFECT_UFO_BEAM_HIT
struct EffectUfoBeamHit {
    Vector pad_0[7];
    float pad_70[3];
    float alpha;
};

struct EffectUfoBeamHitWords {
    unsigned short state;
    unsigned short pad_2;
    unsigned short emit_steps;
};

// EFFECT_UFO_TURNING_PAIR
struct EffectUfoTurningPair {
    float facing_size;
    float unk_4;
    float unk_8;
    float turn_sine; // nothing reads this or turn_cosine
    float width;
    float length;
    float turn;
    float turn_cosine;
    float start_turn;
    float turn_step;
    float pad_28[2];
    Vector pad_30[6];
    Vector offset;
};

struct EffectUfoTurningPairWords {
    unsigned short state;
};

// EFFECT_TANK's states
#define EFFECT_TANK_CHAIN_JETS 0
#define EFFECT_TANK_SHELL 1
#define EFFECT_TANK_REAR_JETS 2
#define EFFECT_TANK_THIN_REAR_JETS 3
#define EFFECT_TANK_MUZZLE_FLASH 4
#define EFFECT_TANK_FRONT_JETS 5
#define EFFECT_TANK_MUZZLE_FLARE 6

struct EffectTankWords {
    // by a bug, EFFECT_TANK_SHELL's update keeps its shell's move here
    unsigned short state;
    // maximum particle speed for the thin rear jets in increments of 0.02 per
    // step
    unsigned short jet_speed;
};

// EFFECT_HELI's states
#define EFFECT_HELI_DOWNWASH 0
#define EFFECT_HELI_MUZZLE_FLASH 1
#define EFFECT_HELI_ROCKET_FLIGHT 2 // can end in EFFECT_HELI_ROCKET_BURST
#define EFFECT_HELI_ROCKET_BURST 3
#define EFFECT_HELI_ROUND 4 // bursts as its item does
#define EFFECT_HELI_REAR_JETS 5
#define EFFECT_HELI_FRONT_JETS 6

// EFFECT_HELI_DOWNWASH
struct EffectHeliWords {
    unsigned short state;
    unsigned short emits_now; // whether the next update emits
};

// EFFECT_HELI_ROCKET_FLIGHT
struct EffectHeliRocketFlight {
    Vector facing_scale;
    Vector tail_scale;
    Vector pad_20[7];
    Vector nozzle_offset;
};

// EFFECT_CHARGE_FULL and EFFECT_CHARGE_RISING
struct EffectChargeWords {
    unsigned short pattern_on; // whether EFFECT_STREAKS runs on the item
    unsigned short burst_pending;
    unsigned short rumble_pending;
};

// smaller, slower motes with a 1 in 16 chance to spawn each step
#define EFFECT_MOTES_SPARSE 1

struct EffectMotesWords {
    unsigned short state;
};

#define EFFECT_ZANBA_PASSES 3

struct EffectZanba {
    Vector pass_points[EFFECT_ZANBA_PASSES];
    Vector pass_directions[EFFECT_ZANBA_PASSES];
    Vector pad_60[2];
    Vector rest_normal; // the player's rest normal. nothing reads it
    Vector scale;
};

struct EffectZanbaWords {
    unsigned short carrier_motion;
};

// EFFECT_BOKU's states
#define EFFECT_BOKU_BURST 0
#define EFFECT_BOKU_LOW_HEALTH 1

// EFFECT_BOKU_BURST
struct EffectBoku {
    float unk_0[3];
    float upright_scale;
    // x and z grow to 0.8 of w, which is not an alpha
    Vector ground_scale;
    Vector early_ground_scale;
    Vector upright_turns;
    Vector upright_widths;
    Vector upright_turn_steps;
    Vector early_ground_turns;
    float ground_alpha;
    float unk_74;
    float early_ground_alpha;
    float upright_alpha;
    float pair_scale_x;
    float pair_scale_y;
    float pair_scale_z;
    float wide_ground_alpha;
    float pair_alpha;
    float pad_94[3];
};

struct EffectBokuWords {
    unsigned short state;
    unsigned short low_health; // for EFFECT_BOKU_LOW_HEALTH
};

enum WeaponFlashState {
    EFFECT_WEAPON_FLASH_IMPACT, // sparks and camera shake
    EFFECT_WEAPON_FLASH_GROW // draw four meshes that grow with age
};

struct EffectWeaponFlashWords {
    unsigned short state;
};

struct EffectPartSpurt {
    Vector part_point;
    Vector throw_velocity;
};

struct EffectPartSpurtWords {
    unsigned short state;
    unsigned short part;
};

// EFFECT_KASEK's states, each a limb. the first two are a CHAR_KASEK's, and the
// last two a CHAR_KAS_F's. by a shipped bug, the start releases the effect on a
// CHAR_KAS_F
#define EFFECT_KASEK_FIRST_LIMB 0
#define EFFECT_KASEK_SECOND_LIMB 1
#define EFFECT_KASEK_KAS_F_FIRST_LIMB 2
#define EFFECT_KASEK_KAS_F_SECOND_LIMB 3

struct EffectKasek {
    // along throw_part's x axis. a negative length runs the other way
    float limb_length;
    float limb_radius;
    float pad_8;
    float alpha;
};

struct EffectKasekWords {
    unsigned short state;
    unsigned short throw_part;
};

// EFFECT_DOKU's states
#define EFFECT_DOKU_FIRE 0
#define EFFECT_DOKU_BURST 1
#define EFFECT_DOKU_DEFLECT 2 // the start releases it at once
#define EFFECT_DOKU_PUFFS 3 // throws EFFECT_DOKU_AURA's puffs each step
// starts a sound, and ends at its first step
#define EFFECT_DOKU_SOUNDING 4
#define EFFECT_DOKU_HOMING 5
#define EFFECT_DOKU_FLASH 6

struct EffectDokuWords {
    unsigned short state;
};

// EFFECT_DOKU_BURST
struct EffectDokuBurst {
    Vector mesh_scales[6];
};

// EFFECT_DOKU_FIRE
struct EffectDokuFire {
    float unk_0[3];
    float alpha;
};

// EFFECT_DOKU_FLASH
struct EffectDokuFlash {
    Vector mesh_scale;
};

// EFFECT_DOKU_HOMING
struct EffectDokuHoming {
    Vector mesh_scale;
    Vector pad_10[8];
    float trail_width;
    float pad_94[3];
};

struct EffectDokuHomingWords {
    unsigned short state;
    unsigned short trail_mesh;
};

struct EffectDeflect {
    Vector pad_0;
    Vector facing;
    float roll; // on a CHAR_DOKU alone
    float pad_24[3];
};

#define EFFECT_HITODAMA_PULSE 0 // EFFECT_HITODAMA's one state

// the unit's moves that EFFECT_HITODAMA follows
#define EFFECT_HITODAMA_PULSE_MOVE 0xe
#define EFFECT_HITODAMA_FADE_MOVE 5

struct EffectHitodama {
    // mesh 0xc's scale, mesh 0xb's, and one for meshes 0xd, 0xe and 0xf
    Vector mesh_scales[3];
    float pad_30[3];
    float fade_start_alpha;
};

struct EffectHitodamaWords {
    unsigned short state;
    // the unit's move as the effect started. once the unit comes to
    // EFFECT_HITODAMA_PULSE_MOVE or EFFECT_HITODAMA_FADE_MOVE, this is that
    // move
    unsigned short followed_move;
};

// EFFECT_KOTEI's states 1 to 6 do nothing, and last until released
#define EFFECT_KOTEI_SPIN 0

// the phases of an EFFECT_KOTEI_SPIN
#define EFFECT_KOTEI_GROWING 1
#define EFFECT_KOTEI_FADING 5

struct EffectKotei {
    Vector early_scale;
    Vector late_scale;
    float turn;
    float counter_turn;
    float first_alpha;
    float second_alpha;
};

struct EffectKoteiWords {
    unsigned short state;
    unsigned short phase;
    unsigned short early_shown;
    unsigned short late_shown;
};

// EFFECT_SUMAU's states
#define EFFECT_SUMAU_FIRE 0
#define EFFECT_SUMAU_BALL 1 // ends in an EFFECT_SUMAU_BURST
#define EFFECT_SUMAU_BURST 2
#define EFFECT_SUMAU_HIT 3 // on the player
#define EFFECT_SUMAU_WAVE 4 // starts an EFFECT_SUMAU_PULSE as it glows
#define EFFECT_SUMAU_PULSE 5

// the unit's part that the fire and the ball are thrown from
#define EFFECT_SUMAU_THROW_PART 9

struct EffectSumauWords {
    unsigned short state;
};

// the moves of its item in which an EFFECT_SUMAU_BALL draws
#define EFFECT_SUMAU_SPRAY_MOVE 2
#define EFFECT_SUMAU_END_MOVE 4

// EFFECT_SUMAU_BALL
struct EffectSumauBall {
    Vector scale;
    Vector second_scale; // no draw reads it
    float full_scale;
    float full_second_scale;
    float pad_28[2];
    Vector spray_point;
};

struct EffectSumauBallWords {
    unsigned short state;
    unsigned short followed_move; // the item's move at the last update
};

// EFFECT_SUMAU_BURST
struct EffectSumauBurst {
    Vector first_scale; // no draw reads this or second_scale
    Vector second_scale;
    Vector flash_scale;
};

struct EffectSumauBurstWords {
    unsigned short state;
    unsigned short first_scale_steps;
    unsigned short second_scale_steps;
    unsigned short rise_end_age;
    unsigned short scatter_end_age;
    unsigned short node_throw_end_age;
    unsigned short flash_steps;
    unsigned short pad_e[2];
    unsigned short throws_rising;
};

// EFFECT_SUMAU_FIRE
struct EffectSumauFire {
    Vector scale;
    // this and aim_offset are in the space of EFFECT_SUMAU_THROW_PART
    Vector throw_offset;
    Vector aim_offset;
};

struct EffectSumauFireWords {
    unsigned short state;
    unsigned short throwing;
};

// EFFECT_SUMAU_PULSE
struct EffectSumauPulse {
    Vector mesh_scales[2];
};

struct EffectSumauPulseWords {
    unsigned short state;
    unsigned short start_move; // the item's move. nothing reads it
};

// EFFECT_SUMAU_WAVE
struct EffectSumauWave {
    Vector pad_0[9];
    Vector glow_scale;
};

struct EffectSumauWaveWords {
    unsigned short state;
    unsigned short unk_2;
    unsigned short glowing;
};

struct EffectFuSyuri {
    Vector throw_direction;
    Vector pad_10;
    Vector surface_normal;
};

struct EffectFuSyuriWords {
    unsigned short state;
    unsigned short placed;
    unsigned short surface;
    unsigned short sound_period; // in steps
};

#define EFFECT_WRECK_SPARKS_POINTS 5

struct EffectWreckSparksMesh {
    float scale;
    float lift; // how far the mesh stands off its point toward the camera
    float drawn_scale; // 0.6 to 1.1 times scale, resampled per step
    float alpha;
};

struct EffectWreckSparks {
    EffectWreckSparksMesh point_meshes[EFFECT_WRECK_SPARKS_POINTS];
    Vector points[EFFECT_WRECK_SPARKS_POINTS];
    float below_scale;
    float below_shown; // 1 to show a mesh below the effect's point, or 0
    float below_drawn_scale;
    float below_alpha;
    Vector below_point;
};

struct EffectWreckSparksWords {
    unsigned short centre_mesh;
    unsigned short point_mesh;
};

struct EffectArw03Blast {
    float pad_0[3];
    float particle_scale;
};

struct EffectArw03BlastWords {
    unsigned short pad_0;
    unsigned short unk_2;
    unsigned short burst_end_age;
    unsigned short scatter_end_age;
    unsigned short drift_start_age;
};

struct EffectEnmyBl {
    Vector first_facing_scale;
    Vector second_facing_scale;
    Vector animated_scale;
    Vector still_scale;
    float first_turn;
    float first_turn_step;
    float second_turn;
    float second_turn_step;
};

// EFFECT_YOTO's states
#define EFFECT_YOTO_LASTING 0
#define EFFECT_YOTO_HOMING 1 // flies to the player
#define EFFECT_YOTO_FLASH 2
#define EFFECT_YOTO_MOTION 3 // fades out once the motion of other changes
#define EFFECT_YOTO_BRIEF 4

// EFFECT_YOTO_HOMING and EFFECT_YOTO_FLASH
struct EffectYoto {
    Vector mesh_scale;
    Vector pad_10[8];
    float trail_width; // for EFFECT_YOTO_HOMING
    float pad_94[3];
};

struct EffectYotoWords {
    unsigned short state;
    union {
        unsigned short trail_mesh; // for EFFECT_YOTO_HOMING
        // for EFFECT_YOTO_LASTING and EFFECT_YOTO_MOTION. nothing reads it
        unsigned short start_motion;
    };
    unsigned short motion; // the motion of other, for EFFECT_YOTO_MOTION
};

// EFFECT_TRUCK_SHOT's states. 0 and 4 are released as they start
#define EFFECT_TRUCK_SHOT_MUZZLE_FLASH 1
#define EFFECT_TRUCK_SHOT_FLIGHT 2 // ends in an EFFECT_TRUCK_SHOT_BURST
#define EFFECT_TRUCK_SHOT_BURST 3

struct EffectTruckShotWords {
    unsigned short state;
    unsigned short burst_step;
    unsigned short ground_found; // nothing reads it
};

struct EffectWreckBurst {
    Vector flash_scale;
    Vector frame_scale;
};

struct EffectWreckBurstWords {
    unsigned short flash_steps;
    unsigned short animation_steps;
    unsigned short throw_start_age;
    unsigned short next_frame_age;
};

struct EffectDainaHitWords {
    unsigned short pad_0[2];
    unsigned short burst_end_age;
    unsigned short scatter_end_age;
    unsigned short shapes_start_age;
};

struct EffectKlTwist {
    Vector facing_scale;
    Vector upright_scale;
    // no draw reads this or the four spin fields below
    Vector spin_scale;
    float first_spin;
    float first_spin_step;
    float second_spin;
    float second_spin_step;
    float turn;
    float turn_step;
    float pad_48[2];
    Vector full_scale;
    Vector turning_scale;
    Vector rest_normal;
    Vector pad_80;
    // x is the radius and y the turn. z, the turn between meshes, stays 0
    Vector orbit;
};

// EFFECT_S_DOK's states
#define EFFECT_S_DOK_FIRE 0
#define EFFECT_S_DOK_TRAIL 3
#define EFFECT_S_DOK_SWORD 4
// plays a sound until the motion of other changes
#define EFFECT_S_DOK_SOUNDING 5
#define EFFECT_S_DOK_HOMING 6
#define EFFECT_S_DOK_FLASH 7

struct EffectSDokWords {
    unsigned short state;
};

// EFFECT_S_DOK_FIRE
struct EffectSDokFire {
    float unk_0[3];
    float alpha;
};

// EFFECT_S_DOK_FLASH
struct EffectSDokFlash {
    Vector mesh_scale;
};

// EFFECT_S_DOK_HOMING
struct EffectSDokHoming {
    Vector mesh_scale;
    Vector pad_10[8];
    float trail_width;
    float pad_94[3];
};

struct EffectSDokHomingWords {
    unsigned short state;
    unsigned short trail_mesh;
};

// EFFECT_S_DOK_SOUNDING
struct EffectSDokSwordSoundWords {
    unsigned short state;
    unsigned short sword_motion; // nothing reads it
    unsigned short other_motion;
};

// EFFECT_S_DOK_TRAIL
struct EffectSDokTrailWords {
    unsigned short state;
    unsigned short trail_on;
};

// EFFECT_UNAGI_BALL's states
#define EFFECT_UNAGI_BALL_FLIGHT 0
// burst at the strike point and release the effect. if the player has no
// recorded strike, the effect stays alive by mistake
#define EFFECT_UNAGI_BALL_HIT 1

// the moves of its item that an EFFECT_UNAGI_BALL_FLIGHT follows
#define EFFECT_UNAGI_BALL_GROW_MOVE 1
#define EFFECT_UNAGI_BALL_BURST_MOVE 2
// the unit's part that it is thrown from
#define EFFECT_UNAGI_BALL_THROW_PART 11

// EFFECT_UNAGI_BALL_FLIGHT
struct EffectUnagiBall {
    Vector ball_scale;
    Vector throw_scale;
    float grown_ball_scale; // nothing reads it
    float grown_throw_scale;
    float pad_28[2];
    Vector throw_point;
};

struct EffectUnagiBallWords {
    unsigned short state;
    // the item's move as the effect started, and EFFECT_UNAGI_BALL_BURST_MOVE
    // once the item comes to that
    unsigned short item_move;
};

#define EFFECT_D1_MESHES 4

struct EffectKindD1Mesh {
    float offset;
    float height;
    float turn;
    float alpha;
};

struct EffectKindD1 {
    EffectKindD1Mesh meshes[EFFECT_D1_MESHES];
};

struct EffectKindD1Words {
    // until each mesh takes its next height and turn
    unsigned short steps_left[EFFECT_D1_MESHES];
};

struct EffectKokuWords {
    unsigned short state;
};

// SOBJ_GL_MSQUARE1 moves 2 to 7 all use half alpha. moves 5 and 7 draw
// at 70 percent width, the others at half width. move 8 stretches each
// axis separately, uses 60 percent alpha and lasts eight times as long
#define EFFECT_MSQUARE_FULL 0
#define EFFECT_MSQUARE_RISING 1 // SOBJ_GL_MSQUARE2 sends particles upward
#define EFFECT_MSQUARE_FULL_ALT 2 // same update and draw as FULL
#define EFFECT_MSQUARE_HALF_MOVE_2 3
#define EFFECT_MSQUARE_HALF_MOVE_3 4
#define EFFECT_MSQUARE_HALF_MOVE_4 5
#define EFFECT_MSQUARE_WIDE_MOVE_5 6
#define EFFECT_MSQUARE_HALF_MOVE_6 7
#define EFFECT_MSQUARE_WIDE_MOVE_7 8
#define EFFECT_MSQUARE_STRETCHED 9

// first_height and second_height scale the two groups of meshes on y.
// meshes using fixed_height_alpha stay at unit height
struct EffectMsquare {
    float first_turn;
    float second_turn;
    float turning_alpha;
    float base_alpha;
    float first_height;
    float first_height_alpha;
    float second_height;
    float second_height_alpha;
    float facing_alpha;
    float fixed_height_alpha;
    float pad_28[2];
};

struct EffectMsquareWords {
    unsigned short state;
    // turning_alpha and base_alpha rise until this age, pulse for hold_steps,
    // and then fall
    unsigned short rise_end_age;
    unsigned short hold_steps;
    unsigned short fall_steps; // the update never reads it
};

// EFFECT_ITEM_GLOW's states, each named for the item it is on
#define EFFECT_ITEM_GLOW_HAMMER 0 // on an ITEM_HAM too
#define EFFECT_ITEM_GLOW_ZANBA 1
#define EFFECT_ITEM_GLOW_SKATA 2
#define EFFECT_ITEM_GLOW_SSABE 3

// the item's move during which meshes_shown is 0
#define EFFECT_ITEM_GLOW_HIDING_MOVE 1

// EFFECT_ITEM_GLOW_SKATA and EFFECT_ITEM_GLOW_SSABE
struct EffectItemGlowWords {
    unsigned short state;
    unsigned short meshes_shown;
    // the steps between EFFECT_ITEM_GLOW_SSABE's mesh picks. it is always 1
    unsigned short mesh_steps;
};

// the hammer and Zanba item glows use effect_glint_draw. both the vector and
// word records must match the layout of EFFECT_GLINT
struct EffectItemGlowGlint {
    Vector scale;
};

struct EffectItemGlowGlintWords {
    unsigned short state;
    unsigned short hammer_level;
};

struct EffectOkLaserBeam {
    Vector ends[4]; // newest first
};

struct EffectOkLaserBurst {
    float upper_scale;
    float lower_scale;
    float unk_8;
    float unk_c;
    Vector upper_point;
    Vector throw_point;
};

struct EffectOkLaserBurstWords {
    unsigned short item_move;
    unsigned short burst_age;
};

struct EffectBulletBurst {
    Vector mesh_scale;
};

struct EffectBulletBurstWords {
    unsigned short pad_0;
    unsigned short first_mesh; // the draw shows this mesh and the next
};

struct EffectSmSyWords {
    unsigned short last_move; // the item's move at the last update
    unsigned short burst_steps; // counted in the item's burst move
};

// EFFECT_DRAGN's variants. the start keeps the variant in Effect.dragn_variant,
// and releases an effect of variant 0
#define EFFECT_DRAGN_PLUME 1
#define EFFECT_DRAGN_BODY 2 // starts the bursts
#define EFFECT_DRAGN_BURST 3
// the variant of a burst's flickering particles, whose alpha is random each
// step. no effect has it
#define EFFECT_DRAGN_FLICKER 0

// the unit's part that an EFFECT_DRAGN_BODY throws from. every variant looks
// for the ground above and below it
#define EFFECT_DRAGN_PART 5

// EFFECT_DRAGN_PLUME and EFFECT_DRAGN_BURST
struct EffectDragn {
    // ground hit from the probe at effect start, or the unit's position for a
    // plume whose probe missed
    Vector ground_point;
};

struct EffectArw01Hit {
    Vector hit_point;
    Vector direction;
    Vector local_hit_point; // in other's space
    Vector mesh_scale;
};

struct EffectArw01HitWords {
    // EFFECT_BLOOD's variant for the kind of other. the effect throws particles
    // only for plain blood, the CC variant and sparks
    unsigned short struck_variant;
};

// the steps that a cycle of EFFECT_RAY_FLARE's glows and rays lasts
#define EFFECT_RAY_FLARE_CYCLE 60.0F
#define EFFECT_RAY_FLARE_GLOWS 4
#define EFFECT_RAY_FLARE_RAYS 5

struct EffectRayFlareCycle {
    float scale;
    float step; // how far the cycle has run, or below 0 before it begins
    float steps; // how long the cycle lasts
    float turn;
};

struct EffectRayFlare {
    EffectRayFlareCycle glows[EFFECT_RAY_FLARE_GLOWS];
    // the update steps one element beyond the last ray. no other code uses the
    // extra element
    EffectRayFlareCycle rays[EFFECT_RAY_FLARE_RAYS + 1];
};

struct EffectRodHit {
    Vector pad_0;
    Vector direction; // EffectImpactStart.direction, times 0.1
    float pad_20;
    float turn;
    float pad_28[2];
    Vector offset;
};

#define EFFECT_DROP_COLLECT_MESHES 2

struct EffectDropCollectMesh {
    float scale;
    float pad_4;
    float turn;
    float alpha;
};

struct EffectDropCollect {
    EffectDropCollectMesh meshes[EFFECT_DROP_COLLECT_MESHES];
};

struct EffectDropCollectWords {
    unsigned short drop_kind; // the Drop.kind of what was collected
    unsigned short point_index; // an index in the unit's points, always 0
};

struct EffectRodRise {
    float width_scale;
    float height_scale;
    float turn;
    float alpha;
};

struct EffectRodSpread {
    float width_scale;
    float height_scale;
    float pad_8;
    float alpha;
};

struct EffectBreathPulseWords {
    unsigned short breath_on; // 1 while the unit's EFFECT_BREATH is on
};

struct EffectOverheadOverlay {
    float pad_0[3];
    float overlay_alpha;
};

// EFFECT_TOGGLE_OFF_FLASH and EFFECT_TOGGLE_FLASH
struct EffectToggleFlashWords {
    unsigned short fade_steps; // each fade's length, first in and then out
    unsigned short flash_alpha; // in 255ths
};

#endif
