// the emitters of EFFECT_BLAST_SPARKS, EFFECT_RISING_PUFFS, EFFECT_ARROW_HIT,
// EFFECT_TRACER, EFFECT_GUNSHOT, EFFECT_BLOOD, EFFECT_BROKEN_PIECE,
// EFFECT_SPLASH, EFFECT_WATER_ENTRY, EFFECT_DOWNWASH, EFFECT_REAR_JETS,
// EFFECT_FRONT_JETS, EFFECT_HELI and EFFECT_ARMY

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "file/loaded.h"
#include "item/unit.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "render/vertex.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "particle/emit_6c_ab/values.inc"

// the least climbs vector_random_cone takes here. CONE_NONE keeps its point on
// the direction, and CONE_EIGHTH within an eighth of a turn of it
#define CONE_NONE QUARTER_TURN_RADIANS
#define CONE_EIGHTH (HALF_TURN_RADIANS / 4)
// the fastest spin about z of EFFECT_REAR_JETS, EFFECT_HELI and EFFECT_ARMY, in
// radians a step
#define SPIN_MOST (HALF_TURN_RADIANS / 60)

// effect_rear_jets_emit throws from this point and from its mirror in x
Vector effect_rear_jets_point = {
#include "particle/emit_6c_ab/effect_rear_jets_point.inc"
};

// effect_front_jets_emit throws from this point and from its mirror in x
Vector effect_front_jets_point = {
#include "particle/emit_6c_ab/effect_front_jets_point.inc"
};

// the point in the unit's space where effect_gunshot_emit's particle starts
Vector effect_gunshot_point = {
#include "particle/emit_6c_ab/effect_gunshot_point.inc"
};

Vector unread_424080 = {
#include "particle/emit_6c_ab/unread_424080.inc"
};

// what effect_blast_sparks_emit scales its sparks and embers by, and the
// sparks' velocity_scale
float effect_blast_sparks_spark_size = EFFECT_BLAST_SPARKS_SPARK_SIZE_INITIAL;
float effect_blast_sparks_spark_speed = EFFECT_BLAST_SPARKS_SPARK_SPEED_INITIAL;
float effect_blast_sparks_ember_speed = EFFECT_BLAST_SPARKS_EMBER_SPEED_INITIAL;
float effect_blast_sparks_velocity_scale =
    EFFECT_BLAST_SPARKS_VELOCITY_SCALE_INITIAL;

// an opaque red in effect_colors' form
float unread_424350[4] = {
#include "particle/emit_6c_ab/unread_424350.inc"
};

void effect_blast_sparks_emit(Particle *particle)
{
    Unit *unit = particle->unit;
    EffectGunshotRecord *record =
        (EffectGunshotRecord *)unit_effect_record(unit, EFFECT_GUNSHOT);
    if (!record) {
        return;
    }
    ParticleList *list = record->blast_sparks;
    if (!list) {
        return;
    }
    particle->model = unit->model;
    // nothing here goes onto this list
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
    particle->fall = -0.001F;
    particle->faces_camera = 1;
    // @hack redundant: model stored again as it stands
    particle->model = particle->unit->model;
    particle->meshes = 0;
    particle->tied_to_unit = 1;
    particle->tinted = 1;
    particle->sets_states = 1;
    particle->node_count = 1;
    particle->peak_alpha = 1.0F;
    matrix_copy_inline(&particle->node_matrices[0], &matrix_base);
    vector_set(&particle->velocity_scale, effect_blast_sparks_velocity_scale,
               effect_blast_sparks_velocity_scale,
               effect_blast_sparks_velocity_scale, 1.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &particle->unit->matrices[0]);
    floats3_copy(&matrix._41, particle->unit->position);
    Vector origin;
    point_transform_inline(&origin.x, &effect_muzzle_point.x, &matrix);
    Vector direction;
    point_transform_inline(&direction.x, &axis_x.x,
                           &particle->unit->matrices[0]);
    vector_set_length(&direction, &direction, -0.5F);
    for (int i = 0; i < 15; i++) {
        Vector out;
        if (i < 11) {
            vector_random_cone(&out, &direction, 0.5F, CONE_NONE);
            vector_scale(&out, &out, random_fraction() * 2.0F);
            vector_copy3(&particle->position, &origin);
            vector_scale(&particle->velocity, &out,
                         effect_blast_sparks_spark_speed);
            float size = (random_fraction() * 0.6F + 0.8F) * 1.3F;
            particle->mesh = 18;
            particle->blend = BLEND_MODE_ALPHA;
            particle->color = color_pack(effect_colors[2]);
            vector_set(&particle->size, effect_blast_sparks_spark_size * size,
                       effect_blast_sparks_spark_size * size,
                       effect_blast_sparks_spark_size * size, 1.0F);
        } else {
            vector_random_cone(&out, &direction, 0.5F, CONE_EIGHTH);
            vector_scale(&out, &out, random_fraction() * 0.6F + 0.4F);
            vector_copy3(&particle->position, &origin);
            vector_scale(&particle->velocity, &out,
                         effect_blast_sparks_spark_speed);
            float size = (random_fraction() * 0.6F + 0.8F) * 1.2F;
            vector_set(&particle->size, effect_blast_sparks_spark_size * size,
                       effect_blast_sparks_spark_size * size,
                       effect_blast_sparks_spark_size * size, 1.0F);
            Vector ahead;
            vector_scale(&ahead, &particle->velocity, 4.0F);
            vector_add(&particle->position, &particle->position, &ahead);
            particle->mesh = 21;
            particle->blend = BLEND_MODE_ADD_ALPHA;
            particle->color = 0xffff0000;
        }
        particle->holds_nodes = 1;
        particle->nodes[0] =
            node_add(particle->unit->model->file, &particle->unit->model->nodes,
                     particle->mesh);
        particle->life = rand() % 10 + 28;
        particle_emit(list, particle, &spread.x);
    }
    particle->fall = 0.09F;
    particle->kind = EFFECT_GUN_EMBER;
    particle->mesh = 20;
    particle->life = 8;
    particle->nodes[0] = 0;
    particle->holds_nodes = 0;
    vector_set(&particle->velocity_scale, 1.0F, 1.0F, 1.0F, 1.0F);
    for (int i = 0; i < 15; i++) {
        Vector out;
        vector_random_cone(&out, &direction, 0.9F, CONE_NONE);
        vector_scale(&out, &out, random_fraction() * 2.0F);
        vector_copy3(&particle->position, &origin);
        vector_scale(&particle->velocity, &out,
                     effect_blast_sparks_ember_speed);
        particle->blend = BLEND_MODE_ALPHA;
        particle->color = color_pack(effect_colors[2]);
        float size = random_fraction() * 0.4F + 0.1F;
        vector_set(&particle->size, size, size, size, 1.0F);
        particle_emit(list, particle, &spread.x);
    }
}

void effect_blast_sparks_emit_from_effect(Effect *effect)
{
    Vector point;
    vector_set(&point, EFFECT_ARMY_GUN_POINT_X, EFFECT_ARMY_GUN_POINT_Y,
               EFFECT_ARMY_GUN_POINT_Z, 1.0F);
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    particle.kind = effect->kind;
    particle.unit = effect->unit;
    particle.model = particle.unit->model;
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
    particle.fall = -0.001F;
    particle.faces_camera = 1;
    particle.meshes = 0;
    particle.tied_to_unit = 1;
    particle.tinted = 1;
    particle.sets_states = 1;
    particle.node_count = 1;
    // @hack redundant: unk_1f4 set, which its step and its draw never read
    particle.unk_1f4 = 1.0F;
    matrix_copy_inline(&particle.node_matrices[0], &matrix_base);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&particle.velocity_scale, 0.99F, 0.99F, 0.99F, 1.0F);
    matrix_load_at(&particle.unit->matrices[0], particle.unit->position);
    matrix_product(&matrix_current, &particle.unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector origin;
    point_transform_inline(&origin.x, &point.x, &matrix_current);
    // @bug logic: transforming axis_x as a point adds part 0's world position
    // to it. far from the origin, that throws the particles toward the origin.
    // only near it do they fly back along the axis
    Vector direction;
    point_transform_inline(&direction.x, &axis_x.x, &matrix_current);
    vector_set_length(&direction, &direction, -0.5F);
    for (int i = 0; i < 15; i++) {
        Vector out;
        if (i < 11) {
            vector_random_cone(&out, &direction, 0.5F, CONE_NONE);
            vector_scale(&out, &out, random_fraction() * 2.0F);
            vector_copy3(&particle.position, &origin);
            vector_scale(&particle.velocity, &out, 0.065F);
            float size = (random_fraction() * 0.6F + 0.8F) * 1.3F;
            particle.mesh = 21;
            particle.blend = BLEND_MODE_ALPHA;
            particle.color = color_pack(effect_colors[2]);
            vector_set(&particle.size, size * 1.5F, size * 1.5F, size * 1.5F,
                       1.0F);
        } else {
            vector_random_cone(&out, &direction, 0.5F, CONE_EIGHTH);
            vector_scale(&out, &out, random_fraction() * 0.6F + 0.4F);
            vector_copy3(&particle.position, &origin);
            vector_scale(&particle.velocity, &out, 0.065F);
            float size = (random_fraction() * 0.6F + 0.8F) * 1.2F;
            vector_set(&particle.size, size * 1.5F, size * 1.5F, size * 1.5F,
                       1.0F);
            Vector ahead;
            vector_scale(&ahead, &particle.velocity, 4.0F);
            vector_add(&particle.position, &particle.position, &ahead);
            particle.mesh = 25;
            particle.blend = BLEND_MODE_ADD_ALPHA;
            particle.color = 0xffff0000;
        }
        particle.holds_nodes = 1;
        particle.nodes[0] = model_node_add(particle.unit->model, particle.mesh);
        particle.life = rand() % 10 + 28;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
    particle.fall = 0.09F;
    vector_set(&particle.velocity_scale, 1.0F, 1.0F, 1.0F, 1.0F);
    particle.kind = EFFECT_GUN_EMBER;
    particle.mesh = 24;
    particle.life = 8;
    particle.nodes[0] = 0;
    particle.holds_nodes = 0;
    for (int i = 0; i < 15; i++) {
        Vector out;
        vector_random_cone(&out, &direction, 0.9F, CONE_NONE);
        vector_scale(&out, &out, random_fraction() * 2.0F);
        vector_copy3(&particle.position, &origin);
        vector_scale(&particle.velocity, &out, 0.2F);
        particle.blend = BLEND_MODE_ALPHA;
        particle.color = color_pack(effect_colors[2]);
        float size = random_fraction() * 0.4F + 0.1F;
        vector_set(&particle.size, size, size, size, 1.0F);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_rising_puffs_emit(Particle *particle)
{
    vector_set(&particle->velocity, 0.0F, 0.004F, 0.0F, 1.0F);
    particle->life = 30;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.001F;
    particle->model = fade_drag_particles->model;
    particle->meshes = fade_drag_particles->meshes;
    Vector centre;
    vector_copy3(&centre, &particle->position);
    vector_set(&particle->size, 2.5F, 2.5F, 2.5F, 0.0F);
    particle->mesh = fade_drag_particles->meshes->first;
    Vector spread;
    vector_set(&spread, 3.0F, 3.0F, 3.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        particle->position.x = random_around(centre.x, 0.2F);
        particle->position.y = random_around(centre.y, 0.2F);
        particle->position.z = random_around(centre.z, 0.2F);
        particle_emit(fade_drag_particles, particle, &spread.x);
        particle->effect_unit = 0;
        particle->lease = -1;
    }
}

void effect_arrow_hit_emit(Particle *particle, Unit *unit)
{
    // @hack redundant: each pass replaces all three velocity components
    vector_set(&particle->velocity, 0.01F, 0.004F, 0.01F, 1.0F);
    particle->life = 20;
    particle->color = color_pack(effect_colors[4]);
    particle->fall = -0.001F;
    particle->model = fade_drag_particles->model;
    particle->meshes = fade_drag_particles->meshes;
    vector_set(&particle->velocity_scale, 0.92F, 0.92F, 0.92F, 1.0F);
    vector_set(&particle->size, 2.0F, 2.0F, 2.0F, 0.0F);
    particle->mesh = fade_drag_particles->meshes->first;
    Vector spread;
    vector_set(&spread, 3.0F, 3.0F, 3.0F, 1.0F);
    for (int i = 0; i < 12; i++) {
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 2.0F;
        offset.y = random_fraction();
        offset.z = (rand() * (1.0F / (RAND_MAX + 1)) - 0.5F) * 2.0F;
        vector_scale(&offset, &offset, 0.2F);
        floats3_add(&particle->position.x, unit->position, &offset.x);
        particle->position.y -= 0.1F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.02F);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(fade_drag_particles, particle, &spread.x);
    }
}

void effect_tracer_emit(Unit *unit)
{
    if (unit->family != UNIT_ITEM) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_TRACER;
    // @hack redundant: unit stored as particle_reset leaves it
    particle.unit = 0;
    if (unit->kind == ITEM_BULLT_02 || unit->kind == ITEM_BULLT_08) {
        Unit *carrier = item_unit_carrier_or_owner(unit);
        Vector bullt_02_start;
        vector_set(&bullt_02_start, 0.0F, 0.0F, 3.1F, 0.0F);
        Vector bullt_08_start;
        vector_set(&bullt_08_start, 0.0F, 0.1F, 1.6F, 0.0F);
        Vector bullt_11_start;
        vector_set(&bullt_11_start, 0.0F, 0.08F, 1.4F, 0.0F);
        if (!carrier) {
            return;
        }
        matrix_load_at(&carrier->matrices[0], carrier->position);
        if (unit->kind == ITEM_BULLT_02) {
            matrix_product(&matrix_current,
                           &carrier->matrices[UNIT_OWN_MATRICES + 1],
                           &matrix_current);
            matrix_current_transform_point(&particle.position.x,
                                           &bullt_02_start.x);
        } else if (unit->kind == ITEM_BULLT_08) {
            matrix_product(&matrix_current,
                           &carrier->matrices[UNIT_OWN_MATRICES + 1],
                           &matrix_current);
            matrix_current_transform_point(&particle.position.x,
                                           &bullt_08_start.x);
        }
        // @bug logic: the outer test only admits ITEM_BULLT_02 and
        // ITEM_BULLT_08, making this and the last branch unreachable. the
        // ITEM_BULLT_11 tracer moves from the bullet position two steps ago
        // instead of staying at part 0 of the carrier
        else if (unit->kind == ITEM_BULLT_11) {
            matrix_multiply(&carrier->matrices[UNIT_OWN_MATRICES]);
            matrix_current_transform_point(&particle.position.x,
                                           &bullt_11_start.x);
        } else {
            floats3_copy(&particle.position.x, unit->position);
        }
        vector_copy3(&particle.velocity, &vector_zero);
        particle.life = 30;
        particle.trail_count = 3;
    } else {
        vector_copy3(&particle.position, &unit->positions[2]);
        vector_set_length(&particle.velocity, &unit->velocities[1], 2.0F);
        particle.life = 30;
        particle.trail_count = 3;
        if (unit->kind == ITEM_BULLT_10 || unit->kind == ITEM_M_BLT_10) {
            Unit *carrier = item_unit_carrier_or_owner(unit);
            Vector start;
            vector_set(&start, 0.25F, 0.06F, 1.5F, 0.0F);
            if (!carrier) {
                return;
            }
            int corner = rand() % 4;
            particle.start_corner = corner; // nothing reads it
            if (corner == 1 || corner == 2) {
                start.x *= -1.0F;
            }
            if (corner == 2 || corner == 3) {
                start.y = -0.38F;
            }
            matrix_load_at(&carrier->matrices[0], carrier->position);
            matrix_product(&matrix_current,
                           &carrier->matrices[UNIT_OWN_MATRICES + 2],
                           &matrix_current);
            matrix_current_transform_point(&particle.position.x, &start.x);
        }
    }
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    particle.color = color_pack(effect_colors[15]);
    particle.fall = 0.0F;
    particle.tied_to_unit = 0;
    particle.model = effect_tracer_strips->model;
    particle.meshes = effect_tracer_strips->meshes;
    particle.unit = unit;
    particle.burst_move_seen = 0;
    for (int i = 0; i < particle.trail_count; i++) {
        vector_copy3(&particle.trail[i], &particle.position);
    }
    particle_emit(effect_tracer_strips, &particle, &spread.x);
}

// the particle's fastest spins about z and y, in radians a step
#define EFFECT_GUNSHOT_SPIN_Z_MOST (HALF_TURN_RADIANS / 16)
#define EFFECT_GUNSHOT_SPIN_Y_MOST (HALF_TURN_RADIANS / 8)

void effect_gunshot_emit(Particle *particle, Unit *unit)
{
    if (!unit || unit->family == UNIT_NO_FAMILY) {
        return;
    }
    EffectGunshotRecord *record =
        (EffectGunshotRecord *)unit_effect_record(unit, EFFECT_GUNSHOT);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    __declspec(align(16)) Matrix matrix;
    matrix_copy(&matrix, &unit->matrices[0]);
    floats3_copy(&matrix._41, unit->position);
    point_transform(&particle->position.x, &effect_gunshot_point.x, &matrix);
    particle->life = 60;
    particle->color = OPAQUE_WHITE;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->bounce = 0.55F;
    particle->fall = 0.3F;
    list->model = unit->model;
    list->wind = 0.0F;
    particle->mesh = effect_meshes[EFFECT_SHELL_CASING].first;
    particle->model = unit->model;
    particle->meshes = list->meshes;
    particle->holds_nodes = 1;
    particle->node_count = 1;
    particle->sizes_nodes = 1;
    Vector point;
    vector_copy3(&point, &effect_muzzle_point);
    point_transform(&point.x, &point.x, &unit->matrices[0]);
    vector_normalize(&point, &point);
    float tilt;
    float turn;
    vector_turn_and_tilt(&axis_y, &point, &tilt, &turn);
    particle->angles.y = turn;
    for (int i = 0; i < 1; i++) {
        Vector direction;
        direction.x = random_fraction() * 0.45F + 0.7F;
        direction.y = random_fraction() * 0.3F + 0.5F;
        direction.z = random_fraction() * 0.5F + 0.9F;
        matrix_transform_point(&unit->matrices[0], &direction.x, &direction.x);
        float speed = RANDOM_FRACTION() * 0.025F + 0.035F;
        vector_normalize(&direction, &direction);
        vector_scale(&direction, &direction, speed);
        vector_copy3(&particle->velocity, &direction);
        particle->spin.z = random_fraction() * EFFECT_GUNSHOT_SPIN_Z_MOST;
        particle->spin.y = random_fraction() * EFFECT_GUNSHOT_SPIN_Y_MOST;
        matrix_copy_inline(&particle->node_matrices[0], &matrix_base);
        particle->nodes[0] =
            node_add(unit->model->file, &unit->model->nodes, particle->mesh);
        particle_emit(list, particle, &spread.x);
    }
}

void effect_blood_emit(Particle *particle, Unit *unit)
{
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    particle->color = color_pack(effect_colors[0]);
    particle->fall = 0.1F;
    particle->kind = record->kind;
    particle->model = list->model;
    particle->meshes = list->meshes;
    particle->mesh = particle->meshes->first;
    vector_set(&particle->size, 0.7F, 0.7F, 0.7F, 0.0F);
    if (particle->effect_unit) {
        particle->life = PARTICLE_LIFE_UNTIL_REMOVED;
    } else {
        particle->life = particle->meshes->life;
    }
    for (int i = 0; i < 8; i++) {
        __declspec(align(16)) Matrix frame;
        matrix_copy_inline(&frame, &unit->matrices[0]);
        floats3_copy(&frame._41, &particle->position.x);
        // @hack redundant: tip set to axis_x, which the transform replaces
        Vector tip;
        tip.x = axis_x.x;
        tip.y = axis_x.y;
        tip.z = axis_x.z;
        matrix_rotate_z_radians_in(&frame, random_fraction() * TURN_RADIANS);
        matrix_rotate_y_radians_in(&frame,
                                   random_fraction() * HALF_TURN_RADIANS);
        point_transform_inline(&tip.x, &axis_x.x, &frame);
        vector_subtract(&particle->velocity, &tip, &unit->positions[0]);
        float speed = rand() / (RAND_MAX + 1.0F);
        speed *= 0.05F;
        speed += 0.05F;
        vector_set_length(&particle->velocity, &particle->velocity, speed);
        Vector spread;
        vector_scale(&spread, &particle->velocity, 10.0F);
        // @bug logic: tip is a world point, not the throw's direction. the turn
        // about the camera's z axis so depends on the particle's position as
        // well as its throw
        matrix_copy_inline(&frame, &camera_matrices.rotation);
        matrix_rotate_z_radians_in(&frame, -atan2f(tip.x, tip.y));
        float angles[3];
        matrix_angle_radians_xyz(angles, &frame);
        particle->angles.x = angles[0];
        particle->angles.y = angles[1];
        particle->angles.z = angles[2];
        particle_emit(list, particle, &spread.x);
        particle->effect_unit = 0;
        particle->life = particle->meshes->life;
    }
}

void effect_broken_piece_emit(Particle *particle, Unit *unit)
{
    Particle blood = {0};
    // @hack redundant: the test of nodes, an array, whose address is never
    // null
    ParticleList *bouncing = bounce_decal_particles;
    if (!bouncing || !particle->nodes) {
        return;
    }
    bouncing->wind = 0.0F;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    if (particle->nodes[1]) {
        floats3_copy(&particle->position.x, unit->position);
        // @hack spelling: a do-while sits behind two tests, of count
        // through a reference and of node_count. a for over node_count
        // could replace all three
        const short &count = particle->node_count;
        int i = 0;
        if (count && particle->node_count > 0) {
            do {
                int mesh_index = particle->nodes[i]->mesh_index;
                PartTreeEntry *entry =
                    model_tree_entry(unit->model, mesh_index);
                Mesh *mesh = model_file_mesh(unit->model->file, mesh_index);
                Matrix *matrix = &particle->node_matrices[i];
                matrix_copy(matrix,
                            &unit->matrices[UNIT_OWN_MATRICES + entry->parent]);
                // translate the part matrix by the mesh offset
                //
                // @hack spelling: read z first and advance a pointer along row
                // four. matrix_translate_xyz_in_grouped with y_first gives the
                // same translation
                float z = mesh->offset[2];
                float y = mesh->offset[1];
                float x = mesh->offset[0];
                float *m = matrix->m;
                float z0 = m[8] * z;
                m[12] = z0 + m[4] * y + m[0] * x + m[12];
                ++m;
                float x1 = m[0] * x;
                float row = (x1 + m[8] * z) + m[4] * y;
                m[12] = row + m[12];
                ++m;
                float z2 = m[8] * z;
                m[12] = z2 + m[0] * x + m[4] * y + m[12];
            } while (++i < particle->node_count);
        }
    } else {
        PartTreeEntry *entry =
            model_tree_entry(unit->model, particle->nodes[0]->mesh_index);
        floats3_copy(&particle->position.x, &unit->points[entry->parent].x);
        matrix_copy_inline(&particle->node_matrices[0], &matrix_base);
    }
    // @hack redundant: the test of unit, which the code above reads through
    const Matrix *turn = unit ? &unit->matrices[0] : &matrix_current;
    particle->angles.x =
        -atan2(turn->_32, sqrt(turn->_31 * turn->_31 + turn->_33 * turn->_33));
    particle->angles.y = atan2(turn->_31, turn->_33);
    particle->angles.z = atan2(turn->_12, turn->_22);
    vector_set(&particle->size, 1.0F, 1.0F, 1.0F, 1.0F);
    particle->bounce = 0.5F;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->model = unit->model;
    particle->visible = 1;
    particle->sizes_nodes = 1;
    particle_emit(bouncing, particle, &spread.x);
    if (unit->kind == CHAR_GUURU) {
        return;
    }
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    blood.color = color_pack(effect_colors[0]);
    blood.fall = 0.1F;
    blood.kind = record->kind;
    blood.model = list->model;
    blood.meshes = list->meshes;
    blood.mesh = blood.meshes->first;
    vector_set(&blood.size, 1.2F, 1.2F, 1.2F, 0.0F);
    vector_copy3(&blood.position, &unit->positions[0]);
    vector_copy3(&blood.velocity, &particle->velocity);
    blood.alpha = 1.0F;
    blood.life = PARTICLE_LIFE_UNTIL_REMOVED;
    blood.visible = 1;
    vector_scale(&spread, &blood.velocity, 10.0F);
    for (int i = 0; i < 20; i++) {
        particle_emit(list, &blood, &spread.x);
    }
}

void effect_splash_emit(Particle *particle, Unit *unit)
{
    meshes_splash_particles->wind = 0.0F;
    Vector point;
    vector_copy3(&point, &particle->position);
    point.y -= 0.05F;
    Vector up;
    // offset to the top along the volume's local y axis
    Vector to_top;
    volumes_kind_at_up_y(&point.x, &up, &to_top);
    // toward is the way back along the unit's last move
    Vector toward;
    vector_subtract(&toward, &unit->positions[1], &unit->positions[0]);
    // @bug arithmetic: the angle is measured from vertical. dividing by sine
    // overshoots the surface of an upright volume below 45 degrees and falls
    // short above 45. a zero angle gives infinite y and NaN x and z
    vector_set_length(&toward, &toward,
                      to_top.y / sinf(vector_angle_radians(&toward, &to_top)));
    vector_add(&point, &point, &toward);
    vector_copy3(&particle->position, &point);
    particle->color = color_pack(effect_colors[SPLASH_COLOR]);
    particle->fall = 0.0F;
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->kind = EFFECT_SPLASH;
    particle->life = meshes_splash_particles->meshes->life;
    particle->mesh = meshes_splash_particles->meshes->first;
    particle->model = meshes_splash_particles->model;
    particle->meshes = meshes_splash_particles->meshes;
    vector_set(&particle->size, 1.5F, 1.5F, 1.5F, 0.0F);
    particle_emit(meshes_splash_particles, particle, &spread.x);
    vector_set(&spread, 0.1F, 0.1F, 0.1F, 1.0F);
    particle->trail_count = 1;
    particle->life = 50;
    particle->color = color_pack(effect_colors[DROPS_COLOR]);
    particle->fall = 0.2F;
    particle->kind = EFFECT_WATER_DROPS;
    particle->model = default_points->model;
    particle->meshes = default_points->meshes;
    for (int i = 0; i < 12; i++) {
        Vector offset;
        offset.x = random_fraction() - 0.5F;
        offset.y = random_fraction();
        offset.z = random_fraction() - 0.5F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.07F);
        vector_copy3(&particle->velocity, &offset);
        particle_emit(default_points, particle, &spread.x);
    }
}

// minimum cone climbs in radians. the splash stays within 20 degrees of toward
// and the spray within 10 degrees of y
#define SPLASH_CONE 1.2217305F
#define SPRAY_CONE 1.3962635F
#define SPLASH_SOUND 0x1a

void effect_water_entry_emit(Unit *unit)
{
    Particle particle;
    particle_reset(&particle);
    const Vector *position = &unit->positions[0];
    particle.unit = unit;
    vector_copy3(&particle.position, position);
    particle.kind = EFFECT_SPLASH;
    Vector point;
    vector_copy3(&point, &particle.position);
    point.y -= 0.03F;
    Vector up;
    Vector to_top;
    volumes_kind_at_up_y(&point.x, &up, &to_top);
    Vector toward;
    vector_subtract(&toward, &unit->positions[1], position);
    // @hack redundant: a mention of toward.x that reads nothing
    (void)toward.x;
    // @bug arithmetic: as in effect_splash_emit, the angle is measured from the
    // vertical. this division uses sine where the projection needs cosine
    vector_set_length(&toward, &toward,
                      to_top.y / sinf(vector_angle_radians(&toward, &to_top)));
    vector_add(&point, &point, &toward);
    vector_copy3(&particle.position, &point);
    particle.fall = 0.1F;
    particle.color = OPAQUE_WHITE;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    // @hack redundant: here and for the twenty below, kind set as it stands
    particle.kind = EFFECT_SPLASH;
    particle.life = meshes_splash_particles->meshes->life;
    particle.mesh = meshes_splash_particles->meshes->first;
    particle.model = meshes_splash_particles->model;
    particle.meshes = meshes_splash_particles->meshes;
    vector_set(&particle.size, 2.5F, 2.5F, 2.5F, 0.0F);
    particle_emit(meshes_splash_particles, &particle, &spread.x);
    vector_set(&spread, 0.1F, 0.1F, 0.1F, 1.0F);
    particle.trail_count = 1;
    particle.color = D3DCOLOR_ARGB(
        (int)effect_colors[DROPS_COLOR][3], (int)effect_colors[DROPS_COLOR][0],
        (int)effect_colors[DROPS_COLOR][1], (int)effect_colors[DROPS_COLOR][2]);
    particle.fall = 0.2F;
    particle.kind = EFFECT_SPLASH;
    particle.model = default_points->model;
    particle.meshes = default_points->meshes;
    vector_set(&particle.size, 1.5F, 1.5F, 1.5F, 0.0F);
    vector_normalize(&toward, &toward);
    Vector velocity;
    for (int i = 0; i < 20; i++) {
        float speed = RANDOM_FRACTION() * 0.06F + 0.05F;
        vector_random_cone(&velocity, &toward, 1.0F, SPLASH_CONE);
        // toward leads back along the unit's move. a half turn about y throws
        // the drops up and on the way the unit was going
        matrix_load_base();
        matrix_rotate_y_radians(HALF_TURN_RADIANS);
        matrix_current_transform_direction_in_place(&velocity.x);
        vector_scale(&velocity, &velocity, speed);
        vector_copy3(&particle.velocity, &velocity);
        particle.life = rand() % 10 + 50;
        particle_emit(default_points, &particle, &spread.x);
    }
    particle.alpha = 0.5F;
    // @hack redundant: size stored again as it stands
    vector_set(&particle.size, 1.5F, 1.5F, 1.5F, 0.0F);
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.kind = EFFECT_WATER_DROPS;
    particle.meshes = 0;
    particle.mesh = 77;
    particle.faces_camera = 1;
    for (int i = 0; i < 10; i++) {
        float speed = RANDOM_FRACTION() * 0.04F + 0.03F;
        vector_random_cone(&velocity, &axis_y, 1.0F, SPRAY_CONE);
        matrix_load_base();
        matrix_rotate_y_radians(HALF_TURN_RADIANS);
        matrix_current_transform_direction_in_place(&velocity.x);
        vector_scale(&velocity, &velocity, speed);
        vector_copy3(&particle.velocity, &velocity);
        particle.life = rand() % 10 + 20;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
    particle.buffered = 1;
    particle.kind = EFFECT_WATER_RING;
    particle.meshes = grow_fade_particles->meshes;
    particle.mesh = particle.meshes->first;
    particle.life = particle.meshes->life;
    // @hack redundant: the effects model stored again as it stands
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.fall = 0.0F;
    particle.angles.y = QUARTER_TURN_RADIANS;
    particle.alpha = 1.0F;
    particle.faces_camera = 0;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle.size, 5.0F, 5.0F, 5.0F, 0.0F);
    particle_emit(grow_fade_particles, &particle, &spread.x);
    effect_sound(EFFECT_SPLASH, SPLASH_SOUND, position, SOUND_NO_UNIT, 0);
}

#define PROBE_DEPTH 20.0F // probe endpoint below the matrix origin
// the distance from the probe's start at which near would be 0
#define NEAR_ZERO_DISTANCE 20.0F

void effect_downwash_emit(Particle *particle, Unit *unit, const Matrix *matrix)
{
    // @hack redundant: offset's x, y and z, which the ring sets again
    Vector offset;
    vector_set(&offset, 0.0F, -1.0F, 0.0F, 0.0F);
    __declspec(align(16)) Matrix frame;
    if (!matrix) {
        if (!unit) {
            return;
        }
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_get(&frame);
    } else {
        matrix_copy_inline(&frame, matrix);
    }
    particle->color = color_pack(effect_colors[4]);
    meshes_outward_puffs_particles->wind = 0.0F;
    meshes_outward_puffs_particles->meshes_end = PARTICLE_MESHES_HOLD;
    meshes_outward_puffs_particles->model = unit->model;
    meshes_outward_puffs_particles->step = particle_step_pulse_grow;
    meshes_outward_puffs_particles->meshes = 0;
    particle->model = unit->model;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->meshes = 0;
    particle->mesh = 35;
    // @hack redundant: distance set before the probe sets it
    float distance = NEAR_ZERO_DISTANCE;
    Vector from;
    floats3_copy(&from.x, &frame._41);
    Vector to;
    floats3_copy(&to.x, &frame._41);
    from.y -= 5.0F;
    to.y -= PROBE_DEPTH;
    Vector met;
    Vector normal;
    unsigned short surface;
    if (!probe_segment(0, &from.x, &to.x, &met, &normal, &distance, &surface)) {
        return;
    }
    float near = NEAR_ZERO_DISTANCE - distance;
    // @hack redundant: the clamp of near and the test of distance, which
    // never act: distance is from the probe's start, 15 at most
    if (near < 0.0F) {
        near = 0.0F;
    }
    if (distance < 30.0F) {
        float radius = near * 0.2F + 6.0F;
        float rise = near * 0.1F;
        for (int i = 0; i < 6; i++) {
            vector_copy3(&particle->position, &met);
            particle->position.y += 1.0F;
            float turn = random_fraction() * TURN_RADIANS;
            particle->position.x += (cosf(turn)) * radius;
            particle->position.z += (sinf(turn)) * radius;
            floats3_subtract(&offset.x, &particle->position.x, &met.x);
            offset.y *= -2.0F;
            particle->life = 10 + (int)(random_fraction() * 15.0F);
            particle->fall = random_fraction() * 0.07F - 0.84F - rise;
            vector_normalize(&offset, &offset);
            vector_scale(&offset, &offset, 0.6F);
            vector_copy3(&particle->velocity, &offset);
            float drag = random_fraction() * 0.05F + 0.9F;
            vector_set(&particle->velocity_scale, drag, drag, drag, 1.0F);
            const float &base = random_fraction() * 1.6F + 1.0F;
            vector_set(&particle->size, 3.0F, 3.0F, 3.0F, base);
            particle_emit(meshes_outward_puffs_particles, particle, &spread.x);
        }
    }
}

void effect_rear_jets_emit(Particle *particle, Unit *unit, const Matrix *matrix)
{
    Vector way;
    vector_set(&way, 0.0F, -1.0F, -1.0F, 0.0F);
    __declspec(align(16)) Matrix frame;
    if (!matrix) {
        if (!unit) {
            return;
        }
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_get(&frame);
    } else {
        matrix_copy_inline(&frame, matrix);
    }
    Vector ends[2];
    vector_copy3(&ends[0], &effect_rear_jets_point);
    ends[1].y = effect_rear_jets_point.y;
    ends[1].z = effect_rear_jets_point.z;
    ends[1].x = effect_rear_jets_point.x * -1.0F;
    point_transform_inline(&ends[0].x, &ends[0].x, &frame);
    matrix_transform_point(&frame, &ends[1].x, &ends[1].x);
    floats4_transform(&way.x, &way.x, &frame);
    Vector motion;
    vector_normalize(&motion, &way);
    vector_scale(&motion, &motion, 0.04F);
    vector_copy3(&particle->velocity, &motion);
    particle->faces_camera = 1;
    distortion_particles->wind = 0.0F;
    Vector spread;
    vector_scale(&spread, &motion, 8.0F);
    particle->fall = -0.0001F;
    vector_set_xyz(&particle->velocity_scale, 0.98F, 0.98F, 0.98F);
    particle->wobble_factor = 0.01F;
    particle->life = 30;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->model = (Model *)loaded_files[LOADED_MODEL].data;
    particle->meshes = 0;
    particle->buffered = 1;
    particle->spin.z = 0.0F;
    vector_set(&particle->size, 1.8F, 1.8F, 1.8F, 1.0F);
    for (int i = 0; i < 2; i++) {
        vector_copy3(&particle->position, &ends[i]);
        particle_emit(distortion_particles, particle, &spread.x);
    }
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    meshes_08_particles->wind = 0.0F;
    meshes_08_particles->step = particle_step_grow_to_base;
    meshes_08_particles->draw = PARTICLE_DRAW_MESHES;
    particle->mesh = rand() % 4 + 13;
    particle->model = unit->second_model;
    // @hack redundant: here and below, meshes, buffered, life, color and alpha
    // get the values they already hold
    particle->meshes = 0;
    particle->buffered = 1;
    vector_normalize(&motion, &way);
    vector_scale(&motion, &motion, 0.4F);
    vector_copy3(&particle->velocity, &motion);
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle->size, 1.5F, 1.5F, 1.5F, 4.5F);
    particle->fall = -0.001F;
    particle->life = 30;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->spin.z = random_fraction() * SPIN_MOST;
    for (int i = 0; i < 2; i++) {
        vector_copy3(&particle->position, &ends[i]);
        particle_emit(meshes_08_particles, particle, &spread.x);
    }
}

void effect_front_jets_emit(Particle *particle, Unit *unit,
                            const Matrix *matrix)
{
    Vector way;
    vector_set(&way, 0.0F, -1.0F, -1.0F, 0.0F);
    __declspec(align(16)) Matrix frame;
    if (!matrix) {
        if (!unit) {
            return;
        }
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_get(&frame);
    } else {
        matrix_copy_inline(&frame, matrix);
    }
    Vector ends[2];
    vector_copy3(&ends[0], &effect_front_jets_point);
    ends[1].y = effect_front_jets_point.y;
    ends[1].z = effect_front_jets_point.z;
    ends[1].x = effect_front_jets_point.x * -1.0F;
    point_transform_inline(&ends[0].x, &ends[0].x, &frame);
    matrix_transform_point(&frame, &ends[1].x, &ends[1].x);
    floats4_transform(&way.x, &way.x, &frame);
    Vector motion;
    vector_normalize(&motion, &way);
    vector_scale(&motion, &motion, 0.04F);
    vector_copy3(&particle->velocity, &motion);
    distortion_particles->wind = 0.0F;
    Vector spread;
    vector_scale(&spread, &motion, 8.0F);
    particle->fall = -0.0001F;
    vector_set_xyz(&particle->velocity_scale, 0.8F, 0.8F, 0.8F);
    particle->wobble_factor = 0.012F;
    particle->life = 20;
    particle->color = OPAQUE_WHITE;
    particle->model = distortion_particles->model;
    particle->meshes = distortion_particles->meshes;
    vector_set(&particle->size, 1.6F, 1.6F, 1.6F, 1.0F);
    for (int i = 0; i < 2; i++) {
        vector_copy3(&particle->position, &ends[i]);
        particle_emit(distortion_particles, particle, &spread.x);
    }
}

void effect_heli_emit(Particle *particle, Unit *unit)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    EffectRocketRecord *record =
        (EffectRocketRecord *)unit_effect_record(unit, EFFECT_HELI);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    particle->source = record;
    particle->source_mesh_age = 4;
    particle->fast_growth_age = 6;
    Vector origin;
    vector_copy3(&origin, &particle->position);
    particle->fall = -0.25F;
    particle->meshes = 0;
    particle->kind = EFFECT_HELI;
    particle->variant = EFFECT_HELI_ROCKET_FLIGHT;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->tied_to_unit = 0;
    float turn = random_fraction() * TURN_RADIANS;
    particle->angles.z = turn;
    particle->mesh = record->mesh;
    for (int i = 0; i < 3; i++) {
        float size = random_fraction() * 0.8F + 1.0F;
        if (i == 1) {
            continue;
        }
        vector_set(&particle->size, size, size, size, 1.0F);
        Vector offset;
        float back = -(i * 0.6F);
        vector_scale(&offset, &particle->vars[0], back);
        vector_add(&particle->position, &offset, &origin);
        vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 1.0F);
        float across = (random_fraction() - 0.5F) * 0.6F;
        vector_scale(&offset, &particle->vars[1], across);
        vector_add(&particle->position, &offset, &particle->position);
        vector_add(&particle->velocity, &offset, &particle->velocity);
        float up = (rand() / (RAND_MAX + 1.0F) - 0.5F) * 0.6F;
        vector_scale(&offset, &particle->vars[2], up);
        vector_add(&particle->position, &offset, &particle->position);
        vector_add(&particle->velocity, &offset, &particle->velocity);
        vector_set_length(&particle->velocity, &particle->velocity, 0.04F);
        particle->spin.z = random_fraction() * SPIN_MOST;
        particle->life = rand() % 5 + 25;
        particle_emit(list, particle, &spread.x);
    }
}

#define EFFECT_ARMY_LOAD_LIMIT 0.9F

void effect_army_emit_along_vars(Particle *particle, Unit *unit)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_ARMY_LOAD_LIMIT) {
        return;
    }
    if (part_draw_count_before * (1.0F / PART_DRAWS) > EFFECT_ARMY_LOAD_LIMIT) {
        return;
    }
    EffectRocketRecord *record =
        (EffectRocketRecord *)unit_effect_record(unit, EFFECT_ARMY);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    particle->source = record;
    particle->source_mesh_age = 3;
    particle->fast_growth_age = 6;
    Vector origin;
    vector_copy3(&origin, &particle->position);
    particle->variant = EFFECT_ARMY_ROCKET_FLIGHT;
    particle->faces_camera = 1;
    particle->fades_near = 1;
    particle->tied_to_unit = 1;
    particle->fall = -0.45F;
    particle->meshes = 0;
    particle->kind = EFFECT_ARMY;
    particle->color = OPAQUE_WHITE;
    particle->alpha = 1.0F;
    particle->unit = unit;
    particle->angles.z = random_fraction() * TURN_RADIANS;
    particle->mesh = record->mesh;
    vector_set(&particle->size, 0.25F, 0.25F, 0.25F, 1.0F);
    for (int i = 0; i < 4; i++) {
        Vector offset;
        vector_scale(&offset, &particle->vars[0], -(i * 0.2F));
        vector_add(&particle->position, &offset, &origin);
        vector_scale(&offset, &particle->vars[1],
                     (random_fraction() - 0.5F) * 0.2F);
        vector_add(&particle->position, &particle->position, &offset);
        vector_scale(&offset, &particle->vars[2],
                     (random_fraction() - 0.5F) * 0.2F);
        vector_add(&particle->position, &particle->position, &offset);
        particle->spin.z = random_fraction() * SPIN_MOST;
        particle->life = rand() % 4 + 14;
        particle_emit(list, particle, &spread.x);
    }
}
