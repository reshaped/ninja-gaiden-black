// particle_list_step moves and ages particles before invoking these callbacks.
// the first update sees age 1.
//
// alpha is separate from the colour alpha, the high byte of color scaled to 0
// through 1. drag multiplies velocity by velocity_scale. size.w holds the base
// size.
//
// steps that use age / life require nonzero life. a negative life runs progress
// backwards without expiring.
//
// most collision probes run on odd frames only. particle_step_trail probes
// every step. positive bounce sets the fraction of speed retained on impact
#ifndef PARTICLE_STEP_H
#define PARTICLE_STEP_H

#include "math/float_word.h"
#include "particle/particle.h"

// return age / life. positive lifetimes progress toward 1, negative lifetimes
// decrease from 0. life must be nonzero
inline float particle_progress(Particle *particle)
{
    return particle->age * (1.0F / particle->life);
}

// set the colour's alpha, from 0 to 1
inline void particle_set_color_alpha(Particle *particle, float alpha)
{
    particle->color_bytes.alpha = 0;
    particle->color |= (unsigned char)FLOAT_WORD((alpha * 255.0F)) << 24;
}

// return the colour's alpha, from 0 to 1
inline float particle_color_alpha(Particle *particle)
{
    float alpha = particle->color_bytes.alpha * (1.0F / 255.0F);
    return alpha;
}

// most lists use this callback. fade from the colour alpha to zero and bounce
// on impact. individual kinds can override the fade, motion, growth or
// animation.
//
// remove EFFECT_WATER_DROPS in water and held EFFECT_MARUB particles when their
// unit is free. keep EFFECT_KAGE_PUFFS only on CHAR_KAGE, CHAR_KAGEX,
// CHAR_S_KAG or CHAR_ARIO.
//
// a unit is required for EFFECT_KAGE_PUFFS, EFFECT_S_DOK_AURA,
// EFFECT_WEAPON_OVERLAY, EFFECT_MARUB_HELD, PARTICLE_FIRE_NINPO_RING and
// EFFECT_SPARK with mesh outside 0x1f to 0x4b. EFFECT_80_FLAKES,
// EFFECT_DEFEAT_MESH_RUNS and EFFECT_DEFEAT_FLAKES also require a unit and
// positive mesh_steps
void particle_step(ParticleList *list, Particle *particle);
// particle_step, and then set angles' x to a quarter turn less the camera's
// tilt, and angles' y to the camera's turn
void particle_step_facing_view(ParticleList *list, Particle *particle);

// alpha falls from the colour's alpha to 0 over the life. EFFECT_DA_RAIL
// shrinks from its base size to 0, EFFECT_BULLET_BURST grows, and
// EFFECT_FU_SYURI goes round meshes 0x29 to 0x32
void particle_step_fade(ParticleList *list, Particle *particle);
// fade from the colour alpha to zero and retain 92 percent of velocity per
// step. EFFECT_PART_SPURT stays opaque and faces the camera with its y axis
// along velocity
//
// colliding particles disappear in water. on impact they leave a decal and
// disappear, ignoring mesh kinds 7 to 12
//
// EFFECT_DEFEAT probes up to 0.5 below the particle and leaves one decal
// without disappearing. passing mesh 0x20 removes the particle. in water with
// collides set, a second removal can write through null
//
// defeat and collision require a unit. decals keep the unit marked in
// unit_used_by_effects
void particle_step_decal_at_hit(ParticleList *list, Particle *particle);
// fade the colour alpha from 1 to 0, grow from 0.5 to 1.5 and apply drag.
// EFFECT_S_DOK, EFFECT_DOKU and EFFECT_SUMAU grow by a fixed amount each step
// and slow and fade near expiry. only variant 0 survives for the first two
void particle_step_grow_damped(ParticleList *list, Particle *particle);
// fade both alpha values from 1 to 0 and increase the base size by 0.7. each
// speed band lasts life / 10 steps rounded down. extra drag starts in band
// four. life must be at least 10. any remainder can apply an invalid velocity
// multiplier in the final steps
//
// tank, ground burst and ground impact have separate fade and growth rules.
// chain jets need a unit. front jets set their own gravity
void particle_step_slow_banded(ParticleList *list, Particle *particle);
// fade both alpha values from 1 to 0 and grow from 0.5 to 2. cycle through the
// required mesh list every three steps per mesh. EFFECT_BREATH applies drag and
// needs a unit. its kind sets brightness and size
void particle_step_grow_loop(ParticleList *list, Particle *particle);
// fade both alpha values from 1 to 0, grow from 2.3 to 6.6 and apply drag.
// cycle through at least five meshes. each quarter of the sequence adds one
// step to the animation period
void particle_step_grow_slowing_meshes(ParticleList *list, Particle *particle);
// alpha and the colour's alpha fall from 0.7 to 0 over the life, and the size
// grows from 3.5 to 8.5 times the base size. the particle drags, and its fall
// grows. its mesh is the eighth of list's meshes, which must not be null
void particle_step_grow_falling(ParticleList *list, Particle *particle);
// alpha and the colour's alpha fall from 0.25 to 0 over the first quarter of
// the life, rise to 0.5 at half, and fall to 0. the fall grows, and the size
// grows from 7 to 12 times the base size, but drops back at a quarter and at
// half
void particle_step_pulse_grow(ParticleList *list, Particle *particle);
// alpha falls from 0.6 to 0 over the life, the size moves from 1.5 to the base
// size, and the particle drags
void particle_step_grow_to_base(ParticleList *list, Particle *particle);
// alpha and the colour's alpha fall from 1 to 0 over the life, and the size
// grows from 2 to 3.5
void particle_step_grow_fade(ParticleList *list, Particle *particle);
// alpha stays near 1 until the last few steps, then falls to 0.5. bounces play
// a sound. fast rebounds randomise direction and spin. effects_frame_slow
// disables bouncing
void particle_step_bounce_sound(ParticleList *list, Particle *particle);
// fade from the colour alpha to zero. shift each trail point back one slot and
// put position in trail[0]. keep trail_count below PARTICLE_TRAIL_POINTS
// because the shift writes one slot past the active points.
//
// EFFECT_BLADE_SPARKS is held to a speed of 0.2. EFFECT_FIRE_NINPO stays at the
// player's part 11. EFFECT_TRACER needs an item for its unit. item kind
// controls removal and whether to start EFFECT_BULLET_BURST.
//
// effect_unit turns a streak into a repeating emitter. age advances twice per
// step, so only odd periods work and positive lifetimes are halved. ordinary
// streaks end at their travel limit
//
// kaen ball streaks need a unit. they and EFFECT_FIRE_NINPO change the current
// matrix
void particle_step_trail(ParticleList *list, Particle *particle);
// orbit velocity_scale.xyz in a plane perpendicular to velocity. velocity moves
// the centre and drops by 5 percent when speed exceeds 0.25. increase the
// radius (velocity_scale.w) and orbit_angle at random. grow by 6 percent per
// step and fade from the colour alpha to zero.
//
// a lease other than -1 requires a unit. the light follows that unit and dims
// to half brightness near expiry
void particle_step_orbit_lit(ParticleList *list, Particle *particle);
// pin the particle at velocity_scale in the local space of pinned_part. a unit
// is required. normally fade from the colour alpha to zero. EFFECT_DRAGN,
// EFFECT_DAINA_HIT and EFFECT_DAINA_PLAYER instead flicker below the unit alpha
// and cycle through three meshes
void particle_step_pinned(ParticleList *list, Particle *particle);
// fade broken pieces and their node fade_level from the colour alpha to zero.
// negative life keeps alpha at 1
//
// collides == 1 requires a unit. without a blood list, pieces pass through
// surfaces. otherwise the list needs meshes. pieces shed particles onto the
// list, rebound up to bounces times and stop on the next impact. only objects
// receive decals
//
// pieces last 30 steps after stopping or falling 5 below their unit
void particle_step_bounce_decal(ParticleList *list, Particle *particle);
// alpha and the colour's alpha fall from peak_alpha to 0 over the life, and the
// particle drags
void particle_step_fade_from_peak(ParticleList *list, Particle *particle);
// alpha falls from the colour's to 0 over the life, and the particle drags
void particle_step_fade_drag(ParticleList *list, Particle *particle);
// alpha and the colour's alpha fall to 0 long before the end of the life. the
// colour is a grey that swings between 255 and 64. the particle jitters, and
// drags until its age is 30
void particle_step_flicker(ParticleList *list, Particle *particle);
// fade from 1 to (1 - particle_color_alpha(particle)). defeat particles hold at
// 1 until age 12. bullet bursts slow down and fade to zero
void particle_step_fade_from_one(ParticleList *list, Particle *particle);
// fade from the colour alpha to zero and apply drag. some meshes also grow,
// flicker or spin more slowly.
//
// on EFFECT_DAINA_PINNED_MESH, EFFECT_DAINA_HIT and EFFECT_DAINA_PLAYER use
// velocity_scale as an offset in pinned_part space and require a unit.
// EFFECT_ARUMA needs a variant accepted by effect_aruma_emit_burst
void particle_step_mesh_growth(ParticleList *list, Particle *particle);
// fade in over follow_fade_in steps and out over follow_fade_out. halve alpha
// for the player. interpolate size from vars[0] to vars[1] and slow z spin
//
// while part differs from -1, use velocity_scale in part space plus vars[4].
// add velocity to vars[4] each step. a null or fresh unit clears part to -1
void particle_step_follow_part(ParticleList *list, Particle *particle);
// remove particles with a missing model, no model nodes or a free or fresh
// unit. fade from the colour alpha to zero. mesh 5 shrinks.
//
// mesh 6 grows and delays its fade by 12 steps. once per play_steps value, the
// first mesh 6 particle advances the node's texture animations and queues it
// with subtractive blending
void particle_step_animated_model(ParticleList *list, Particle *particle);
// alpha rises from 0 toward 1 over the first tenth of the life, then falls from
// the colour's alpha to 0. the size grows by 0.02 a step
void particle_step_fade_in_out(ParticleList *list, Particle *particle);
// the values of wave_way. particle_step_wave does nothing for any other
#define PARTICLE_WAVE_DRAGGED 0
#define PARTICLE_WAVE_UNDRAGGED 1
// fade from 1 to 0. x and y sizes oscillate by up to vars[0].x and vars[0].y
// per step. swing angles in radians are four times vars[1].x and vars[1].z
// respectively. add vars[2].x and vars[2].z to the stored quarter angles each
// step
void particle_step_wave(ParticleList *list, Particle *particle);
// spray_emit installs this callback. interpolate size and alpha between the
// level's endpoints. the first particle spawns the copies. life must be at
// least 10. a remainder after division by 10 can leave the velocity multiplier
// uninitialised near expiry
void particle_step_spray(ParticleList *list, Particle *particle);
// fade to zero from the colour alpha, except EFFECT_HELI_ROCKET_FLIGHT starts
// at 0.8. both it and EFFECT_ARMY_ROCKET_FLIGHT grow and switch to
// source->grown_mesh at source_mesh_age. both require source. at
// fast_growth_age they grow faster and slow down
void particle_step_grow_phased(ParticleList *list, Particle *particle);
// alpha falls from 0.6 to 0 over the life. kinds 0x2f and 0x32 grow from 0 to
// 1, and kinds 0xa4 and EFFECT_BREATH drag. it does nothing for other kinds
void particle_step_fade_partial(ParticleList *list, Particle *particle);

// EFFECT_REVIVE fades in over 30 steps, then fades out quickly at first.
//
// follow velocity_scale in part space. the initial offset vars[4] closes to
// zero over those 30 steps. a null or fresh unit clears part to -1.
//
// mesh 0x9a faces the camera with y along vars[4]. without a part its angles
// come from uninitialised data
void particle_follow_part_fading(Particle *particle);

#endif
