// a spray launches particles upward one at a time from random points on a disc.
// particle_step_spray uses the first particle to emit the rest. the level sets
// size, gravity, spin, lifetime and spread
#ifndef PARTICLE_SPRAY_H
#define PARTICLE_SPRAY_H

#include "particle/particle.h"

struct Unit;

// make particle a spray's template, with the values of level. a level outside 0
// to 9 takes the nearer end. point and axis are three floats each. the template
// keeps:
//
// vars[0]       the point, the centre of the disc that the particles start on
// vars[1]       the disc's axis
// vars[3].x     the disc's radius
// vars[3].y, z  the first size and the last
// vars[3].w     the fall
// vars[4].x, y  the first alpha and the last
// vars[4].z     the fastest spin, in degrees a step
// spray_life    the least steps a particle lives
// spray_period  the steps between two particles
// spray_count   how many particles the spray has
// spray_spread  the spread of the throw, in half degrees
void spray_level_set(const float *point, const float *axis, Particle *particle,
                     int level);
// prepare a template copy with model, mesh and spray_number already set. call
// particle_emit next because the particle now owns a model node
//
// launch from a random point on the disc. initial upward speed equals ten steps
// of gravity. tilt randomly within the spread. positive spray numbers add twice
// the spread as extra tilt, in opposite directions for odd and even copies
void spray_particle_start(Particle *particle);
// use from as the spray template for unit. a null list does nothing. otherwise
// the list must supply model and meshes. set particle_step_spray,
// PARTICLE_MESHES_HOLD and zero wind
void spray_emit(Particle *from, Unit *unit, ParticleList *list);
// spray onto the list of the unit's EFFECT_UNIT_IN_WATER record, from just
// below the unit's points[part], at level. it does nothing for a unit without
// that record or its list, or while mesh_draw_count_before is over
// EFFECT_LOAD_LIMIT of MESH_DRAWS
void unit_spray_emit(Unit *unit, int part, int level);

#endif
