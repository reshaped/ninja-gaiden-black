// the lists of particles: how one is taken and given back, how its particles
// are added, stepped and removed, and the lists that the emitters share
#ifndef PARTICLE_LIST_H
#define PARTICLE_LIST_H

#include "particle/particle.h"

struct EffectMeshes;
struct Model;
struct Unit;

extern ParticleList particle_lists[PARTICLE_LISTS];

// shared lists grouped by their initial draw function. comments name the update
// function and any mesh source.
//
// emitters can change draw, step, meshes, wind, meshes_end and last_index_limit
// for the entire list. set any fields you depend on before emitting

// PARTICLE_DRAW_ANIMATED

// particle_step, kind 0x08. the list's last_index_limit is 0x100
extern ParticleList *meshes_08_particles;
// particle_step, kind 0x08
extern ParticleList *shape_particles;
// particle_step, kind 0x08
extern ParticleList *effect_weapon_overlay_particles;
// particle_step, EFFECT_SOHEI_MAGIC
extern ParticleList *meshes_sohei_magic_particles;
// particle_step, EFFECT_SPLASH
extern ParticleList *meshes_splash_particles;
// particle_step, EFFECT_SMALL_SPLASH
extern ParticleList *meshes_small_splash_particles;
// particle_step_fade, EFFECT_BLADE_SPARKS
extern ParticleList *fade_particles;
// particle_step_fade_drag, EFFECT_RISING_PUFFS
extern ParticleList *fade_drag_particles;
// particle_step_grow_fade, EFFECT_WATER_RING
extern ParticleList *grow_fade_particles;
// particle_step_grow_damped, kind 0x0d
extern ParticleList *meshes_0d_particles;
// particle_step_grow_falling, EFFECT_OUTWARD_PUFFS
extern ParticleList *meshes_outward_puffs_particles;
// particle_step_slow_banded, kind 0x2e
extern ParticleList *slow_banded_particles;
// particle_step_pinned, EFFECT_BODY_PUFFS. the list's meshes_end is
// PARTICLE_MESHES_REMOVE
extern ParticleList *pinned_particles;

// PARTICLE_DRAW_MESHES

// particle_step_fade_from_one, EFFECT_OUTWARD_PUFFS
extern ParticleList *fade_from_one_particles;
// particle_step_follow_part, EFFECT_DEFEAT
extern ParticleList *follow_part_particles;
extern ParticleList *mesh_growth_particles; // particle_step_mesh_growth
extern ParticleList *bounce_decal_particles; // particle_step_bounce_decal
extern ParticleList *wave_particles; // particle_step_wave
// particle_step_animated_model
extern ParticleList *animated_model_particles;

// PARTICLE_DRAW_POINTS

extern ParticleList *default_points; // particle_step
extern ParticleList *meshes_31_points; // particle_step, kind 0x31
extern ParticleList *trail_points; // particle_step_trail
extern ParticleList *flicker_points; // particle_step_flicker

// PARTICLE_DRAW_TRAILS

extern ParticleList *trail_particles; // particle_step_trail

// PARTICLE_DRAW_STRIPS, each with particle_step_trail

extern ParticleList *burst_strips;
extern ParticleList *weapon_spark_strips;
extern ParticleList *effect_tracer_strips;

// PARTICLE_DRAW_DISTORTION

extern ParticleList *distortion_particles; // particle_step_fade_partial

// step every list in use
void particle_lists_step(void);
// take a free list, and give it its model, draw, step and meshes. the rest of
// it is 0 or null, except where ParticleList gives another value. it returns
// null when no list is free. give it back with particle_list_free
ParticleList *particle_list_take(Model *model, short draw, ParticleStep *step,
                                 EffectMeshes *meshes);
// return the list and particles to their pools. call particle_list_clear first
// to remove any owned nodes from their models
void particle_list_release(ParticleList *list);
// take the shared lists above. their model is loaded_files' LOADED_MODEL, which
// must be loaded. release every list first: a second call takes new lists, and
// the old ones stay taken
void effect_lists_take(void);

// append a pooled particle. return null for a missing or full list or an empty
// pool. only used, number, links and nodes are initialised. the other fields
// retain their previous values
Particle *particle_list_add(ParticleList *list);
// remove a member of list, free its nodes if holds_nodes is set and return it
// to the pool. always clears next, so save that pointer before removing a
// particle during traversal. return 1
int particle_list_remove(ParticleList *list, Particle *particle);
// remove every particle of list
void particle_list_clear(ParticleList *list);
// clear list and give it back. it does nothing for a null list
inline void particle_list_free(ParticleList *list)
{
    // @hack redundant: the test of list, which every caller has made already
    if (list) {
        particle_list_clear(list);
        particle_list_release(list);
        // @hack redundant: used set to 0, as particle_list_release has done
        list->used = 0;
    }
}
// clear every list. those in use stay so
void particle_lists_clear(void);
// unit is required. on every list, skip particles whose own unit is null.
// remove the others if tied to unit, attached through effect_unit or using the
// unit model
void particle_lists_remove_unit(Unit *unit);

// each function below returns 0 for an empty list, and 1 otherwise

// remove the particles of list whose effect_unit is unit
int particle_list_remove_effect_unit(ParticleList *list, Unit *unit);
// reset age to zero and set life for all particles of kind. use nonzero life
// because the updates divide by it
int particle_list_set_kind_life(ParticleList *list, unsigned char kind,
                                unsigned short life);
// the same for the particles of kind whose unit is unit
int particle_list_set_unit_kind_life(ParticleList *list, unsigned char kind,
                                     Unit *unit, unsigned short life);
// move, rotate and age each particle, advancing the mesh for animated draws.
// run the list step, emit any due effect on effect_unit and apply gravity
//
// remove expired particles. only trails and strips can survive without a model.
// skip the alpha test for EFFECT_DEFEAT. for items test the carrier or, failing
// that, the first owner. remove particles below FADED_ALPHA unless the camera
// caused the fade or the character is still outside defeat. mark surviving
// units in unit_used_by_effects
int particle_list_step(ParticleList *list);

#endif
