// the emitters of kinds 0xd, 0xa4, EFFECT_BREATH, 0x2f, 0x32,
// EFFECT_FLICKER_SPARKS, EFFECT_FUSE_SPARKS, EFFECT_BEAM_BURST,
// EFFECT_FUSE_PUFFS, 0x13, 7, 0x40 and 8, with effect_muzzle_point,
// effect_part_2_point and the runs of meshes the effects share

#include <math.h>
#include <stdlib.h>
#include "effect/kinds.h"
#include "camera/view.h"
#include "file/loaded.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "particle/emit_0d_08/values.inc"

Vector effect_muzzle_point = {
#include "particle/emit_0d_08/effect_muzzle_point.inc"
};

Vector effect_part_2_point = {
#include "particle/emit_0d_08/effect_part_2_point.inc"
};

// where effect_32_emit's particles start, in the space of the unit's part 2
Vector effect_32_point = {
#include "particle/emit_0d_08/effect_32_point.inc"
};

EffectMeshes effect_meshes[EFFECT_MESH_KINDS] = {
#include "particle/emit_0d_08/effect_meshes.inc"
};

float effect_beam_burst_pair_speed = EFFECT_BEAM_BURST_PAIR_SPEED_INITIAL;
float effect_beam_burst_spinning_speed =
    EFFECT_BEAM_BURST_SPINNING_SPEED_INITIAL;

// @hack link: particle_point_transform wraps point_transform_inline with the
// matrix second and holds the four emitters in place. point_transform_by could
// replace the wrapper
static inline void particle_point_transform(float *to, const Matrix *matrix,
                                            const float *from)
{
    point_transform_inline(to, from, matrix);
}

void effect_0d_emit(Particle *particle, Unit *unit)
{
    Vector direction;
    vector_set_xyz(&direction, unit->matrices[0]._31, unit->matrices[0]._32,
                   unit->matrices[0]._33);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 0.05F);
    vector_copy3(&particle->velocity, &direction);
    Vector spread;
    vector_scale(&spread, &direction, 10.0F);
    particle->life = 30;
    particle->color = color_pack(effect_colors[6]);
    particle->fall = 0.01F;
    particle->mesh = meshes_0d_particles->meshes->first;
    particle->model = meshes_0d_particles->model;
    particle->meshes = meshes_0d_particles->meshes;
    vector_set(&particle->size, 1.3F, 1.3F, 1.3F, 0.0F);
    for (int i = 0; i < 2; i++) {
        particle_emit(meshes_0d_particles, particle, &spread.x);
    }
}

void effect_a4_emit(Particle *particle, Unit *unit)
{
    meshes_0d_particles->meshes = 0;
    meshes_0d_particles->model = (Model *)loaded_files[LOADED_MODEL].data;
    meshes_0d_particles->step = particle_step_grow_damped;
    meshes_0d_particles->draw = PARTICLE_DRAW_MESHES;
    particle->mesh = 188;
    particle->meshes = 0;
    particle->model = (Model *)loaded_files[LOADED_MODEL].data;
    particle->faces_camera = 1;
    float speed = 0.09F;
    Vector drag;
    vector_set_xyz(&drag, 0.5F, 0.5F, 0.5F);
    meshes_0d_particles->wind = 0.0F;
    Vector aim;
    vector_set(&aim, 0.0F, 1.0F, 0.2F, 0.0F);
    short part;
    if (unit->kind != 0x30) {
        part = 2;
    } else {
        part = 9;
        speed = 0.2F;
        // @hack redundant: aim, model and mesh stored again as they stand
        vector_set(&aim, 0.0F, 1.0F, 0.2F, 0.0F);
        vector_set_xyz(&drag, 0.96F, 0.96F, 0.96F);
        particle->model = (Model *)loaded_files[LOADED_MODEL].data;
        particle->mesh = 188;
    }
    // the part's turn in the world, placed at the part's point
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    vector_copy((Vector *)&matrix._41, &unit->positions[0]);
    matrix_product(&matrix, &unit->matrices[UNIT_OWN_MATRICES + part], &matrix);
    vector_copy((Vector *)&matrix._41, &unit->points[part]);
    Vector point;
    vector_set_xyz(&point, 0.0F, 2.0F, 0.05F);
    point.x += (0.5F - random_fraction()) * 0.2F;
    particle_point_transform(&particle->position.x, &matrix, &point.x);
    point_transform_inline(&point.x, &aim.x, &matrix);
    Vector direction;
    vector_subtract(&direction, &point, &unit->points[part]);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, speed);
    vector_copy3(&particle->velocity, &direction);
    Vector spread;
    vector_scale(&spread, &direction, 0.5F);
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.0001F;
    vector_copy3(&particle->velocity_scale, &drag);
    particle->life = particle->effect_unit ? PARTICLE_LIFE_UNTIL_REMOVED : 60;
    particle_emit(meshes_0d_particles, particle, &spread.x);
}

void effect_breath_emit(Particle *particle, Unit *unit)
{
    float speed = 0.03F;
    float wobble = 0.01F;
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    if (!unit->model) {
        return;
    }
    float size;
    float y;
    float z;
    unsigned short part;
    switch (unit->kind) {
    case CHAR_S_HOR:
    case CHAR_M_HOR:
        part = 4;
        size = 0.6F;
        y = -0.14F;
        z = 0.5F;
        break;
    case CHAR_FURAU:
        size = 1.2F;
        y = -0.34F;
        z = 0.5F;
        wobble = 0.006F;
        speed = 0.06F;
        part = 3;
        break;
    case CHAR_DINO:
        size = 0.6F;
        y = 0.3F;
        z = 0.18F;
        speed = 0.045F;
        part = 18;
        break;
    default:
        return;
    }
    // @hack redundant: model set to the unit's, which a store below replaces
    particle->model = unit->model;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    Vector point;
    vector_set_xyz(&point, 0.0F, y, z);
    point.x += (0.5F - random_fraction()) * 0.1F;
    matrix_current_transform_point(&particle->position.x, &point.x);
    Vector direction;
    vector_subtract(&direction, &particle->position, &unit->points[part]);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, speed);
    vector_copy3(&particle->velocity, &direction);
    Vector spread;
    vector_scale(&spread, &direction, 8.0F);
    particle->fall = -0.0001F;
    vector_set_xyz(&particle->velocity_scale, 0.9F, 0.9F, 0.9F);
    particle->wobble_factor = wobble;
    particle->color = OPAQUE_WHITE;
    vector_set(&particle->size, size, size, size, 0.0F);
    meshes_0d_particles->meshes = &effect_meshes[0x2e];
    meshes_0d_particles->model = (Model *)loaded_files[LOADED_MODEL].data;
    meshes_0d_particles->step = particle_step_grow_loop;
    meshes_0d_particles->draw = PARTICLE_DRAW_MESHES;
    particle->mesh = 77;
    particle->meshes = &effect_meshes[0x2e];
    particle->model = (Model *)loaded_files[LOADED_MODEL].data;
    particle->buffered = 1;
    if (particle->effect_unit) {
        particle->life = 180;
    } else {
        particle->life = 30;
    }
    particle_emit(meshes_0d_particles, particle, &spread.x);
    if (unit->kind == CHAR_DINO) {
        return;
    }
    particle->life = 37;
    particle->model = (Model *)loaded_files[LOADED_MODEL].data;
    particle->meshes = 0;
    particle->buffered = 0;
    vector_set(&particle->size, 0.6F, 0.6F, 0.6F, 0.0F);
    particle_emit(distortion_particles, particle, &spread.x);
}

void effect_2f_emit(Particle *particle, Unit *unit)
{
    meshes_0d_particles->meshes = &effect_meshes[EFFECT_PART_PUFF];
    meshes_0d_particles->model = unit->model;
    meshes_0d_particles->step = particle_step_grow_loop;
    meshes_0d_particles->draw = PARTICLE_DRAW_MESHES;
    particle->mesh = effect_meshes[EFFECT_PART_PUFF].first;
    particle->meshes = &effect_meshes[EFFECT_PART_PUFF];
    particle->model = unit->model;
    meshes_0d_particles->wind = 0.0F;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    vector_copy((Vector *)&matrix._41, &unit->positions[0]);
    matrix_product(&matrix, &unit->matrices[UNIT_OWN_MATRICES + 2], &matrix);
    vector_copy((Vector *)&matrix._41, &unit->points[2]);
    Vector point;
    vector_copy3(&point, &effect_part_2_point);
    point.x += (0.5F - random_fraction()) * 0.3F;
    particle_point_transform(&particle->position.x, &matrix, &point.x);
    Vector toward;
    vector_subtract(&toward, &camera.position, &camera.target);
    vector_set_length(&toward, &toward, 0.55F);
    vector_add(&particle->position, &particle->position, &toward);
    Vector direction;
    vector_subtract(&direction, &particle->position, &unit->points[2]);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 0.06F);
    vector_copy3(&particle->velocity, &direction);
    Vector spread;
    vector_scale(&spread, &direction, 8.0F);
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.001F;
    vector_set_xyz(&particle->velocity_scale, 0.85F, 0.85F, 0.85F);
    if (particle->effect_unit) {
        particle->life = PARTICLE_LIFE_UNTIL_REMOVED;
    } else {
        particle->life = 60;
    }
    particle->buffered = 1;
    particle_emit(meshes_0d_particles, particle, &spread.x);
    particle->wobble_factor = 0.035F;
    particle->life = 74;
    particle->color = OPAQUE_WHITE;
    particle->model = distortion_particles->model;
    particle->meshes = distortion_particles->meshes;
    particle->buffered = 0;
    vector_set(&particle->size, 1.13F, 1.13F, 1.13F, 0.0F);
    particle_emit(distortion_particles, particle, &spread.x);
}

void effect_32_emit(Particle *particle, Unit *unit)
{
    meshes_0d_particles->meshes = &effect_meshes[EFFECT_SHORT_PART_PUFF];
    meshes_0d_particles->model = unit->model;
    meshes_0d_particles->step = particle_step_grow_slowing_meshes;
    meshes_0d_particles->draw = PARTICLE_DRAW_MESHES;
    particle->mesh = effect_meshes[EFFECT_SHORT_PART_PUFF].first;
    particle->meshes = &effect_meshes[EFFECT_SHORT_PART_PUFF];
    particle->model = unit->model;
    meshes_0d_particles->wind = 0.0F;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    vector_copy((Vector *)&matrix._41, &unit->positions[0]);
    matrix_product(&matrix, &unit->matrices[UNIT_OWN_MATRICES + 2], &matrix);
    vector_copy((Vector *)&matrix._41, &unit->points[2]);
    Vector point;
    vector_copy3(&point, &effect_32_point);
    point.x += (0.5F - random_fraction()) * 0.3F;
    particle_point_transform(&particle->position.x, &matrix, &point.x);
    Vector toward;
    vector_subtract(&toward, &camera.position, &camera.target);
    vector_set_length(&toward, &toward, 0.65F);
    vector_add(&particle->position, &particle->position, &toward);
    Vector direction;
    vector_subtract(&direction, &particle->position, &unit->points[2]);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 0.08F);
    vector_copy3(&particle->velocity, &direction);
    Vector spread;
    vector_scale(&spread, &direction, 4.0F);
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.0005F;
    vector_set_xyz(&particle->velocity_scale, 0.85F, 0.85F, 0.85F);
    Unit *effect_unit = particle->effect_unit;
    if (effect_unit) {
        particle->life = PARTICLE_LIFE_UNTIL_REMOVED;
    } else {
        particle->life = 5;
    }
    particle->buffered = 1;
    for (int i = 0; i < 2; i++) {
        particle_emit(meshes_0d_particles, particle, &spread.x);
        particle->effect_unit = 0;
        particle->life = 5;
    }
    if (effect_unit) {
        particle->effect_unit = effect_unit;
        particle->life = PARTICLE_LIFE_UNTIL_REMOVED;
    } else {
        particle->effect_unit = 0;
        particle->life = 7;
    }
    particle->wobble_factor = 0.035F;
    particle->color = OPAQUE_WHITE;
    particle->model = distortion_particles->model;
    particle->meshes = distortion_particles->meshes;
    particle->buffered = 0;
    vector_set_xyz(&particle->size, 0.65F, 0.65F, 0.65F);
    particle_emit(distortion_particles, particle, &spread.x);
}

void effect_flicker_sparks_emit(Particle *particle, Unit *unit)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->trail_count = 5;
    particle->life = 40;
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.4F;
    particle->model = flicker_points->model;
    particle->meshes = flicker_points->meshes;
    for (int i = 0; i < 10; i++) {
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 2.0F;
        offset.y = random_fraction();
        offset.z = (rand() * (1.0F / (RAND_MAX + 1)) - 0.5F) * 2.0F;
        floats3_add(&particle->position.x, unit->position, &offset.x);
        float speed = RANDOM_FRACTION() * 0.06F + 0.04F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, speed);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(flicker_points, particle, &spread.x);
    }
}

void effect_fuse_sparks_emit(Particle *particle, Unit *unit)
{
    trail_points->wind = 0.0F;
    particle->bounce = 0.0F;
    particle->effect_period = 4;
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.09F;
    particle->model = trail_points->model;
    particle->meshes = &effect_meshes[particle->kind];
    particle->mesh = particle->meshes->first;
    particle->tied_to_unit = 1;
    vector_set(&particle->size, 0.4F, 0.4F, 0.4F, 0.0F);
    particle->life = particle->effect_unit ? 60 : 25;
    Vector direction;
    vector_set_xyz(&direction, unit->matrices[0]._31, unit->matrices[0]._32,
                   unit->matrices[0]._33);
    vector_set_length(&direction, &direction, -0.025F);
    vector_copy3(&particle->velocity, &direction);
    vector_scale(&direction, &direction, 8.0F);
    vector_add(&particle->position, &particle->position, &direction);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    particle->lease = -1;
    for (int i = 0; i < 2; i++) {
        particle_emit(trail_points, particle, &spread.x);
    }
}

#define EFFECT_BEAM_BURST_PAIR_LOAD_LIMIT 0.9F

void effect_beam_burst_emit_pair(Particle *particle, Unit *unit)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
        EFFECT_BEAM_BURST_PAIR_LOAD_LIMIT) {
        return;
    }
    if (part_draw_count_before * (1.0F / PART_DRAWS) >
        EFFECT_BEAM_BURST_PAIR_LOAD_LIMIT) {
        return;
    }
    particle->color = color_pack(effect_colors[2]);
    particle->fall = -0.04F;
    particle->life = 80;
    particle->model = flicker_points->model;
    particle->meshes = flicker_points->meshes;
    vector_set(&particle->velocity_scale, 0.9F, 0.9F, 0.9F, 1.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    Vector origin;
    vector_copy3(&origin, &particle->position);
    for (int i = 0; i < 2; i++) {
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 2.0F;
        offset.y = random_fraction();
        offset.z = (random_fraction() - 0.5F) * 2.0F;
        vector_add(&particle->position, &origin, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, effect_beam_burst_pair_speed);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(flicker_points, particle, &spread.x);
    }
}

#define EFFECT_BEAM_BURST_SPINNING_LOAD_LIMIT 0.92F
// the span of a spin about each axis, in radians a step
#define EFFECT_BEAM_BURST_SPIN_SPAN (HALF_TURN_RADIANS / 20)

void effect_beam_burst_emit_spinning(Particle *particle, Unit *unit)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
        EFFECT_BEAM_BURST_SPINNING_LOAD_LIMIT) {
        return;
    }
    if (part_draw_count_before * (1.0F / PART_DRAWS) >
        EFFECT_BEAM_BURST_SPINNING_LOAD_LIMIT) {
        return;
    }
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.15F;
    particle->life = 60;
    particle->model = unit->model;
    particle->meshes = fade_from_one_particles->meshes;
    particle->faces_camera = 0;
    vector_set(&particle->velocity_scale, 0.9F, 0.9F, 0.9F, 1.0F);
    Vector spread;
    vector_set(&spread, 0.7F, 1.5F, 0.7F, 1.0F);
    Vector origin;
    vector_copy3(&origin, &particle->position);
    for (int i = 0; i < 4; i++) {
        float size = random_fraction() * 0.6F + 0.4F;
        vector_set(&particle->size, size, size, size, 1.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 1.2F;
        offset.y = random_fraction() * 1.2F;
        offset.z = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        vector_add(&particle->position, &origin, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, effect_beam_burst_spinning_speed);
        vector_copy3(&particle->velocity, &offset);
        float x = RANDOM_FRACTION() * TURN_RADIANS;
        float y = RANDOM_FRACTION() * TURN_RADIANS;
        float z = RANDOM_FRACTION() * TURN_RADIANS;
        vector_set(&particle->angles, x, y, z, 1.0F);
        x = (RANDOM_FRACTION() - 0.5F) * EFFECT_BEAM_BURST_SPIN_SPAN;
        y = (RANDOM_FRACTION() - 0.5F) * EFFECT_BEAM_BURST_SPIN_SPAN;
        z = (RANDOM_FRACTION() - 0.5F) * EFFECT_BEAM_BURST_SPIN_SPAN;
        vector_set(&particle->spin, x, y, z, 1.0F);
        if (unit->kind == CHAR_ARIO) {
            particle->mesh = rand() % 7 + 32;
            vector_scale(&particle->size, &particle->size, 0.6F);
        } else {
            particle->mesh = rand() % 7 + 113;
        }
        particle_emit(fade_from_one_particles, particle, &spread.x);
    }
}

#define EFFECT_BEAM_BURST_AT_POINT_LOAD_LIMIT 0.95F
// the least steps the first particle takes to spin a turn
#define EFFECT_BEAM_BURST_TURN_STEPS 60
// tilt in radians. the two stationary CHAR_ARIO particles lean opposite ways
// about z by 0.2 to 1.2 times this angle
#define EFFECT_BEAM_BURST_LEAN_SPAN (HALF_TURN_RADIANS * 0.3F)

void effect_beam_burst_emit_at_point(Particle *particle, Unit *unit,
                                     const Vector *point)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
        EFFECT_BEAM_BURST_AT_POINT_LOAD_LIMIT) {
        return;
    }
    if (part_draw_count_before * (1.0F / PART_DRAWS) >
        EFFECT_BEAM_BURST_AT_POINT_LOAD_LIMIT) {
        return;
    }
    Vector toward;
    vector_subtract(&toward, &camera.position, point);
    vector_normalize(&toward, &toward);
    Vector shift;
    vector_scale(&shift, &toward, 0.2F);
    Vector origin;
    vector_add(&origin, point, &shift);
    particle->unit = unit;
    particle->color = OPAQUE_WHITE;
    particle->model = unit->model;
    particle->meshes = 0;
    particle->alpha = 1.0F;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->tied_to_unit = 0;
    particle->buffered = 1;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    // @hack redundant: a loop of one pass
    for (int i = 0; i < 1; i++) {
        shift.x = (random_fraction() - 0.5F) * 0.6F;
        shift.y = (random_fraction() - 0.5F) * 0.6F;
        shift.z = (random_fraction() - 0.5F) * 0.6F;
        point_transform_inline(&shift.x, &shift.x, &unit->matrices[0]);
        vector_add(&particle->position, &origin, &shift);
    }
    particle->fall = -0.05F;
    float size;
    if (unit->kind == CHAR_ARIO) {
        particle->model = (Model *)loaded_files[LOADED_MODEL].data;
        particle->mesh = rand() % 2 + 19;
        size = random_fraction() * 0.2F + 0.4F;
        vector_copy3(&particle->position, point);
    } else {
        particle->mesh = BEAM_BURST_SPIN_MESH;
        size = random_fraction() * 0.4F + 0.8F;
    }
    particle->life = rand() % 5 + 25;
    particle->angles.z = random_fraction() * TURN_RADIANS;
    particle->spin.z = (random_fraction() * TURN_RADIANS) *
                       (1.0F / EFFECT_BEAM_BURST_TURN_STEPS);
    vector_set(&particle->size, size, size, size, 0.0F);
    particle_emit(mesh_growth_particles, particle, &spread.x);
    if (unit->kind == CHAR_ARIO) {
        // @hack redundant: a size that the loop below replaces before use
        size = 1.0F;
        particle->mesh = 22;
    } else {
        size = 0.5F;
        particle->mesh = BEAM_BURST_PAIR_MESH;
    }
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    particle->fall = 0.0F;
    particle->spin.z = 0.0F;
    for (int i = 0; i < 2; i++) {
        particle->life = rand() % 5 + 20;
        if (unit->kind == CHAR_ARIO) {
            particle->angles.z =
                (random_fraction() + 0.2F) * EFFECT_BEAM_BURST_LEAN_SPAN;
            if (i & 1) {
                particle->angles.z *= -1.0F;
            }
            size = random_fraction() * 0.4F + 0.8F;
        } else {
            particle->angles.z = random_fraction() * TURN_RADIANS;
        }
        vector_set(&particle->size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, particle, &spread.x);
    }
}

void effect_fuse_puffs_emit(Particle *particle, Unit *unit)
{
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    meshes_08_particles->step = particle_step;
    particle->life = 60;
    particle->color = color_pack(effect_colors[0]);
    particle->meshes = &effect_meshes[particle->kind];
    particle->fall = -0.0001F;
    particle->model = meshes_08_particles->model;
    particle->mesh = particle->meshes->first;
    particle->effect_period = 6;
    particle->bounce = 0.0F;
    particle->tied_to_unit = 1;
    Vector direction;
    direction.x = unit->matrices[0]._31;
    direction.y = unit->matrices[0]._32;
    direction.z = unit->matrices[0]._33;
    vector_set_length(&direction, &direction, -0.01F);
    vector_copy3(&particle->velocity, &direction);
    vector_scale(&direction, &direction, 16.0F);
    vector_add(&particle->position, &particle->position, &direction);
    // @hack redundant: the position copied to origin, which nothing reads
    Vector origin;
    vector_copy(&origin, &particle->position);
    vector_set(&particle->size, 2.0F, 2.0F, 2.0F, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    particle_emit(meshes_08_particles, particle, &spread.x);
}

void effect_13_emit(Particle *particle, Unit *unit)
{
    Vector direction;
    vector_set(&direction, 0.1F, 0.3F, 0.1F, 1.0F);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 0.01F);
    vector_copy3(&particle->velocity, &direction);
    particle->fall = -0.01F;
    particle->life = 80;
    particle->color = OPAQUE_WHITE;
    particle->model = distortion_particles->model;
    particle->meshes = distortion_particles->meshes;
    particle->wobble_factor = 0.035F;
    vector_set(&particle->size, 1.0F, 1.0F, 1.0F, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    for (int i = 0; i < 10; i++) {
        particle_emit(distortion_particles, particle, &spread.x);
    }
}

void effect_07_emit(Particle *particle, Unit *unit)
{
    meshes_08_particles->wind = 0.6F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    particle->life = 120;
    particle->color = color_pack(effect_colors[5]);
    particle->fall = -0.0001F;
    particle->model = meshes_08_particles->model;
    particle->meshes = meshes_08_particles->meshes;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    floats3_copy(&matrix._41, unit->position);
    float size = random_fraction() + 1.0F;
    vector_set(&particle->size, size, size, size, 0.0F);
    particle->mesh = meshes_08_particles->meshes->first;
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    // @hack redundant: a loop of one pass
    for (int i = 0; i < 1; i++) {
        Vector offset;
        vector_copy(&offset, &effect_muzzle_point);
        float angle = random_fraction() * HALF_TURN_RADIANS;
        offset.y += cos(angle) * 0.2F;
        offset.z += sin(angle) * 0.2F;
        particle_point_transform(&particle->position.x, &matrix, &offset.x);
        offset.x = (random_fraction() - 0.5F) * 0.002F;
        offset.y = 0.0F;
        offset.z = (random_fraction() - 0.5F) * 0.002F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.008F);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
}

void effect_08_emit(Particle *particle, Unit *unit)
{
    meshes_08_particles->wind = 0.3F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    particle->life = 120;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.001F;
    particle->model = meshes_08_particles->model;
    particle->meshes = meshes_08_particles->meshes;
    float size = random_fraction() + 4.0F;
    vector_set(&particle->size, size, size, size, 0.0F);
    particle->mesh = meshes_08_particles->meshes->first;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 8; i++) {
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 2.0F;
        offset.y = random_fraction();
        offset.z = (random_fraction() - 0.5F) * 2.0F;
        floats3_add(&particle->position.x, unit->position, &offset.x);
        particle->position.y += 1.0F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.008F);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
}
