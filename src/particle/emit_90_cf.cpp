// the emitters of EFFECT_KAGE_PUFFS, EFFECT_S_DOK_AURA, EFFECT_DOKU_AURA and
// EFFECT_S_DOK. EFFECT_DOKU emits through effect_doku_aura_emit

#include <stdlib.h>
#include "file/loaded.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the run of meshes that a CHAR_KAGE's puffs take in STG_CAVE_02
EffectMeshes effect_kage_puffs_meshes = {
#include "particle/emit_90_cf/effect_kage_puffs_meshes.inc"
};

#define EFFECT_KAGE_PUFFS_LIFE 31
// the span of a spin about z, in radians a step
#define EFFECT_KAGE_PUFFS_SPIN_SPAN (HALF_TURN_RADIANS / 80)

// each particle keeps its offset from the unit's position in velocity_scale.
// the unit's up axis is the second row of its matrix
void effect_kage_puffs_emit(Unit *unit, int count)
{
    Particle particle;
    particle_reset(&particle);
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    particle.life = EFFECT_KAGE_PUFFS_LIFE;
    // @hack redundant: color and velocity set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = -0.001F;
    particle.alpha = 0.0F;
    Vector point;
    floats3_copy(&point.x, unit->position);
    particle.model = unit->model;
    particle.meshes = 0;
    particle.kind = EFFECT_KAGE_PUFFS;
    particle.faces_camera = 1;
    particle.unit = unit;
    float radius = 0.15F;
    float size = random_fraction() * 0.18F + 0.36F;
    float single_size = random_fraction() * 0.24F + 0.48F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_copy3(&particle.velocity, &vector_zero);
    particle.sets_states = 1;
    particle.blend = BLEND_MODE_ALPHA;
    switch (unit->kind) {
    case CHAR_KAGE:
        particle.mesh = 0x1e;
        break;
    case CHAR_KAGEX:
        particle.mesh = 0x14;
        break;
    case CHAR_S_KAG:
        particle.mesh = 0x1a;
        break;
    case CHAR_ARIO:
        particle.mesh = 0x2b;
        break;
    default:
        return;
    }
    if (unit->kind == CHAR_KAGE && unit->stage == STG_CAVE_02) {
        radius = 0.2F;
        particle.meshes = &effect_kage_puffs_meshes;
        particle.sets_states = 0;
        particle.mesh = 0x45;
        particle.blend = PARTICLE_BLEND_KEEP;
        size = random_fraction() * 1.35F + 2.7F;
        single_size = random_fraction() * 1.8F + 3.6F;
        vector_set(&particle.size, size, size, size, 0.0F);
    }
    if (count > 0) {
        // @hack redundant: a mention of velocity_scale.x that reads nothing
        (void)particle.velocity_scale.x;
        for (int i = 0; i < count; i++) {
            Vector offset;
            vector_copy3(&particle.position, &point);
            vector_random_circle(
                &offset, (const Vector *)&unit->matrices[0]._21, radius);
            vector_scale(&offset, &offset, random_fraction());
            vector_add(&particle.position, &particle.position, &offset);
            vector_copy3(&particle.velocity_scale, &offset);
            float length = (RANDOM_FRACTION() * 0.1F) + 0.05F;
            vector_set_length(&offset, (const Vector *)&unit->matrices[0]._21,
                              length);
            vector_add(&particle.position, &particle.position, &offset);
            vector_add(&particle.velocity_scale, &particle.velocity_scale,
                       &offset);
            vector_scale(&particle.velocity, &offset, 0.01F);
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    if (count == EFFECT_KAGE_PUFFS_THROW_UP) {
        particle.fall = 0.06F;
        // @hack redundant: here and in the last arm, the code sets life to the
        // value it already holds
        particle.life = EFFECT_KAGE_PUFFS_LIFE;
        Vector offset;
        vector_copy3(&particle.position, &point);
        vector_random_circle(&offset, (const Vector *)&unit->matrices[0]._21,
                             radius);
        vector_scale(&offset, &offset, random_fraction());
        vector_add(&particle.position, &particle.position, &offset);
        vector_copy3(&particle.velocity_scale, &offset);
        float length = (RANDOM_FRACTION() * 0.1F) - 0.1F;
        vector_set_length(&offset, (const Vector *)&unit->matrices[0]._21,
                          length);
        vector_add(&particle.position, &particle.position, &offset);
        vector_add(&particle.velocity_scale, &particle.velocity_scale, &offset);
        vector_set(&particle.velocity, 0.0F, 0.025F, 0.0F, 1.0F);
        vector_set(&spread, 1.0F, 0.7F, 1.0F, 1.0F);
        vector_set(&particle.size, single_size, single_size, single_size, 0.0F);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            (random_fraction() - 0.5F) * EFFECT_KAGE_PUFFS_SPIN_SPAN;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    } else if (count < 0) {
        particle.fall = 0.0F;
        vector_copy3(&particle.position, &point);
        particle.life = EFFECT_KAGE_PUFFS_LIFE;
        Vector start;
        vector_random_circle(&start, (const Vector *)&unit->matrices[0]._21,
                             radius * 3.0F);
        vector_add(&particle.position, &particle.position, &start);
        vector_copy3(&particle.velocity_scale, &start);
        vector_copy3(&particle.velocity, &start);
        float length = (RANDOM_FRACTION() * 0.1F) + 0.3F;
        vector_set_length(&start, (const Vector *)&unit->matrices[0]._21,
                          length);
        vector_add(&particle.position, &particle.position, &start);
        vector_add(&particle.velocity_scale, &particle.velocity_scale, &start);
        vector_add(&particle.velocity, &particle.velocity, &start);
        // velocity takes the offset back to 0 over the particle's life
        vector_scale(&particle.velocity, &particle.velocity,
                     -1.0F / particle.life);
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
        vector_set(&particle.size, single_size, single_size, single_size, 0.0F);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            (random_fraction() - 0.5F) * EFFECT_KAGE_PUFFS_SPIN_SPAN;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

// the span of a spin about z, in radians a step
#define EFFECT_S_DOK_AURA_SPIN_SPAN (HALF_TURN_RADIANS / 20)
// the least rate the first of an endless pair swings at, in radians a step
#define EFFECT_S_DOK_AURA_SWING_LEAST (HALF_TURN_RADIANS / 80)
// the span of the rates above EFFECT_S_DOK_AURA_SWING_LEAST
#define EFFECT_S_DOK_AURA_SWING_SPAN (HALF_TURN_RADIANS / 160)
// the least steps one lives where endless is not set
#define EFFECT_S_DOK_AURA_LIFE_LEAST 28

void effect_s_dok_aura_emit(Unit *unit, unsigned short endless,
                            unsigned short count)
{
    Particle particle;
    particle_reset(&particle);
    particle.model = unit->model;
    // @hack redundant: color here, and tied_to_unit and velocity below,
    // stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.0F;
    particle.meshes = 0;
    particle.kind = EFFECT_S_DOK_AURA;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.unit = unit;
    particle.tied_to_unit = 1;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector centre;
    vector_copy3(&centre, (const Vector *)&matrix_current._41);
    // @hack redundant: matrix copies matrix_current, and reading matrix_current
    // itself needs no copy
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    Vector up;
    vector_normalize(&up, (const Vector *)&matrix._21);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_copy3(&particle.velocity, &vector_zero);
    // @hack redundant: node_count set to endless. the particle holds no node,
    // so nothing reads the count
    particle.node_count = endless;
    // @hack redundant: a life without endless, which the loop's store
    // replaces before each emit
    particle.life =
        endless ? PARTICLE_LIFE_UNTIL_REMOVED : EFFECT_S_DOK_AURA_LIFE_LEAST;
    for (int i = 0; i < count; i++) {
        particle.mesh = rand() % 3 + 3;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float spin = (random_fraction() - 0.5F) * EFFECT_S_DOK_AURA_SPIN_SPAN;
        particle.spin.z = spin;
        float height;
        float alpha;
        if (!endless) {
            particle.life = rand() % 10 + EFFECT_S_DOK_AURA_LIFE_LEAST;
            height = (random_fraction() - 0.5F) * 2.1F;
            float magnitude = ABS(height);
            float fade = 1.0F - magnitude * 1.6666666F;
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
            height -= 0.25F;
            alpha = fade * 0.5F;
        } else {
            height = random_fraction() - 0.5F;
            float magnitude = ABS(height);
            alpha = 1.0F - magnitude * 1.25F;
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
            height += 0.5F;
        }
        float radius;
        if (height > 0.9F) {
            radius = 0.25F;
        } else if (height > 0.2F) {
            radius = 0.7F;
        } else if (height > -0.4F) {
            radius = 0.6F;
        } else if (height > -1.0F) {
            radius = 0.5F;
        } else {
            // @bug logic: without endless, height runs evenly from -1.3 to
            // 0.8, and is -1 or less for one pair in seven. neither that pair
            // nor any after it is emitted
            return;
        }
        Vector lift;
        vector_scale(&lift, &axis_y, height);
        // @bug logic: ring already uses the world y axis of part 0.
        // transforming it as a local point applies the part rotation twice and
        // tilts the ring away from its axis
        Vector ring;
        vector_random_circle(&ring, &up, radius);
        Vector around;
        vector_scale(&around, &ring, random_fraction());
        Vector base;
        vector_add(&base, &lift, &centre);
        vector_add(&particle.position, &around, &base);
        // velocity_scale is a place in part 0's space. particle_step sets an
        // endless particle there at each step
        vector_add(&particle.velocity_scale, &around, &lift);
        if (endless) {
            vector_scale(&particle.velocity, &ring, -1.0F);
            particle.swing_rate =
                random_fraction() * EFFECT_S_DOK_AURA_SWING_SPAN +
                EFFECT_S_DOK_AURA_SWING_LEAST;
        } else {
            vector_scale(&particle.velocity, &ring,
                         random_fraction() * 0.01F + 0.02F);
            // @hack redundant: the current matrix made again as it stands
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_current_transform_point(&particle.position.x,
                                           &particle.velocity_scale.x);
        }
        float size = random_fraction() + 0.5F;
        if (particle.mesh == 5) {
            size *= 0.7F;
        }
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(meshes_08_particles, &particle, &spread.x);
        // @bug logic: the first particle inherits the previous pair's
        // peak_alpha, so the very first stays invisible. in endless mode
        // peak_alpha overlaps swing_rate. the second particle then swings at
        // 0.375 to 1 radians per step versus 0.039 to 0.059 for the first
        particle.peak_alpha = alpha;
        particle.mesh = 6;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        // @hack redundant: spin.z stored again from spin, which it holds
        particle.spin.z = spin;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_doku_aura_emit(Unit *unit)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.09F, 0.06F, 0.0F);
    Particle particle;
    particle_reset(&particle);
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->step = particle_step;
    // @hack redundant: color here, and velocity and sets_states below, stored
    // as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = -0.0001F;
    particle.model = unit->model;
    particle.meshes = 0;
    particle.kind = EFFECT_DOKU_AURA;
    particle.faces_camera = 1;
    particle.fades_near = 0;
    particle.alpha = 0.0F;
    particle.unit = unit;
    particle.life = rand() % 10 + 15;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + 1]);
    // @hack redundant: use a copy of matrix_current in place of the
    // matrix itself
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    Vector point;
    matrix_current_transform_point(&point.x, &offset.x);
    Vector axis;
    vector_copy3(&axis, (const Vector *)&matrix._31);
    float size = (random_fraction() * 0.05F + 0.088F) * 2.0F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_copy3(&particle.velocity, &vector_zero);
    particle.sets_states = 0;
    particle.mesh = 63;
    for (int i = 0; i < 1; i++) {
        vector_copy3(&particle.position, &point);
        vector_scale(&particle.velocity, &axis, 0.01F);
    }
    particle.angles.y = HALF_TURN_RADIANS;
    particle.angles.z = random_fraction() * TURN_RADIANS;
    particle_emit(meshes_08_particles, &particle, &spread.x);
}

void effect_s_dok_emit(Particle *particle, Unit *unit)
{
    Vector ahead;
    vector_set(&ahead, 0.0F, 0.0F, -1.0F, 1.0F);
    // @hack redundant: a load that matrix_load_at overwrites whole
    matrix_load_base();
    matrix_load_at(&unit->matrices[0], unit->position);
    // @hack redundant: use a copy of matrix_current in place of the
    // matrix itself
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    floats3_copy(&particle->position.x, unit->position);
    floats4_transform(&ahead.x, &ahead.x, &matrix);
    // @bug uninitialized: ahead goes unused. velocity starts with stack data
    // scaled by 0.04. spread is eight times that velocity
#ifdef NGB_ARM64
    // what the xbox stack holds here is unknown. a clang build makes these
    // numbers NaN, which no draw takes, so choose a trail that stays in place
    Vector velocity = {0.0F, 0.0F, 0.0F, 0.0F};
#else
    Vector velocity;
#endif
    vector_scale(&velocity, &velocity, 0.04F);
    vector_copy3(&particle->velocity, &velocity);
    particle->faces_camera = 1;
    distortion_particles->wind = 0.0F;
    Vector spread;
    vector_scale(&spread, &velocity, 8.0F);
    particle->fall = -0.0001F;
    vector_set_xyz(&particle->velocity_scale, 0.98F, 0.98F, 0.98F);
    particle->wobble_factor = 0.01F;
    particle->life = 15;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->model = (Model *)loaded_files[LOADED_MODEL].data;
    particle->meshes = 0;
    particle->buffered = 1;
    particle->spin.z = 0.0F;
    vector_set(&particle->size, 0.6F, 0.6F, 0.6F, 1.0F);
    particle_emit(distortion_particles, particle, &spread.x);
}
