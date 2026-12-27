// the emitter of the particle slots, which effect/record.h keeps

#include "effect/record.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/vector.h"
#include "particle/particle.h"
#include "render/color.h"

void particle_slot_emit(ParticleSlot *slot, const float *position,
                        const float *velocity, int phase, float scale)
{
    Vector spread = {0.0F};
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.4F;
    // @hack redundant: alpha and color set as particle_reset leaves them
    particle.alpha = 1.0F;
    particle.trail_count = 0;
    particle.color = OPAQUE_WHITE;
    particle.model = slot->key.model;
    particle.meshes = 0;
    particle.kind = 0;
    particle.faces_camera = 1;
    floats3_copy(&particle.position.x, position);
    floats3_copy(&particle.velocity.x, velocity);
    particle.angles.z = random_fraction() * TURN_RADIANS;
    particle.spin.z = (random_fraction() - 0.5F) * PARTICLE_SLOT_SPIN_SPAN;
    particle.first_mesh = slot->key.first_mesh;
    particle.second_mesh = slot->key.second_mesh;
    particle.last_mesh = slot->key.last_mesh;
    // particles inherit vars from their emitter. those emitted by a source
    // start at size vars[0]. multiply the parent velocity by vars[1] per axis
    // for the initial velocity. all non-source particles grow by vars[2] per
    // step
    if (phase == PARTICLE_SLOT_SOURCE) {
        particle.life = 90;
        particle.mesh = slot->key.source_mesh;
        float size = (random_fraction() + 3.0F) * scale;
        particle.size.x = particle.size.y = particle.size.z = size;
        particle.phase = PARTICLE_SLOT_SOURCE;
        // @hack spelling: set vars[1] before vars[0], reversing their
        // index order
        vector_set(&particle.vars[1], 0.0F, 0.0F, 0.0F, 1.0F);
        vector_set(&particle.vars[0], scale * 2.0F, scale * 2.0F, scale * 2.0F,
                   1.0F);
        vector_set(&particle.vars[2], scale * 0.15F, scale * 0.15F,
                   scale * 0.15F, 0.0F);
    } else {
        if (phase == PARTICLE_SLOT_FIRST) {
            particle.phase = PARTICLE_SLOT_FIRST;
        } else if (phase == PARTICLE_SLOT_SECOND) {
            particle.phase = PARTICLE_SLOT_SECOND;
        } else {
            particle_emit(slot->list, &particle, &spread.x);
            return;
        }
        // @hack spelling: set x, y and z of vars[0] before setting vars[1],
        // then set vars[0].w. one vector_set could set all four components
        // of vars[0]
        particle.vars[0].x = particle.vars[0].y = particle.vars[0].z = scale;
        vector_set_xyz(&particle.size, scale, scale, scale);
        particle.life = 16;
        particle.mesh = slot->key.second_mesh;
        vector_set(&particle.vars[1], 1.0F, 1.0F, 1.0F, 1.0F);
        particle.vars[0].w = 1.0F;
        particle.vars[2].x = particle.vars[2].y = particle.vars[2].z =
            scale * 0.15F;
        particle.vars[2].w = 0.0F;
    }
    particle_emit(slot->list, &particle, &spread.x);
}
