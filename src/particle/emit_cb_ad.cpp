// the emitters of EFFECT_DAINA_HIT, EFFECT_DAINA_PLAYER, EFFECT_WRECK_BURST,
// EFFECT_BOMB_BURST and EFFECT_UFO

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/info.h"
#include "file/pack.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/shape.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// the span of a particle's spin about z, in radians a step
#define EFFECT_BOMB_BURST_SPIN_SPAN (HALF_TURN_RADIANS / 80)

void effect_daina_hit_emit_scatter(Unit *unit, Model *model)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->points[2]);
    vector_set_length(&toward, &toward, 0.2F);
    Vector position;
    vector_add(&position, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.1F;
    particle.kind = EFFECT_DAINA_HIT;
    particle.unit = unit;
    // @hack redundant: color and alpha set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.tied_to_unit = 0;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    vector_set(&particle.velocity_scale, 0.97F, 0.97F, 0.97F, 1.0F);
    int part_count = model_file_info(unit->model->file)->part_count;
    for (int i = 0; i < 6; i++) {
        // @bug logic: the point near position overwrites the random part point
        // before anything reads it
        vector_copy3(&particle.position, &unit->points[rand() % part_count]);
        particle.mesh = rand() % 2 + 76;
        particle.life = rand() % 20 + 40;
        float size = random_fraction() * 0.4F + 0.2F;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = random_fraction() - 0.5F;
        offset.y = random_fraction() - 0.5F;
        offset.z = random_fraction() - 0.5F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &position, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.04F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
    }
}

void effect_daina_hit_emit_burst(Unit *unit, Model *model)
{
    Vector point;
    vector_copy3(&point, &unit->points[2]);
    Vector toward;
    vector_subtract(&toward, &camera.position, &point);
    vector_normalize(&toward, &toward);
    // @bug logic: the loop sets offset again before anything reads it, so the
    // burst is not moved 0.2 toward the camera
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Particle particle;
    particle_reset(&particle);
    particle.faces_camera = 1;
    // @hack redundant: fades_near, tied_to_unit, color and alpha here, and
    // velocity in the loop, stored as particle_reset leaves them
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    particle.model = model;
    particle.unit = unit;
    particle.kind = EFFECT_DAINA_HIT;
    particle.color = OPAQUE_WHITE;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        rand();
        offset.x = (random_fraction() - 0.5F) * 1.2F;
        offset.y = random_fraction() * 1.2F;
        offset.z = (random_fraction() - 0.5F) * 1.2F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &point, &offset);
        particle.fall = 0.05F;
        particle.mesh = 75;
        particle.life = rand() % 10 + 45;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float size = (random_fraction() * 0.3F + 0.6F) * 0.35F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = rand() % 2 + 73;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.1F, size + 0.1F, size + 0.1F, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        // @bug logic: particle_step_mesh_growth treats velocity_scale as a
        // position on pinned_part. both fields keep their defaults, pinning
        // this particle at local (1, 1, 1) on part 0
        particle.mesh = EFFECT_DAINA_PINNED_MESH;
        particle.life = rand() % 5 + 35;
        particle.angles.z = 0.0F;
        size = (random_fraction() * 0.3F + 0.6F) * 0.35F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 81;
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        particle.life = rand() % 10 + 30;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        size = (random_fraction() * 0.4F + 0.8F) * 0.35F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
    }
}

void effect_daina_hit_emit_shapes(Unit *unit, Model *model)
{
    Vector offset;
    Vector toward;
    Vector shift;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_DAINA_HIT;
    // @hack redundant: color and velocity set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.0F;
    particle.model = model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.unit = unit;
    particle.fades_near = 0;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Pack *shapes =
        pack_child_at(&unit->model->file->pack, MODEL_SECTION_SHAPES);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    int count = shapes ? shapes->count : 0;
    matrix_stack_push();
    for (int pass = 0; pass < 2; pass++) {
        ModelShape *shape = 0;
        int index;
        for (int tries = 0; tries < count && !shape; tries++) {
            index = rand() % count;
            for (int j = 0; j < count; j++) {
                if (unit->part_used[j] && unit->part_entries[j] == index) {
                    shape = model_file_shape(unit->model->file, index);
                    break;
                }
            }
        }
        if (!shape) {
            continue;
        }
        matrix_load(&unit->matrices[UNIT_OWN_MATRICES + index]);
        particle.pinned_part = (float)index;
        for (int k = 0; k < 3; k++) {
            float size = (random_fraction() * 0.4F) + 0.4F;
            vector_set(&particle.size, size, size, size, 1.0F);
            particle.mesh = rand() % 2 + 78;
            particle.life = rand() % 21 + 60;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            switch (model_shape_class(shape->kind)) {
            case MODEL_SHAPE_CLASS_SPHERE: {
                float radius = shape->sphere.radius;
                float turn = rand() / (RAND_MAX + 1.0F);
                turn *= TURN_RADIANS;
                float climb = rand() / (RAND_MAX + 1.0F);
                climb *= TURN_RADIANS;
                offset.x = cos(turn) * cos(climb) * radius;
                offset.y = sin(climb) * radius;
                offset.z = sin(turn) * cos(climb) * radius;
                offset.w = 1.0F;
                break;
            }
            case MODEL_SHAPE_CLASS_CAPSULE:
                vector_random_axis_capsule(&offset, &shape->capsule, 1);
                break;
            case MODEL_SHAPE_CLASS_BOX:
                vector_random_extents_face(&offset, &shape->box.x);
                break;
            }
            vector_copy(&particle.velocity_scale, &offset);
            matrix_current_transform_point(&particle.position.x, &offset.x);
            particle_emit(pinned_particles, &particle, &spread.x);
            particle.mesh = EFFECT_DAINA_PINNED_MESH;
            particle.angles.z = 0.0F;
            size = (random_fraction() * 0.2F) + 0.2F;
            vector_set(&particle.size, size, size, size, 0.0F);
            // @bug logic: particle_step_mesh_growth resets this particle to
            // velocity_scale in part space before the first draw. the 0.01
            // shift toward the camera never appears, as for the
            // EFFECT_DAINA_PINNED_MESH particle of effect_daina_hit_emit_burst
            vector_subtract(&toward, &camera.position, &particle.position);
            vector_normalize(&toward, &toward);
            vector_scale(&shift, &toward, 0.01F);
            vector_add(&particle.position, &shift, &particle.position);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
    matrix_stack_pop();
}

void effect_daina_player_emit_shapes(Model *model)
{
    Unit *player = &units[0];
    Vector offset;
    Vector toward;
    Vector shift;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (player->record >= CHARACTERS || player->shown != 1) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_DAINA_PLAYER;
    // @hack redundant: color and velocity set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.0F;
    particle.model = model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.unit = player;
    particle.fades_near = 0;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Pack *shapes =
        pack_child_at(&player->model->file->pack, MODEL_SECTION_SHAPES);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    int count = shapes ? shapes->count : 0;
    matrix_stack_push();
    for (int pass = 0; pass < 3; pass++) {
        ModelShape *shape = 0;
        int index;
        for (int tries = 0; tries < count && !shape; tries++) {
            index = rand() % count;
            for (int j = 0; j < count; j++) {
                if (player->part_used[j] && player->part_entries[j] == index) {
                    shape = model_file_shape(player->model->file, index);
                    break;
                }
            }
        }
        if (!shape) {
            continue;
        }
        matrix_load(&player->matrices[UNIT_OWN_MATRICES + index]);
        particle.pinned_part = (float)index;
        for (int k = 0; k < 1; k++) {
            float size = (random_fraction() * 0.4F) + 0.4F;
            vector_set(&particle.size, size, size, size, 1.0F);
            particle.mesh = rand() % 2 + 78;
            particle.life = rand() % 21 + 60;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            switch (model_shape_class(shape->kind)) {
            case MODEL_SHAPE_CLASS_SPHERE: {
                float radius = shape->sphere.radius;
                float turn = rand() / (RAND_MAX + 1.0F);
                turn *= TURN_RADIANS;
                float climb = rand() / (RAND_MAX + 1.0F);
                climb *= TURN_RADIANS;
                offset.x = cos(turn) * cos(climb) * radius;
                offset.y = sin(climb) * radius;
                offset.z = sin(turn) * cos(climb) * radius;
                offset.w = 1.0F;
                break;
            }
            case MODEL_SHAPE_CLASS_CAPSULE:
                vector_random_axis_capsule(&offset, &shape->capsule, 1);
                break;
            case MODEL_SHAPE_CLASS_BOX:
                vector_random_extents_face(&offset, &shape->box.x);
                break;
            }
            vector_copy(&particle.velocity_scale, &offset);
            matrix_current_transform_point(&particle.position.x, &offset.x);
            particle_emit(pinned_particles, &particle, &spread.x);
            particle.mesh = EFFECT_DAINA_PINNED_MESH;
            particle.angles.z = 0.0F;
            size = (random_fraction() * 0.2F) + 0.2F;
            vector_set(&particle.size, size, size, size, 0.0F);
            // @bug logic: as in effect_daina_hit_emit_shapes, this particle's
            // move toward the camera never shows
            vector_subtract(&toward, &camera.position, &particle.position);
            vector_normalize(&toward, &toward);
            vector_scale(&shift, &toward, 0.01F);
            vector_add(&particle.position, &shift, &particle.position);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
    matrix_stack_pop();
}

void effect_wreck_burst_emit(Unit *unit)
{
    Model *model = unit->second_model;
    if (!model) {
        return;
    }
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_set_length(&toward, &toward, 0.2F);
    Vector position;
    vector_add(&position, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.unit = unit;
    particle.kind = EFFECT_BOMB_BURST;
    meshes_08_particles->wind = 0.3F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_REMOVE;
    particle.fall = -0.008F;
    // @hack redundant: color here, and fades_near and tied_to_unit below,
    // stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = unit->second_model;
    particle.meshes = 0;
    particle.alpha = 0.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        particle.life = rand() % 10 + 50;
        float size = random_fraction() * 0.6F + 1.2F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle.mesh = rand() % 4 + 13;
        Vector offset;
        offset.y = (random_fraction() + 0.05F) * 0.8F;
        offset.x = (random_fraction() - 0.5F) * offset.y;
        offset.z = (random_fraction() - 0.5F) * offset.y;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &position, &offset);
        float speed = RANDOM_FRACTION() * 0.004F + 0.008F;
        // @hack redundant: offset normalized before its length is set
        vector_normalize(&offset, &offset);
        vector_set_length(&particle.velocity, &offset, speed);
        vector_set(&particle.velocity_scale, 0.99F, 0.99F, 0.99F, 1.0F);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_bomb_burst_emit_rising(Unit *unit, Model *model)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_set_length(&toward, &toward, 0.2F);
    Vector position;
    vector_add(&position, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.unit = unit;
    particle.kind = EFFECT_BOMB_BURST;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
    particle.fall = -0.008F;
    // @hack redundant: color here, and alpha, fades_near and tied_to_unit
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    particle.mesh = 4;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        particle.life = rand() % 10 + 80;
        float size = random_fraction() * 0.3F + 0.4F;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 1.2F;
        offset.y = (random_fraction() - 0.5F) * 1.2F;
        offset.z = (random_fraction() - 0.5F) * 1.2F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &position, &offset);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            (random_fraction() - 0.5F) * EFFECT_BOMB_BURST_SPIN_SPAN;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.005F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_bomb_burst_emit_falling(Unit *unit, Model *model)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_set_length(&toward, &toward, 0.2F);
    Vector position;
    vector_add(&position, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.1F;
    particle.kind = EFFECT_BOMB_BURST;
    particle.unit = unit;
    // @hack redundant: color and alpha set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.tied_to_unit = 0;
    particle.mesh = 3;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        particle.life = rand() % 10 + 40;
        float size = random_fraction() * 0.3F + 0.6F;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 0.8F;
        offset.y = (random_fraction() - 0.5F) * 0.8F;
        offset.z = (random_fraction() - 0.5F) * 0.8F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &position, &offset);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            (random_fraction() - 0.5F) * EFFECT_BOMB_BURST_SPIN_SPAN;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.03F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_ufo_emit_scatter(const Vector *point, Unit *unit, Model *model)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_set_length(&toward, &toward, 0.2F);
    Vector position;
    vector_add(&position, point, &toward);
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.05F;
    particle.kind = EFFECT_UFO;
    particle.unit = unit;
    // @hack redundant: color and alpha set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.tied_to_unit = 0;
    vector_copy3(&particle.position, &position);
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 4; i++) {
        particle.mesh = rand() % 2 + UFO_SCATTER_MESH_A;
        particle.life = rand() % 10 + 60;
        float size = random_fraction() * 0.5F + 1.0F;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 0.8F;
        offset.y = random_fraction() * 0.8F + 0.5F;
        offset.z = (random_fraction() - 0.5F) * 0.8F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.01F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
    }
}

void effect_ufo_emit_single(const Vector *point, Unit *unit, Model *model)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector position;
    vector_add(&position, point, &offset);
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_UFO;
    particle.unit = unit;
    // @hack redundant: color here, and alpha and velocity below, stored as
    // particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.tied_to_unit = 0;
    particle.buffered = 1;
    vector_copy3(&particle.position, &position);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.mesh = UFO_SINGLE_MESH;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    particle.fall = 0.0F;
    particle.life = rand() % 10 + 20;
    particle.angles.z = random_fraction() * TURN_RADIANS;
    // @hack redundant: vars[0] set, which neither particle_step_mesh_growth
    // nor particle_list_queue_meshes reads
    vector_set(&particle.vars[0], 4.0F, 4.0F, 4.0F, 0.0F);
    particle_emit(mesh_growth_particles, &particle, &spread.x);
}
