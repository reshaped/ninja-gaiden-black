// emitters copy particles to a shared list (particle/list.h) or a list on a
// unit. call particle_reset before filling in kind, position, unit and any
// fields the emitter needs. the emitter can modify the original and the current
// matrix
//
// shared list settings persist across calls. changes to meshes, meshes_end,
// step, draw or wind also affect particles already on the list. changing the
// model only affects new particles
//
// a unit list comes from unit_effect_record for that kind. a missing record or
// list suppresses emission. speeds are distances per step before particle_emit
// adds its random offset
//
// mesh load is mesh_draw_count_before / MESH_DRAWS. load is the larger of mesh
// load and part_draw_count_before / PART_DRAWS. emitters skip a burst above
// their limit
//
// shape emitters sample random shapes and points. failed picks reduce the
// count. spheres use the part origin as their centre. hidden units and units
// with a record index of CHARACTERS or higher emit nothing. models must fit
// within UNIT_PARTS shapes
#ifndef PARTICLE_EMIT_H
#define PARTICLE_EMIT_H

#include "math/vector.h"
#include "particle/particle.h"

struct Effect;
struct Matrix;
struct Model;
struct Unit;

#define EFFECT_COLORS 24
// red, green, blue and alpha, each from 0 to 255
extern float effect_colors[EFFECT_COLORS][4];
// entries of effect_colors
#define SPLASH_COLOR 4 // most splashes and water rings take it
#define DROPS_COLOR 3 // most drops, a few splashes and a ring take it
extern Vector effect_muzzle_point; // a gun's muzzle, in the gun's space
// effect origin in part 2 coordinates
extern Vector effect_part_2_point;
#define EFFECT_OUTWARD_PUFFS_RING_PARTICLES 8
// each row stores x and z offsets from the ring centre followed by the x and z
// components of the launch direction
extern float
    effect_outward_puffs_ring_offsets[EFFECT_OUTWARD_PUFFS_RING_PARTICLES][4];
// steps remaining for player_water_exit_emit to produce drops
extern unsigned short player_water_exit_steps;

// emit eight particles in all directions from particle->position on the unit
// blood list. the record determines their kind. the first retains effect_unit
// and lives until removed if that pointer is non-null
void effect_blood_emit(Particle *particle, Unit *unit);
// emit one particle at point on the unit's EFFECT_BLOOD list at a tenth of
// velocity. align y with facing and turn z as close to the camera as possible.
// EFFECT_BLOOD_UNIT_MODEL_EFFECT records only emit for CHAR_DOKU and CHAR_S_DOK
void effect_blood_emit_facing(const Vector *velocity, const Vector *facing,
                              Unit *unit, const Vector *point);
// never emits because the second blood list is never allocated
void effect_blood_emit_between(Unit *unit, const Vector *from, const Vector *to,
                               const Vector *velocity, int count);
// emit one onto meshes_08_particles, 0.2 from effect_muzzle_point in the unit's
// space, drifting level
void effect_07_emit(Particle *particle, Unit *unit);
// emit eight onto meshes_08_particles, 1 to 2 above the unit, drifting out
void effect_08_emit(Particle *particle, Unit *unit);
// emit two onto fade_drag_particles near particle's position, rising slowly.
// the first keeps particle's effect_unit, and the second has none
void effect_rising_puffs_emit(Particle *particle);
// emit one splash on meshes_splash_particles and twelve drops on default_points
// near the water crossing. the point 0.05 below particle->position must lie in
// a volume
//
// for an upright volume, entry at 45 degrees to the horizontal places the
// splash on the surface. steeper entries overshoot and shallower entries fall
// short. vertical entry can send the splash to infinity
void effect_splash_emit(Particle *particle, Unit *unit);
// emit two onto meshes_0d_particles at particle's position, thrown along the
// unit's z axis. the list must have meshes, and after effect_a4_emit it has
// none
void effect_0d_emit(Particle *particle, Unit *unit);
// emit ten onto flicker_points about the unit, thrown up and out
void effect_flicker_sparks_emit(Particle *particle, Unit *unit);
// emit rising drops on default_points and a slowly sinking splash on
// meshes_splash_particles. both start 0.15 below points[part]. level controls
// drop count and speed, capped at level 2. mesh load limit 0.95
void effect_water_drops_emit_puff(Unit *unit, unsigned int level, int part);
// emit ten onto distortion_particles at particle's position, drifting up
void effect_13_emit(Particle *particle, Unit *unit);
// emit a bouncing shell casing onto the unit's EFFECT_GUNSHOT list. it emits
// nothing for a null unit or a free one
void effect_gunshot_emit(Particle *particle, Unit *unit);
// emit five as effect_blood_emit_facing does, along direction at speeds from
// 0.05 to 0.21
void effect_hit_emit(const Vector *direction, Unit *unit, const Vector *point);
// emit one onto meshes_0d_particles and one onto distortion_particles, from
// effect_part_2_point on the unit. both keep particle's effect_unit. where that
// is set, the first lives until removed
void effect_2f_emit(Particle *particle, Unit *unit);
// emit a ring of EFFECT_OUTWARD_PUFFS around points[part] on
// meshes_outward_puffs_particles. counts of 4 or more emit two rings. clamp
// count to 1 through 10 for size, life and speed. character kind lowers the
// centre by up to 1.54
void effect_outward_puffs_emit_rings(unsigned int count, Unit *unit, int part);
// unknown circle modes fall back to EFFECT_OUTWARD_PUFFS_OUTWARD
#define EFFECT_OUTWARD_PUFFS_OUTWARD 1 // out from point
#define EFFECT_OUTWARD_PUFFS_ALONG_DIRECTION 3 // out, and along direction
// emit count + 6 of EFFECT_OUTWARD_PUFFS onto meshes_outward_puffs_particles,
// at random on the circle of radius about point, square to direction. count is
// 1 or more, and above 10 counts as 10. it also sets their size, life and
// speed. unit may be null
void effect_outward_puffs_emit_circle(const float *point, unsigned int count,
                                      Unit *unit, const Vector *direction,
                                      float radius, int mode);
// emit two particles on meshes_0d_particles and one on distortion_particles
// from part 2. the first on each list retains effect_unit. both live until
// removed if that pointer is non-null
void effect_32_emit(Particle *particle, Unit *unit);
// probe downward from 5 to 20 below the matrix origin. emit a ring of six on
// meshes_outward_puffs_particles at the hit. a null matrix selects part 0. unit
// is required
void effect_downwash_emit(Particle *particle, Unit *unit, const Matrix *matrix);
// emit two jets down and back in matrix space on distortion_particles. repeat
// at the same positions on meshes_08_particles using the unit's second model. a
// null matrix selects part 0. unit is required.
//
// this leaves meshes_08_particles using particle_step_grow_to_base. other
// emitters need particle_step, but only effect_fuse_puffs_emit and
// effect_doku_aura_emit restore it
void effect_rear_jets_emit(Particle *particle, Unit *unit,
                           const Matrix *matrix);
// emit two jets as effect_rear_jets_emit does, onto distortion_particles alone.
// unit may be null where matrix is not
void effect_front_jets_emit(Particle *particle, Unit *unit,
                            const Matrix *matrix);
// launch two trail_points sparks backwards along local z, starting 0.2 behind
// the particle
void effect_fuse_sparks_emit(Particle *particle, Unit *unit);
// emit one puff on meshes_08_particles starting 0.16 behind the particle and
// drifting backwards along local z
void effect_fuse_puffs_emit(Particle *particle, Unit *unit);
// emit two onto flicker_points about particle's position, thrown up and out.
// the limit is a load of 0.9
void effect_beam_burst_emit_pair(Particle *particle, Unit *unit);
// emit four of the unit's model onto fade_from_one_particles about particle's
// position, thrown up and out and tumbling. the limit is a load of 0.92
void effect_beam_burst_emit_spinning(Particle *particle, Unit *unit);
// emit three onto mesh_growth_particles near point: one that rises and spins,
// and two that don't move. the limit is a load of 0.95
void effect_beam_burst_emit_at_point(Particle *particle, Unit *unit,
                                     const Vector *point);
// emit a burst of EFFECT_BODY_PUFFS onto mesh_growth_particles about point,
// sized by scale. they live from half of life to one and a quarter times life.
// a life below 5 emits nothing. unit may be null
void effect_body_puffs_emit_burst(Unit *unit, const float *point, float scale,
                                  int life);
// emit a piece on bounce_decal_particles with the unit's model and orientation.
// supply at least one model node. a single node starts at its part. multiple
// nodes start at the unit position.
//
// except for CHAR_GUURU, also emit twenty particles at the unit position on its
// EFFECT_BLOOD list with the piece's velocity
void effect_broken_piece_emit(Particle *particle, Unit *unit);
// emit trail_count bubbles on wave_particles using the unit model and the
// supplied particle velocity. set wave_way to PARTICLE_WAVE_DRAGGED or
// PARTICLE_WAVE_UNDRAGGED. for undragged waves store a quarter of the initial y
// swing in radians in vars[1].z. mesh load limit 0.95
void effect_arrow_streak_emit(Particle *particle);
// emit twelve onto fade_drag_particles about unit, drifting out and slowing
void effect_arrow_hit_emit(Particle *particle, Unit *unit);
// emit one of EFFECT_TRACER onto effect_tracer_strips for a bullet. unit must
// be an item, or it emits nothing. an ITEM_BULLT_02, ITEM_BULLT_08,
// ITEM_BULLT_10 or ITEM_M_BLT_10 also needs a carrier or an owner
void effect_tracer_emit(Unit *unit);

// reserve a trail point beyond the visible strip for the emission direction
#define EFFECT_STREAKS_DIRECTION_POINT 8
// emit onto trail_particles. every pattern needs a unit. INWARD, OUTWARD and
// the charge bursts use the unit's origin. SPIRAL wraps around a character.
// INWARD_CONE converges near part 2
//
// parries and coloured bursts spread from point into the hemisphere facing
// direction. hits spread around the full axis. KAEN_BALL converges on
// PART_11_POINT on part 11. pass that location in point.xyz and the starting
// radius in point.w. COLOUR_SPRAY uses direction as RGB in the range 0 to 255
//
// attach creates an invisible emitter. hits, parries and coloured bursts repeat
// briefly. the other supported patterns repeat until
// particle_list_remove_effect_unit removes the emitter. never attach KAEN_BALL
// or COLOUR_SPRAY. the repeat call would pass a null point
void effect_streaks_emit(Unit *unit, unsigned short pattern, int attach,
                         const Vector *point, const Vector *direction);
// emit fifteen sparks and fifteen embers onto the second EFFECT_GUNSHOT list of
// particle's unit, which is a gun. they fly back from effect_muzzle_point along
// the gun's x axis
void effect_blast_sparks_emit(Particle *particle);
// the muzzle of a CHAR_S_ARM's gun, in the space of the gun's part 0
#define EFFECT_ARMY_GUN_POINT_X (-0.08777F)
#define EFFECT_ARMY_GUN_POINT_Y (-0.07042F)
#define EFFECT_ARMY_GUN_POINT_Z 1.1823F
// emit as effect_blast_sparks_emit does, onto meshes_08_particles and from the
// muzzle above. effect's unit must be the gun, not the CHAR_S_ARM. near the
// world's origin they fly back along the gun's x axis, and far from the origin
// they fly toward it
void effect_blast_sparks_emit_from_effect(Effect *effect);
// emit thirty onto meshes_sohei_magic_particles from particle's position,
// thrown every way. they take the model of particle's unit. the first twenty
// hold particle's nodes[0], and the last ten no node
void effect_sohei_magic_emit(Particle *particle);
// emit two of EFFECT_DA_RAIL onto fade_particles, about the line from the
// unit's part 11 toward point
void effect_da_rail_emit_sparks(Unit *unit, const float *point);
// the effect_furau_ice_emit_ emitters need particle's model. its trail_count is
// how many effect_furau_ice_emit_scatter emits, and how many the others
// throw

// emit trail_count onto meshes_08_particles about particle, drifting out
void effect_furau_ice_emit_scatter(Particle *particle);
// emit 25 onto meshes_08_particles in a circle about particle's position. then
// throw trail_count up and out, onto fade_from_one_particles. the limit is a
// mesh load of 0.95
void effect_furau_ice_emit_circle(Particle *particle);
// emit three onto meshes_08_particles above particle's position, then throw
// trail_count as effect_furau_ice_emit_circle does, slower and smaller
void effect_furau_ice_emit_raised(Particle *particle);
// effect_marub_emit_still and effect_marub_emit_ahead take a particle of
// EFFECT_MARUB, and need its model and its life. its node_count holds a mode
// that particle_step reads
#define EFFECT_MARUB_HELD 0 // at its offset from its unit's position
#define EFFECT_MARUB_GROWING 4

// emit one onto meshes_08_particles, still. with EFFECT_MARUB_HELD it stays
// within 0.2 of its unit's position along each axis
void effect_marub_emit_still(Particle *particle);
// emit one onto meshes_08_particles, still. it is turned as its unit is, then
// an eighth of a turn about x. it stands 1.2 from particle's position, along
// the z axis so turned. with EFFECT_MARUB_GROWING it grows
void effect_marub_emit_ahead(Particle *particle);
// emit twelve tumbling EFFECT_MARUB_PIECE particles from point on
// fade_from_one_particles. follow with six rings of EFFECT_OUTWARD_PUFFS on
// meshes_outward_puffs_particles, each rising faster than the last. node_count
// is unused
void effect_marub_emit_burst(short node_count, const float *point);
// emit two of EFFECT_DEFEAT of model onto meshes_08_particles at the point of
// one of the unit's parts, drifting level
void effect_defeat_emit_point_drift(Model *model, Unit *unit);
// emit two EFFECT_DEFEAT particles with the given model and mesh on
// follow_part_particles. each follows a part. start the first on part life %
// part_count, falling back to a random part if it has no visible shape. life
// must exceed 10. each particle lasts 1 to 10 steps less
void effect_defeat_emit_shape_pair(Unit *unit, Model *model, short mesh,
                                   unsigned short life);
// emit four defeat particles on follow_part_particles, or three for CHAR_HAMU,
// CHAR_MIST and CHAR_MIMIC. CHAR_HAMU particles start near part 0 and follow no
// part. the others follow the part of their starting shape
void effect_defeat_emit_shapes(Unit *unit, Model *model);
// emit two EFFECT_DEFEAT particles on the unit's shapes, four for CHAR_YOKU or
// one for CHAR_MARUB. use follow_part_particles, then
// meshes_sohei_magic_particles and finally shape_particles as lists fill.
//
// particles rise and grow independently of the part for up to four steps less
// than life. ignoring unit rotation can place them outside the shapes
void effect_defeat_emit_shapes_growing(Unit *unit, Model *model, short life);
// emit eight EFFECT_BLAST_00 particles on meshes_outward_puffs_particles in a
// semicircle around points[24] on the camera side
void effect_defeat_emit_half_ring(Unit *unit);
// fill burst_strips with EFFECT_STRIP_BURST particles rising from the unit
// position. effect_unit must be null
void effect_strip_burst_emit(Particle *particle);
// emit two of EFFECT_BOMB_BURST of model onto meshes_08_particles about the
// unit, drifting out and rising
void effect_bomb_burst_emit_rising(Unit *unit, Model *model);
// emit two as effect_bomb_burst_emit_rising does, thrown out and falling
void effect_bomb_burst_emit_falling(Unit *unit, Model *model);
// what effect_kage_puffs_emit takes in place of a count. any count below 0 acts
// as EFFECT_KAGE_PUFFS_DRAW_IN
#define EFFECT_KAGE_PUFFS_THROW_UP 0
#define EFFECT_KAGE_PUFFS_DRAW_IN (-1)
// only CHAR_KAGE, CHAR_KAGEX, CHAR_S_KAG and CHAR_ARIO emit these puffs on
// meshes_08_particles using the unit model. positive count gives that many slow
// rises. zero throws one puff upward. negative count draws one inward
void effect_kage_puffs_emit(Unit *unit, int count);
// emit up to count pairs of aura particles around part 0 on
// meshes_08_particles. endless pairs oscillate until removed. otherwise each
// pair has a one in seven chance of ending the call before emission. particles
// move outward and fade over 28 to 37 steps. the first particle in this mode
// never appears
void effect_s_dok_aura_emit(Unit *unit, unsigned short endless,
                            unsigned short count);
// emit one of EFFECT_DOKU_AURA of the unit's model onto meshes_08_particles at
// the unit's part 1. it drifts along the part's z axis
void effect_doku_aura_emit(Unit *unit);
// emit four of EFFECT_DA_STAMP onto fade_particles about the unit's up axis, at
// radius from it or up to 0.2 farther. age is the calling effect's, in steps.
// the greater it is, the lower they start
void effect_da_stamp_emit(Unit *unit, unsigned int age, const float *radius);
// emit a burst of EFFECT_ARUMA of other's model onto mesh_growth_particles
// about the unit. variant is EFFECT_ARUMA_BALL_BURST or
// EFFECT_ARUMA_LASER_BURST, with or without EFFECT_ARUMA_S_ARU. any other emits
// nothing. the laser's burst is smaller
void effect_aruma_emit_burst(Unit *unit, Unit *other, short variant);
// emit EFFECT_WEAPON_OVERLAY particles onto effect_weapon_overlay_particles,
// over boxes that the item's kind picks. they live until removed. it emits
// nothing for a unit that is null, hidden or not an item, or for a kind without
// boxes
void effect_weapon_overlay_emit(Unit *unit);
// emit three of EFFECT_SPARK of model onto meshes_08_particles for each of the
// unit's parts. particle needs a life. it emits nothing for a null model, a
// hidden unit, or one whose record is CHARACTERS or more
void effect_spark_emit(Particle *particle, Unit *unit, Model *model);
// emit on meshes_0d_particles from part 2, or part 9 when unit->kind is 0x30.
// no family check. a non-null effect_unit keeps the particle alive until
// removed. the list loses its meshes
void effect_a4_emit(Particle *particle, Unit *unit);
// both emitters require particle->model. store the rocket axes in vars[0],
// vars[1] and vars[2] in z, x, y order

// emit four of EFFECT_ARMY onto the unit's EFFECT_ARMY list, in a line back
// from particle's position along z. they keep its velocity, and scatter along x
// and y. the limit is a load of 0.9
void effect_army_emit_along_vars(Particle *particle, Unit *unit);
// emit a burst of EFFECT_ARMY of other's model onto mesh_growth_particles about
// point, spread in unit's space. its particles belong to other
void effect_army_emit_burst(Unit *unit, Unit *other, const float *point);
// emit one of EFFECT_SWAT onto the unit's EFFECT_BLOOD list at point, moving
// along direction at 0.1. it stands square to the view while the camera is
// level. turn is three angles in radians, added to its own about x, y and z
void effect_swat_emit_turned(Unit *unit, const Vector *point,
                             const Vector *direction, const float *turn);
// emit a burst of EFFECT_SWAT of other's model onto mesh_growth_particles about
// unit. its particles belong to other
void effect_swat_emit_burst(Unit *unit, Unit *other);
// throw four of EFFECT_UFO onto mesh_growth_particles, up and out from point
void effect_ufo_emit_scatter(const Vector *point, Unit *unit, Model *model);
// emit one as effect_ufo_emit_scatter does, still
void effect_ufo_emit_single(const Vector *point, Unit *unit, Model *model);
// emit two of EFFECT_HELI onto the unit's EFFECT_HELI list, at particle's
// position and 1.2 behind it along z. they scatter and drift along x and y
void effect_heli_emit(Particle *particle, Unit *unit);
// emit one of EFFECT_PART_SPURT onto the unit's EFFECT_BLOOD list at position,
// moving at velocity. it is small below a level of 2, and from there its size
// grows with level. nothing reads the trail_count it takes
void effect_part_spurt_emit(const Vector *position, Unit *unit,
                            const Vector *velocity, unsigned short level,
                            short trail_count);
// emit three of EFFECT_ARW03_BLAST of model onto meshes_08_particles about the
// unit, drifting out. scale sizes and spreads them. the limit is a mesh load of
// 0.95
void effect_arw03_blast_emit_drift(Unit *unit, Model *model, float scale);
// emit six as effect_arw03_blast_emit_drift does, thrown out and falling, onto
// mesh_growth_particles
void effect_arw03_blast_emit_scatter(Unit *unit, Model *model, float scale);
// emit a burst on mesh_growth_particles around the unit using model. scale sets
// particle size and spread. no load limit
void effect_arw03_blast_emit_burst(Unit *unit, Model *model, float scale);
// emit drops, spray, a ring and a sound near the last water crossing. the point
// 0.03 below the unit must lie in a volume. the surface offset has the same
// error as effect_splash_emit
void effect_water_entry_emit(Unit *unit);
// emit a burst of EFFECT_TRUCK_SHOT as effect_army_emit_burst does
void effect_truck_shot_emit_burst(Unit *unit, Unit *other, const float *point);
// emit two of EFFECT_BOMB_BURST of the unit's second model onto
// meshes_08_particles above the unit, drifting out and rising. it emits nothing
// for a unit without a second model
void effect_wreck_burst_emit(Unit *unit);
// emit six of EFFECT_DAINA_HIT of model onto mesh_growth_particles about the
// unit, thrown out and falling
void effect_daina_hit_emit_scatter(Unit *unit, Model *model);
// emit eight of EFFECT_DAINA_HIT of model onto mesh_growth_particles about the
// unit's points[2]. two of them stand at (1, 1, 1) in part 0's space instead
void effect_daina_hit_emit_burst(Unit *unit, Model *model);
// emit three pairs of EFFECT_DAINA_HIT of model on each of two of the unit's
// shapes. one of a pair goes onto pinned_particles, and the other onto
// mesh_growth_particles
void effect_daina_hit_emit_shapes(Unit *unit, Model *model);
// emit one distortion at the unit. an uninitialized local supplies both the
// velocity and random spread
void effect_s_dok_emit(Particle *particle, Unit *unit);
// emit a pair of EFFECT_DAINA_PLAYER of model on each of three of the player's
// shapes. one of a pair goes onto pinned_particles, and the other onto
// mesh_growth_particles
void effect_daina_player_emit_shapes(Model *model);
// emit one onto meshes_0d_particles and one onto distortion_particles, for a
// CHAR_S_HOR, CHAR_M_HOR or CHAR_FURAU. a CHAR_DINO emits only the first, and
// any other unit nothing
void effect_breath_emit(Particle *particle, Unit *unit);
// negative life selects effect_blast_00_emit_ring with -life. otherwise pass
// life to effect_blast_00_emit_polar
void effect_blast_00_emit(const Vector *point, Unit *unit, int life);
// emit six EFFECT_BLAST_00 particles swinging out and up from point for life
// steps. use meshes_08_particles or fall back to meshes_sohei_magic_particles
// if full. mesh load limit 0.95
void effect_blast_00_emit_polar(Unit *unit, const Vector *point, short life);
// emit four of EFFECT_BLAST_00 onto meshes_outward_puffs_particles in a ring
// about point, thrown out and rising. they live life steps and up to 9 more
void effect_blast_00_emit_ring(const Vector *point, Unit *unit, int life);
// the effect_bullet_burst_ emitters emit EFFECT_BULLET_BURST of effect's model
// from its unit. they emit nothing unless the unit is an ITEM_BULLT_02,
// ITEM_BULLT_08, ITEM_BULLT_10, ITEM_BULLT_11 or ITEM_M_BLT_10

// emit one or two onto meshes_08_particles. until effect's age is 3 they are
// thrown up, and from then on they drift out
void effect_bullet_burst_emit_scatter(Effect *effect);
// one call in two, emit three onto fade_from_one_particles, tumbling out
void effect_bullet_burst_emit_spun(Effect *effect);
// emit one onto fade_particles, drifting out
void effect_bullet_burst_emit_drift(Effect *effect);
// choose two shapes on unit. emit three pinned particles per shape using the
// model of other. size decreases after part 10, reaches zero at part 25 and
// becomes negative beyond it
void effect_dragn_emit(Unit *unit, Unit *other);

// call once per step. for 240 steps after the player leaves water, emit drops
// from player parts onto default_points. re-entry ends emission. world_paused
// freezes the countdown. PLAY_END_QUIT also suppresses emission
void player_water_exit_emit(void);

#endif
