// the emitters of EFFECT_ARROW_STREAK, EFFECT_SOHEI_MAGIC, EFFECT_STRIP_BURST,
// EFFECT_FURAU_ICE and EFFECT_MARUB

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/matrix.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

static void vector_random_direction(Vector *to)
{
    float turn = random_fraction();
    turn *= TURN_RADIANS;
    float climb = random_fraction();
    climb *= TURN_RADIANS;
    float turn_cosine = cos(turn);
    float turn_sine = sin(turn);
    float climb_cosine = cos(climb);
    float climb_sine = sin(climb);
    to->x = turn_cosine * climb_cosine;
    to->y = climb_sine;
    to->z = turn_sine * climb_cosine;
    to->w = 1.0F;
}

// minimum advance per step in radians for the stored quarter angles. both
// swings advance in the same direction, at one to two times this rate
#define WAVE_ADVANCE_LEAST 0.041887905F

void effect_arrow_streak_emit(Particle *particle)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    particle->kind = EFFECT_SARW_BUBBLE;
    particle->fades_near = 0;
    // @hack redundant: spread cleared, which each way sets before it is read
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    particle->color = color_pack(effect_colors[3]);
    particle->model = particle->unit->model;
    particle->meshes = 0;
    particle->faces_camera = 1;
    switch (particle->wave_way) {
    case PARTICLE_WAVE_DRAGGED:
        vector_set(&spread, 0.2F, 0.2F, 0.2F, 0.0F);
        for (int i = 0; i < particle->trail_count; i++) {
            float a = random_fraction();
            float b = random_fraction();
            float size;
            float fall;
            // @bug logic: random_fraction is below 1, so the second test always
            // holds, and the third arm, mesh 5, is never taken
            if (a < 0.9F) {
                size = b * 0.75F + 0.5F;
                fall = -0.04F;
                particle->mesh = 3;
            } else if (a < 1.0F) {
                particle->mesh = 4;
                float r = random_fraction();
                size = r * r * 0.9F + 0.1F;
                fall = -0.06F;
            } else {
                particle->mesh = 5;
                size = (random_fraction() + 1.0F) * 0.5F;
                fall = -0.08F;
            }
            particle->size.x = size;
            particle->size.y = size;
            particle->vars[0].x = 0.0232F;
            particle->vars[0].y = 0.0232F;
            particle->vars[0].z = 0.0F;
            particle->fall = fall;
            particle->vars[0].w = 0.0001F;
            particle->vars[1].x = random_fraction() * TURN_RADIANS;
            particle->vars[1].z = random_fraction() * TURN_RADIANS;
            if (rand() & 1) {
                particle->vars[2].x = (a + 1.0F) * WAVE_ADVANCE_LEAST;
                particle->vars[2].z = (b + 1.0F) * WAVE_ADVANCE_LEAST;
            } else {
                particle->vars[2].x = -((a + 1.0F) * WAVE_ADVANCE_LEAST);
                particle->vars[2].z = -((b + 1.0F) * WAVE_ADVANCE_LEAST);
            }
            // @hack redundant: vars[1]'s y, which nothing reads
            particle->vars[1].y = 0.01F;
            particle->life = 27;
            particle->life += rand() % 27;
            // @hack redundant: the arm's fall stored above, which this store
            // overwrites unread
            particle->fall = -0.08F;
            particle_emit(wave_particles, particle, &spread.x);
        }
        break;
    case PARTICLE_WAVE_UNDRAGGED:
        vector_set(&spread, 0.1F, 0.1F, 0.1F, 0.0F);
        for (int i = 0; i < particle->trail_count; i++) {
            float a = random_fraction();
            float b = random_fraction();
            float size;
            float fall;
            // @bug logic: random_fraction is below 1, so the second test always
            // passes after the first fails. mesh 5 is unreachable
            if (a < 0.9F) {
                size = b * 0.75F + 0.5F;
                fall = -0.04F;
                particle->mesh = 3;
            } else if (a < 1.0F) {
                particle->mesh = 4;
                float r = random_fraction();
                size = r * r * 0.9F + 0.1F;
                fall = -0.06F;
            } else {
                particle->mesh = 5;
                size = (random_fraction() + 1.0F) * 0.5F;
                fall = -0.08F;
            }
            particle->size.x = size;
            particle->size.y = size;
            particle->vars[0].x = 0.0232F;
            particle->vars[0].y = 0.0232F;
            particle->vars[0].z = 0.0F;
            particle->fall = fall;
            particle->vars[0].w = 0.0001F;
            particle->angles.x = random_fraction() * TURN_RADIANS;
            particle->angles.z = random_fraction() * TURN_RADIANS;
            if (rand() & 1) {
                particle->vars[2].x = (a + 1.0F) * WAVE_ADVANCE_LEAST;
                particle->vars[2].z = (b + 1.0F) * WAVE_ADVANCE_LEAST;
            } else {
                particle->vars[2].x = -((a + 1.0F) * WAVE_ADVANCE_LEAST);
                particle->vars[2].z = -((b + 1.0F) * WAVE_ADVANCE_LEAST);
            }
            // @bug uninitialized: the only undragged caller resets a stack
            // particle. particle_reset leaves vars untouched, so the initial y
            // swing uses a stack value from vars[1].z
            particle->vars[1].x = 0.01F;
            particle->life = 30;
            particle->life += rand() % 30;
            particle_emit(wave_particles, particle, &spread.x);
        }
        break;
    }
}

void effect_sohei_magic_emit(Particle *particle)
{
    Vector spread = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector side;
    Vector to_camera;
    Vector direction;
    Vector start;
    __declspec(align(16)) Matrix aim;
    vector_copy3(&start, &particle->position);
    particle->life = 8;
    particle->model = particle->unit->model;
    particle->fall = 0.0F;
    particle->mesh = 38;
    particle->meshes = 0;
    particle->faces_camera = 0;
    particle->node_count = 1;
    for (int i = 0; i < 20; i++) {
        vector_random_direction(&particle->velocity);
        vector_normalize(&direction, &particle->velocity);
        vector_subtract(&to_camera, &camera.position, &start);
        vector_cross_inline(&side, &direction, &to_camera);
        vector_normalize(&side, &side);
        matrix_aim(&aim, AXIS_X, &side, AXIS_Y, &direction);
        vector_scale(&particle->velocity, &direction, 0.2F);
        matrix_angle_radians_xyz(&particle->angles.x, &aim);
        vector_set(&particle->size, 0.5F, 0.5F, 0.5F, 1.0F);
        particle_emit(meshes_sohei_magic_particles, particle, &spread.x);
    }
    particle->mesh = 33;
    particle->faces_camera = 1;
    // @hack redundant: node_count set to 1 again, as above the first loop
    particle->node_count = 1;
    particle->nodes[0] = 0;
    particle->life = 10;
    vector_set(&particle->angles, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < 10; i++) {
        // @hack redundant: the position set to start, which it already holds
        vector_copy3(&particle->position, &start);
        vector_random_direction(&particle->velocity);
        vector_normalize(&direction, &particle->velocity);
        vector_scale(&particle->velocity, &direction, 0.2F);
        vector_set(&particle->size, 0.1F, 0.1F, 0.1F, 1.0F);
        particle_emit(meshes_sohei_magic_particles, particle, &spread.x);
    }
}

void effect_strip_burst_emit(Particle *particle)
{
    particle->kind = EFFECT_STRIP_BURST;
    vector_set(&particle->velocity, 0.0F, 0.04F, 0.0F, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 0.0F);
    if (particle->effect_unit) {
        particle->life = PARTICLE_LIFE_UNTIL_REMOVED;
        particle->visible = 0;
        particle->effect_period = 1;
    } else {
        particle->life = rand() % 120 + 120;
        particle->visible = 1;
    }
    particle->color = color_pack(effect_colors[3]);
    particle->fall = 0.08F;
    particle->mesh = 0;
    particle->model = burst_strips->model;
    particle->meshes = burst_strips->meshes;
    particle->trail_count = 2;
    vector_copy3(&particle->position, &particle->unit->positions[0]);
    for (int i = 0; i < particle->trail_count; i++) {
        vector_copy3(&particle->trail[i], &particle->position);
    }
    for (int i = 0; i < PARTICLES; i++) {
        particle_emit(burst_strips, particle, &spread.x);
    }
}

void effect_furau_ice_emit_scatter(Particle *particle)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->meshes = flicker_points->meshes;
    Vector origin;
    vector_copy3(&origin, &particle->position);
    particle->life = 80;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = 0.004F;
    particle->mesh = 83;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->bounce = 0.0F;
    for (int i = 0; i < particle->trail_count; i++) {
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 2.0F;
        offset.y = random_fraction() * 0.1F;
        offset.z = (random_fraction() - 0.5F) * 2.0F;
        vector_add(&particle->position, &origin, &offset);
        particle->position.y += 0.4F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.02F);
        vector_copy3(&particle->velocity, &offset);
        particle->angles.z = random_fraction() * HALF_TURN_RADIANS;
        particle->spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 128);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
}

void effect_furau_ice_emit_circle(Particle *particle)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->meshes = flicker_points->meshes;
    Vector origin;
    vector_copy3(&origin, &particle->position);
    particle->life = 80;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = 0.004F;
    particle->mesh = 83;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->bounce = 0.0F;
    for (int i = 0; i < 25; i++) {
        Vector around;
        vector_random_circle(&around, &axis_y, 1.2F);
        vector_add(&particle->position, &origin, &around);
        particle->position.y += 0.4F;
        vector_normalize(&around, &around);
        vector_scale(&around, &around, 0.02F);
        vector_copy3(&particle->velocity, &around);
        float size_x = RANDOM_FRACTION() * 0.5F + 0.9F;
        float size_y = RANDOM_FRACTION() * 0.5F + 0.9F;
        float size_z = RANDOM_FRACTION() * 0.5F + 0.9F;
        vector_set(&particle->size, size_x, size_y, size_z, 1.0F);
        particle->angles.z = RANDOM_FRACTION() * HALF_TURN_RADIANS;
        particle->spin.z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 128);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
    particle->life = 50;
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.4F;
    particle->faces_camera = 0;
    // @hack redundant: fades_near set to 1 again, as above the first loop
    particle->fades_near = 1;
    particle->bounce = 0.98F;
    particle->mesh = 81;
    for (int i = 0; i < particle->trail_count; i++) {
        Vector offset;
        offset.x = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        offset.y = RANDOM_FRACTION() * 2.5F;
        offset.z = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        vector_add(&particle->position, &origin, &offset);
        float speed = (RANDOM_FRACTION() * 0.06F + 0.04F) * 3.0F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, speed);
        vector_copy3(&particle->velocity, &offset);
        float size_x = RANDOM_FRACTION() * 0.7F + 0.4F;
        float size_y = RANDOM_FRACTION() * 0.7F + 0.4F;
        float size_z = RANDOM_FRACTION() * 0.7F + 0.4F;
        vector_set(&particle->size, size_x, size_y, size_z, 1.0F);
        vector_scale(&particle->size, &particle->size, 2.0F);
        float x = RANDOM_FRACTION() * TURN_RADIANS;
        float y = RANDOM_FRACTION() * TURN_RADIANS;
        float z = RANDOM_FRACTION() * TURN_RADIANS;
        vector_set(&particle->angles, x, y, z, 1.0F);
        x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        vector_set(&particle->spin, x, y, z, 1.0F);
        particle_emit(fade_from_one_particles, particle, &spread.x);
    }
}

void effect_furau_ice_emit_raised(Particle *particle)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->meshes = flicker_points->meshes;
    Vector origin;
    vector_copy3(&origin, &particle->position);
    particle->life = 40;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.001F;
    particle->mesh = 83;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->bounce = 0.0F;
    for (int i = 0; i < 3; i++) {
        Vector offset;
        offset.x = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        offset.y = RANDOM_FRACTION();
        offset.z = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        vector_add(&particle->position, &origin, &offset);
        particle->position.y += 1.0F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.02F);
        vector_copy3(&particle->velocity, &offset);
        particle->angles.z = RANDOM_FRACTION() * HALF_TURN_RADIANS;
        particle->spin.z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 128);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
    particle->life = 50;
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.4F;
    particle->faces_camera = 0;
    // @hack redundant: fades_near set to 1 again, as above the first loop
    particle->fades_near = 1;
    particle->bounce = 0.98F;
    particle->mesh = 81;
    for (int i = 0; i < particle->trail_count; i++) {
        Vector offset;
        offset.x = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        offset.y = RANDOM_FRACTION() * 2.5F;
        offset.z = (RANDOM_FRACTION() - 0.5F) * 2.0F;
        vector_add(&particle->position, &origin, &offset);
        float speed = (RANDOM_FRACTION() * 0.06F + 0.04F) * 2.0F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, speed);
        vector_copy3(&particle->velocity, &offset);
        float size_x = RANDOM_FRACTION() * 0.6F + 0.2F;
        float size_y = RANDOM_FRACTION() * 0.6F + 0.2F;
        float size_z = RANDOM_FRACTION() * 0.6F + 0.2F;
        vector_set(&particle->size, size_x, size_y, size_z, 1.0F);
        vector_scale(&particle->size, &particle->size, 2.0F);
        float x = RANDOM_FRACTION() * TURN_RADIANS;
        float y = RANDOM_FRACTION() * TURN_RADIANS;
        float z = RANDOM_FRACTION() * TURN_RADIANS;
        vector_set(&particle->angles, x, y, z, 1.0F);
        x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        vector_set(&particle->spin, x, y, z, 1.0F);
        particle_emit(fade_from_one_particles, particle, &spread.x);
    }
}

// in EFFECT_MARUB_HELD mode, unstretched >= 1 preserves the initial size and
// rotation
#define STILL_UNSTRETCHED 2.0F

void effect_marub_emit_still(Particle *particle)
{
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 1.0F);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->meshes = flicker_points->meshes;
    particle->unstretched = STILL_UNSTRETCHED;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = 0.0F;
    particle->mesh = 79;
    particle->faces_camera = 1;
    particle->bounce = 0.0F;
    particle->velocity_scale.x = (random_fraction() - 0.5F) * 0.4F;
    particle->velocity_scale.y = (random_fraction() - 0.5F) * 0.4F;
    particle->velocity_scale.z = (random_fraction() - 0.5F) * 0.4F;
    // @hack redundant: a test of unstretched just set to STILL_UNSTRETCHED
    if (particle->unstretched >= 1.0F) {
        particle->angles.z = random_fraction() * TURN_RADIANS;
    }
    particle_emit(meshes_08_particles, particle, &spread.x);
}

void effect_marub_emit_ahead(Particle *particle)
{
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 1.0F);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    vector_set(&particle->size, 2.5F, 2.5F, 2.5F, 1.0F);
    particle->meshes = flicker_points->meshes;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = 0.0F;
    particle->mesh = 102;
    particle->faces_camera = 0;
    particle->bounce = 0.0F;
    matrix_load_at(&particle->unit->matrices[0], &particle->position.x);
    matrix_rotate_x_radians(TURN_RADIANS / 8);
    matrix_translate_xyz_z_first(0.0F, 0.0F, 1.2F);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    floats3_copy(&particle->position.x, &placed._41);
    matrix_angle_radians_xyz(&particle->angles.x, &placed);
    particle_emit(meshes_08_particles, particle, &spread.x);
}

void effect_marub_emit_burst(short node_count, const float *point)
{
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: unit here and faces_camera below cleared as
    // particle_reset leaves them
    particle.unit = 0;
    particle.node_count = node_count;
    particle.color = color_pack(effect_colors[2]);
    Vector start;
    floats3_copy(&start.x, point);
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = fade_from_one_particles->meshes;
    particle.fall = 0.12F;
    particle.velocity_scale.x = 0.9F;
    particle.velocity_scale.y = 0.9F;
    particle.velocity_scale.z = 0.9F;
    particle.kind = EFFECT_MARUB_PIECE;
    particle.mesh = 128;
    particle.faces_camera = 0;
    particle.life = 60;
    // @hack redundant: velocity_scale's w set to the 1 particle_reset left
    particle.velocity_scale.w = 1.0F;
    Vector spread;
    vector_set(&spread, 0.7F, 1.5F, 0.7F, 1.0F);
    Vector direction;
    for (int i = 0; i < 12; i++) {
        float size = (RANDOM_FRACTION() * 0.2F) + 0.2F;
        vector_set(&particle.size, size, size, size, 1.0F);
        direction.x = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        direction.y = RANDOM_FRACTION() * 1.2F;
        direction.z = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        vector_add(&particle.position, &start, &direction);
        vector_normalize(&direction, &direction);
        vector_scale(&direction, &direction,
                     (RANDOM_FRACTION() - 0.5F) * 0.04F + 0.1F);
        vector_copy3(&particle.velocity, &direction);
        float x = RANDOM_FRACTION() * TURN_RADIANS;
        float y = RANDOM_FRACTION() * TURN_RADIANS;
        float z = RANDOM_FRACTION() * TURN_RADIANS;
        vector_set(&particle.angles, x, y, z, 1.0F);
        x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
        vector_set(&particle.spin, x, y, z, 1.0F);
        particle_emit(fade_from_one_particles, &particle, &spread.x);
    }
    particle.kind = EFFECT_OUTWARD_PUFFS;
    particle.color = color_pack(effect_colors[4]);
    particle.faces_camera = 1;
    vector_set(&particle.angles, 0.0F, 0.0F, 0.0F, 1.0F);
    vector_set(&particle.spin, 0.0F, 0.0F, 0.0F, 1.0F);
    ParticleList *list = meshes_outward_puffs_particles;
    ParticleList *source = slow_banded_particles;
    list->wind = 0.0F;
    list->model = source->model;
    list->meshes = source->meshes;
    list->step = particle_step_grow_falling;
    list->meshes_end = PARTICLE_MESHES_REMOVE;
    particle.mesh = list->meshes->first;
    particle.model = source->model;
    particle.meshes = source->meshes;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    for (int ring = 0; ring < 6; ring++) {
        float rise = ring * 0.8F + 1.0F;
        for (unsigned int i = 0; i < EFFECT_OUTWARD_PUFFS_RING_PARTICLES; i++) {
            // @hack spelling: store y before x
            particle.position.y = start.y;
            particle.position.x =
                effect_outward_puffs_ring_offsets[i][0] + start.x;
            particle.position.z =
                effect_outward_puffs_ring_offsets[i][1] + start.z;
            direction.x = effect_outward_puffs_ring_offsets[i][2] * 2.0F;
            direction.z = effect_outward_puffs_ring_offsets[i][3] * 2.0F;
            particle.life = 42 + (int)(RANDOM_FRACTION() * 42.0F);
            particle.fall = RANDOM_FRACTION() * 0.07F - 0.12F;
            float scale = (RANDOM_FRACTION() * 0.2F + 0.5F) * 0.164F;
            // @bug logic: direction.y retains the previous particle's vertical
            // speed. a faster rise reduces the next particle's outward speed
            vector_normalize(&direction, &direction);
            direction.y = rise;
            vector_scale(&direction, &direction, scale);
            vector_copy3(&particle.velocity, &direction);
            float drag = RANDOM_FRACTION() * 0.05F + 0.9F;
            vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
            vector_set(&particle.size, 2.8F, 2.8F, 2.8F,
                       RANDOM_FRACTION() + 0.42F);
            particle_emit(meshes_outward_puffs_particles, &particle, &spread.x);
        }
    }
}
