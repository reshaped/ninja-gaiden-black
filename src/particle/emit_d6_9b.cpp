// the emitters of EFFECT_BLAST_00, EFFECT_ARW03_BLAST, EFFECT_SWAT,
// EFFECT_ARMY, EFFECT_TRUCK_SHOT and EFFECT_ARUMA

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

void effect_blast_00_emit(const Vector *point, Unit *unit, int life)
{
    if (life >= 0) {
        effect_blast_00_emit_polar(unit, point, life);
    } else {
        effect_blast_00_emit_ring(point, unit, -life);
    }
}

void effect_blast_00_emit_polar(Unit *unit, const Vector *point, short life)
{
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_BLAST_00;
    particle.unit = unit;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 83;
    particle.faces_camera = 1;
    particle.blend = BLEND_MODE_ALPHA;
    particle.color = color_pack(texture_factor_fade_color);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.sets_states = 1;
    particle.tinted = 1;
    vector_copy3(&particle.vars[0], point);
    float size = random_fraction() * 4.0F + 8.0F;
    vector_set(&particle.size, size, size, size, 1.0F);
    for (int i = 0; i < 6; i++) {
        // @hack spelling: repeat the mesh load test for each particle
        if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
            break;
        }
        particle.life = life;
        particle.polar_fade_in = life / 4;
        particle.polar_fade_out = life - life / 4;
        // particle_step swings the particle about vars[0]. it goes 0.3 to 1.5
        // times vars[1].x out along the heading vars[1].y, and rises 0.05 to 1
        // times vars[1].z
        particle.vars[1].x = random_fraction() * 0.8F + 4.2F;
        particle.vars[1].y = (random_fraction() - 0.5F) * TURN_RADIANS;
        particle.vars[1].z = 5.0F;
        particle.holds_nodes = 1;
        particle.nodes[0] = node_add(particle.model->file,
                                     &particle.model->nodes, particle.mesh);
        particle.node_count = 1;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 32);
        if (!particle_emit(meshes_08_particles, &particle, &spread.x)) {
            // @bug logic: the failed emit has removed nodes[0] and cleared it.
            // this particle draws through the node that model_node_find
            // returns, or null, which the draw doesn't test
            particle_emit(meshes_sohei_magic_particles, &particle, &spread.x);
        }
    }
}

void effect_blast_00_emit_ring(const Vector *point, Unit *unit, int life)
{
    // @hack redundant: outward set, though velocity takes only the x, y and z
    // that the loop sets
    Vector outward;
    vector_set(&outward, 0.0F, -1.0F, 0.0F, 0.0F);
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, point);
    particle.unit = unit;
    particle.kind = EFFECT_BLAST_00;
    meshes_outward_puffs_particles->wind = 0.0F;
    meshes_outward_puffs_particles->model = slow_banded_particles->model;
    meshes_outward_puffs_particles->meshes = slow_banded_particles->meshes;
    meshes_outward_puffs_particles->step = particle_step_grow_falling;
    particle.model = meshes_outward_puffs_particles->model;
    particle.meshes = meshes_outward_puffs_particles->meshes;
    particle.mesh = particle.meshes->first + 7;
    particle.faces_camera = 1;
    particle.blend = BLEND_MODE_ALPHA;
    particle.color = color_pack(texture_factor_fade_color);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    Vector centre;
    centre.x = particle.position.x;
    centre.z = particle.position.z;
    particle.sets_states = 1;
    particle.tinted = 1;
    float height = particle.position.y + 0.4F;
    for (int i = 0; i < 4; i++) {
        particle.position.x = centre.x;
        particle.position.z = centre.z;
        particle.position.y = height;
        float radius = random_fraction() * 0.3F + 0.5F;
        float angle = random_fraction() * TURN_RADIANS;
        particle.position.x += cos(angle) * radius;
        outward.x = particle.position.x - centre.x;
        particle.position.z += sin(angle) * radius;
        outward.z = particle.position.z - centre.z;
        outward.y = 0.0F;
        particle.life = rand() % 10 + life;
        particle.fall = -0.64F;
        vector_normalize(&outward, &outward);
        vector_scale(&outward, &outward, 0.42F);
        outward.y = -0.09F;
        vector_copy3(&particle.velocity, &outward);
        vector_set(&particle.velocity_scale, 0.95F, 0.95F, 0.95F, 1.0F);
        vector_set(&particle.size, 3.0F, 3.0F, 3.0F,
                   random_fraction() * 0.6F + 2.2F);
        particle.holds_nodes = 1;
        particle.nodes[0] = node_add(particle.model->file,
                                     &particle.model->nodes, particle.mesh);
        particle.node_count = 1;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 80);
        particle_emit(meshes_outward_puffs_particles, &particle, &spread.x);
    }
}

void effect_arw03_blast_emit_drift(Unit *unit, Model *model, float scale)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    Vector toward;
    toward.x = camera.position.x - unit->position[0];
    toward.y = camera.position.y - unit->position[1];
    toward.z = camera.position.z - unit->position[2];
    vector_set_length(&toward, &toward, 0.2F);
    Vector centre;
    vector_add(&centre, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.unit = unit;
    particle.kind = EFFECT_ARW03_BLAST;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
    particle.fall = -0.0001F;
    // @hack redundant: color here, and alpha and fades_near below, stored as
    // particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 0;
    particle.mesh = 25;
    Vector spread;
    vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
    for (int i = 0; i < 3; i++) {
        particle.life = rand() % 10 + 60;
        float size = (random_fraction() * 0.7F + 1.7F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * (scale * 4.8F);
        offset.y = (random_fraction() - 0.5F) * (scale * 4.8F);
        offset.z = (random_fraction() - 0.5F) * (scale * 4.8F);
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 80);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, scale * 0.008F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_arw03_blast_emit_scatter(Unit *unit, Model *model, float scale)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    Vector toward;
    toward.x = camera.position.x - unit->position[0];
    toward.y = camera.position.y - unit->position[1];
    toward.z = camera.position.z - unit->position[2];
    vector_set_length(&toward, &toward, 0.2F);
    Vector centre;
    vector_add(&centre, &unit->positions[0], &toward);
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.1F;
    particle.kind = EFFECT_ARW03_BLAST;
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
    for (int i = 0; i < 6; i++) {
        particle.mesh = rand() % 2 + 23;
        particle.life = rand() % 8 + 45;
        float size = (random_fraction() * 0.5F + 1.0F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * (scale * 1.8F);
        offset.y = (random_fraction() - 0.5F) * (scale * 1.8F);
        offset.z = (random_fraction() - 0.5F) * (scale * 1.8F);
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, scale * 0.04F);
        vector_copy3(&particle.velocity, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
    }
}

void effect_arw03_blast_emit_burst(Unit *unit, Model *model, float scale)
{
    Vector toward;
    toward.x = camera.position.x - unit->position[0];
    toward.y = camera.position.y - unit->position[1];
    toward.z = camera.position.z - unit->position[2];
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector centre;
    vector_add(&centre, &unit->positions[0], &offset);
    Particle particle;
    particle_reset(&particle);
    particle.model = model;
    particle.kind = EFFECT_ARW03_BLAST;
    particle.unit = unit;
    // @hack redundant: color here, and alpha and fades_near below, stored as
    // particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.buffered = 1;
    particle.tied_to_unit = 0;
    spread.w = 1.0F;
    for (int i = 0; i < 2; i++) {
        offset.x = (random_fraction() - 0.5F) * (scale * 1.65F);
        offset.y = (random_fraction() - 0.5F) * (scale * 1.65F);
        offset.z = (random_fraction() - 0.5F) * (scale * 1.65F);
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, scale * 0.018F);
        vector_copy3(&particle.velocity, &offset);
        particle.fall = 0.01F;
        particle.mesh = 21;
        particle.life = rand() % 8 + 36;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float size = (random_fraction() * 0.5F + 0.8F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 20;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.1F, size + 0.1F, size + 0.1F, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 26;
        particle.life = rand() % 6 + 32;
        particle.angles.z = 0.0F;
        size = (random_fraction() * 0.6F + 1.4F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        particle.mesh = 22;
        for (int j = 0; j < 2; j++) {
            particle.life = rand() % 6 + 26;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            // @hack redundant: neither particle_step_mesh_growth nor
            // particle_list_queue_meshes reads vars[0], set here to scale * 4
            size = scale * 4.0F;
            vector_set(&particle.vars[0], size, size, size, 0.0F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}

void effect_swat_emit_burst(Unit *unit, Unit *other)
{
    Model *model = other->model;
    Vector toward;
    toward.x = camera.position.x - unit->position[0];
    toward.y = camera.position.y - unit->position[1];
    toward.z = camera.position.z - unit->position[2];
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector centre;
    vector_add(&centre, &unit->positions[0], &offset);
    Particle particle;
    particle_reset(&particle);
    particle.unit = other;
    particle.model = model;
    particle.kind = EFFECT_SWAT;
    // @hack redundant: color here, and alpha, fades_near and tied_to_unit
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    spread.w = 1.0F;
    for (int i = 0; i < 2; i++) {
        int j;
        offset.x = (random_fraction() - 0.5F) * 0.7F;
        offset.y = (random_fraction() - 0.5F) * 0.7F;
        offset.z = (random_fraction() - 0.5F) * 0.7F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        particle.position.x = centre.x + offset.x;
        particle.position.y = centre.y + offset.y;
        particle.position.z = centre.z + offset.z;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.02F);
        particle.velocity.x = offset.x;
        particle.velocity.y = offset.y;
        particle.velocity.z = offset.z;
        particle.fall = 0.03F;
        particle.mesh = 24;
        particle.life = rand() % 8 + 32;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float size = random_fraction() * 0.25F + 0.5F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 23;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.05F, size + 0.05F, size + 0.05F,
                   0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 31;
        particle.life = rand() % 5 + 24;
        particle.angles.z = 0.0F;
        size = random_fraction() * 0.5F + 1.0F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        for (j = 0; j < 2; j++) {
            particle.mesh = rand() % 3 + 27;
            particle.fall = 0.05F;
            particle.life = rand() % 10 + 45;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            // @hack redundant: neither particle_step_mesh_growth nor
            // particle_list_queue_meshes reads vars[0], set here and below
            vector_set(&particle.vars[0], 1.0F, 1.0F, 1.0F, 0.0F);
            vector_scale(&particle.velocity, &particle.velocity, 1.5F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        for (j = 0; j < 2; j++) {
            particle.mesh = (rand() & 1) + 25;
            particle.life = rand() % 8 + 22;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            size = random_fraction() * 0.8F + 2.2F;
            vector_set(&particle.vars[0], size, size, size, 0.0F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}

void effect_army_emit_burst(Unit *unit, Unit *other, const float *point)
{
    Model *model = other->model;
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, point);
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector centre;
    floats3_add(&centre.x, point, &offset.x);
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_ARMY;
    particle.unit = other;
    // @hack redundant: color here, and alpha, fades_near and tied_to_unit
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    particle.velocity_scale.x = 0.95F;
    particle.velocity_scale.y = 0.95F;
    particle.velocity_scale.z = 0.95F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    spread.w = 1.0F;
    particle.velocity_scale.w = 1.0F;
    for (int i = 0; i < 2; i++) {
        offset.y = random_fraction() * 0.2F;
        offset.x = (random_fraction() - 0.5F) * offset.y * 3.0F;
        offset.z = (random_fraction() - 0.5F) * offset.y * 3.0F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.06F);
        vector_copy3(&particle.velocity, &offset);
        particle.mesh = 35;
        particle.fall = -0.06F;
        particle.life = rand() % 10 + 30;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = random_fraction() * (HALF_TURN_RADIANS / 120);
        float size = random_fraction() * 0.4F + 0.8F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 34;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        size += 0.02F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 38;
        particle.life = rand() % 6 + 22;
        particle.angles.z = 0.0F;
        // @hack redundant: size set again to the value it holds
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 33;
        particle.life = rand() % 10 + 45;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.3F, size + 0.3F, size + 0.3F, 0.0F);
        vector_scale(&offset, &toward, -0.03F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.spin.z = 0.0F;
        vector_set(&spread, 1.0F, 0.0F, 1.0F, 0.0F);
        particle.mesh = rand() % 3 + 30;
        particle.fall = 0.06F;
        particle.life = rand() % 10 + 55;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        // @hack redundant: vars[0] set here and below, though neither
        // particle_step_mesh_growth nor particle_list_queue_meshes reads it
        vector_set(&particle.vars[0], 1.5F, 1.5F, 1.5F, 0.0F);
        vector_scale(&particle.velocity, &particle.velocity, 1.2F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        vector_scale(&offset, &toward, 0.03F);
        vector_add(&particle.position, &particle.position, &offset);
        for (int j = 0; j < 2; j++) {
            particle.mesh = (rand() & 1) + 36;
            particle.life = rand() % 8 + 15;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            float vars_size = random_fraction() + 1.5F;
            vector_set(&particle.vars[0], vars_size, vars_size, vars_size,
                       0.0F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}

void effect_truck_shot_emit_burst(Unit *unit, Unit *other, const float *point)
{
    Model *model = other->model;
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, point);
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector centre;
    floats3_add(&centre.x, point, &offset.x);
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_TRUCK_SHOT;
    particle.unit = other;
    // @hack redundant: color here, and alpha, fades_near and tied_to_unit
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    particle.velocity_scale.x = 0.95F;
    particle.velocity_scale.y = 0.95F;
    particle.velocity_scale.z = 0.95F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 1;
    spread.w = 1.0F;
    particle.velocity_scale.w = 1.0F;
    for (int i = 0; i < 2; i++) {
        offset.y = random_fraction() * 0.2F;
        offset.x = (random_fraction() - 0.5F) * offset.y * 3.0F;
        offset.z = (random_fraction() - 0.5F) * offset.y * 3.0F;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.06F);
        vector_copy3(&particle.velocity, &offset);
        particle.mesh = 17;
        particle.fall = -0.06F;
        particle.life = rand() % 10 + 30;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = random_fraction() * (HALF_TURN_RADIANS / 120);
        float size = random_fraction() * 0.4F + 0.8F;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 16;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        size += 0.02F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 20;
        particle.life = rand() % 5 + 15;
        particle.angles.z = 0.0F;
        // @hack redundant: size set again to the value it holds
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 15;
        particle.life = rand() % 10 + 50;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.3F, size + 0.3F, size + 0.3F, 0.0F);
        vector_scale(&offset, &toward, -0.03F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.spin.z = 0.0F;
        vector_set(&spread, 1.0F, 0.0F, 1.0F, 0.0F);
        particle.mesh = rand() % 3 + 12;
        particle.fall = 0.06F;
        particle.life = rand() % 10 + 55;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        // @hack redundant: vars[0] set here and below, though neither
        // particle_step_mesh_growth nor particle_list_queue_meshes reads it
        vector_set(&particle.vars[0], 1.5F, 1.5F, 1.5F, 0.0F);
        vector_scale(&particle.velocity, &particle.velocity, 1.2F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        vector_scale(&offset, &toward, 0.03F);
        vector_add(&particle.position, &particle.position, &offset);
        for (int j = 0; j < 2; j++) {
            particle.mesh = (rand() & 1) + 18;
            particle.life = rand() % 8 + 10;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            float vars_size = random_fraction() + 1.5F;
            vector_set(&particle.vars[0], vars_size, vars_size, vars_size,
                       0.0F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}

void effect_aruma_emit_burst(Unit *unit, Unit *other, short variant)
{
    float scale = 1.0F;
    Model *model = other->model;
    int first_meshes[2] = {113, 117};
    int second_meshes[2] = {112, 116};
    int third_meshes[2] = {120, 124};
    int trio_meshes[2] = {116, 120};
    int pair_meshes[2] = {114, 118};
    int index;
    switch (variant) {
    case EFFECT_ARUMA_BALL_BURST:
    case EFFECT_ARUMA_LASER_BURST:
        index = 0;
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST:
        index = 1;
        break;
    default:
        return;
    }
    float scatter;
    float speed_least;
    float speed_spread;
    int first_life;
    int third_life;
    int pair_life;
    int trio_life;
    switch (variant) {
    case EFFECT_ARUMA_BALL_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST:
        scatter = 0.3F;
        speed_least = 0.042F;
        speed_spread = 0.014F;
        first_life = 20;
        third_life = 12;
        pair_life = 16;
        trio_life = 40;
        break;
    case EFFECT_ARUMA_LASER_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST:
        scatter = 0.12F;
        scale = 0.6F;
        speed_least = 0.024F;
        speed_spread = 0.008F;
        first_life = 18;
        third_life = 10;
        pair_life = 14;
        trio_life = 32;
        break;
    }
    Vector toward;
    toward.x = camera.position.x - unit->position[0];
    toward.y = camera.position.y - unit->position[1];
    toward.z = camera.position.z - unit->position[2];
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector centre;
    vector_add(&centre, &unit->positions[0], &offset);
    Particle particle;
    particle_reset(&particle);
    particle.unit = other;
    particle.model = model;
    // @hack redundant: velocity_scale set here and its w below, which the
    // loop sets again before the first emit
    particle.velocity_scale.x = 0.95F;
    particle.velocity_scale.y = 0.95F;
    particle.velocity_scale.z = 0.95F;
    particle.variant = variant;
    particle.kind = EFFECT_ARUMA;
    // @hack redundant: color here, and alpha and fades_near below, stored as
    // particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    particle.tied_to_unit = 0;
    particle.velocity_scale.w = 1.0F;
    for (int i = 0; i < 3; i++) {
        offset.x = (random_fraction() - 0.5F) * scatter;
        offset.y = (random_fraction() - 0.5F) * scatter;
        offset.z = (random_fraction() - 0.5F) * scatter;
        matrix_transform_point(&unit->matrices[0], &offset.x, &offset.x);
        vector_add(&particle.position, &centre, &offset);
        float speed = random_fraction() * speed_spread + speed_least;
        vector_normalize(&offset, &offset);
        vector_scale(&particle.velocity, &offset, speed);
        vector_set(&particle.velocity_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        Vector spread;
        vector_set_xyz(&spread, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        particle.mesh = first_meshes[index];
        particle.life = rand() % 6 + first_life;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 20);
        float size = (random_fraction() * 0.25F + 0.5F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = second_meshes[index];
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.05F, size + 0.05F, size + 0.05F,
                   0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = third_meshes[index];
        particle.life = rand() % 4 + third_life;
        particle.angles.z = 0.0F;
        particle.spin.z = 0.0F;
        size = (random_fraction() * 0.5F + 1.0F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        for (int j = 0; j < 3; j++) {
            particle.mesh = (rand() & 1) + pair_meshes[index];
            particle.life = rand() % 5 + pair_life;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            float vars_size = (random_fraction() * 0.8F + 2.2F) * scale;
            // @hack redundant: neither particle_step_mesh_growth nor
            // particle_list_queue_meshes reads vars[0], set here and below
            vector_set(&particle.vars[0], vars_size, vars_size, vars_size,
                       0.0F);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
        vector_set(&particle.velocity_scale, 0.97F, 0.97F, 0.97F, 1.0F);
        vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
        for (int j = 0; j < 3; j++) {
            particle.mesh = rand() % 3 + trio_meshes[index];
            particle.fall = 0.25F;
            particle.life = rand() % 8 + trio_life;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            vector_set(&particle.vars[0], 4.0F, 4.0F, 4.0F, 0.0F);
            offset.x = (random_fraction() - 0.5F) * scatter;
            offset.y = random_fraction() * scatter;
            offset.z = (random_fraction() - 0.5F) * scatter;
            vector_set_length(&particle.velocity, &offset, speed);
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}
