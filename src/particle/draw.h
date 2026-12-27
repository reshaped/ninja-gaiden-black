// the draws of the lists of particles, one for each ParticleDraw, and the
// render states a particle can draw with
#ifndef PARTICLE_DRAW_H
#define PARTICLE_DRAW_H

#include "math/scalar.h"
#include "particle/particle.h"

// the mesh of a particle with fades_near fades in with its distance from the
// camera. each of these is the square of a distance
extern float particle_fade_near; // nearer than this, it is not drawn
extern float particle_fade_far; // from here on, it is drawn whole

// return the share of its alpha that such a mesh keeps, 0 to 1.
// distance_squared is from the camera
//
// @hack link: inline could replace __forceinline. __forceinline keeps the
// function in line at its two calls in particle_list_queue_meshes
__forceinline float particle_fade_level(float distance_squared)
{
    return level_clamp(1.0F - (particle_fade_far - distance_squared) /
                                  (particle_fade_far - particle_fade_near));
}

// queue active lists except PARTICLE_DRAW_POINTS. call
// particle_list_queue_points separately for each point list
void particle_lists_queue(void);

// a draw for each ParticleDraw. each draws the particles whose visible is 1. it
// returns 0 for an empty list and 1 for any other, unless its comment says
// otherwise. it may leave the current matrix changed

// PARTICLE_DRAW_ANIMATED and PARTICLE_DRAW_MESHES queue the particle mesh
// unless the particle owns nodes. owned nodes each get a mesh, matrix, alpha
// and visibility flag. fades_near compounds the fade with each successive node.
// an empty model node list suppresses drawing
//
// with no owned nodes, sets_states == 1 requires a matching node on the model.
// an out-of-range mesh index removes that particle and stops the entire queue
// pass until the next call
int particle_list_queue_meshes(ParticleList *list);
// PARTICLE_DRAW_QUEUED queues one draw at list->key in list->bucket. draw
// particle meshes without their own nodes. sets_states requires a matching
// model node. return 1
int particle_list_queue_item(ParticleList *list);
// PARTICLE_DRAW_PLACED: draw nothing
int particle_list_place(ParticleList *list);
// PARTICLE_DRAW_POINTS queues one draw using list->texture. each particle needs
// positive life and supplies trail_count points fading back along its velocity.
// last_kind sets the size for the entire list. more than 1024 points in total
// cause a one-point buffer overrun. return 1
int particle_list_queue_points(ParticleList *list);
// PARTICLE_DRAW_TRAILS queues one line per trail of at least two points,
// subject to point set availability. the kind sets the width. most lines use
// RGB from color and fade along the trail and over a positive lifetime.
// EFFECT_STREAKS uses all four bytes of color without fading. EFFECT_PARRY
// needs an effect_unit
int particle_list_queue_trails(ParticleList *list);
// PARTICLE_DRAW_STRIPS groups all trails into a single point set. the first
// particle position sorts the set. the last kind selects width and blend.
// return 0 if point_set_add runs out of sets
//
// use equal lengths of at least two points. a hidden particle or a one-point
// trail can overrun the set. all kinds except EFFECT_TRACER and EFFECT_STREAKS
// need positive life. tracers require unit and parries require effect_unit
int particle_list_queue_strips(ParticleList *list);
// PARTICLE_DRAW_DISTORTION queues camera-facing quads sampling screen buffer 1
// with a wobble offset. only the alpha channel of list->texture masks the
// image. scaling by size.x and again by size gives a half-height of size.x *
// size.y.
//
// queue one list per frame with at most 128 visible particles. another call
// overwrites the previous quads and extra particles overrun the array
int particle_list_queue_distortion(ParticleList *list);

// these two do nothing for a null particle

// set the states that particle draws with: its blend, its blend_op and, where
// tinted is set, COMBINER_FACTOR_2X. the texture factor is then its color, with
// the alpha byte scaled by alpha
void particle_draw_states_set(Particle *particle);
// after the draw, set BLEND_OP_ADD, COMBINER_TEXTURE and an opaque white factor
// in place of what particle_draw_states_set set. the blend mode stays
void particle_draw_states_restore(Particle *particle);

#endif
