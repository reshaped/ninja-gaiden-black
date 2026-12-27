// the emitters of EFFECT_DEFEAT: at the points of a unit's parts, on its
// shapes, and in a half ring of EFFECT_BLAST_00

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/info.h"
#include "effect/kind_records.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/shape.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/graphics.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// pick a random point on the shape. return the sphere radius, the larger of
// capsule length and radius, or the longest box side
//
// @hack link: __forceinline keeps this helper inline in
// effect_defeat_emit_shapes and effect_defeat_emit_shapes_growing
static __forceinline float shape_random_point(Vector *offset,
                                              const ModelShape *shape)
{
    float reach;
    switch (model_shape_class(shape->kind)) {
    case MODEL_SHAPE_CLASS_SPHERE:
        vector_random_sphere(offset, shape->sphere.radius);
        reach = shape->sphere.radius;
        break;
    case MODEL_SHAPE_CLASS_CAPSULE: {
        vector_random_axis_capsule(offset, &shape->capsule, 1);
        float length = shape->capsule.high - shape->capsule.low;
        reach = shape->capsule.radius;
        if (length > reach) {
            reach = length;
        }
        break;
    }
    case MODEL_SHAPE_CLASS_BOX: {
        vector_random_extents_face(offset, &shape->box.x);
        float side_x = shape->box.x.high - shape->box.x.low;
        float side_y = shape->box.y.high - shape->box.y.low;
        float side_z = shape->box.z.high - shape->box.z.low;
        reach = side_x;
        if (side_y > reach) {
            reach = side_y;
        }
        if (side_z > reach) {
            reach = side_z;
        }
        break;
    }
    }
    return reach;
}

void effect_defeat_emit_point_drift(Model *model, Unit *unit)
{
    Particle particle;
    particle_reset(&particle);
    meshes_08_particles->meshes_end = PARTICLE_MESHES_LOOP;
    meshes_08_particles->wind = 0.0F;
    particle.life = 30;
    particle.color = color_pack(effect_colors[5]);
    particle.fall = -0.00001F;
    particle.model = model;
    particle.meshes = 0;
    particle.kind = EFFECT_DEFEAT;
    particle.trail_count = 0;
    particle.sets_states = 1;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    int part = rand() % model_part_count(unit->model);
    float size = random_fraction() * 0.2F + 0.3F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    Vector *point = &unit->points[part];
    particle.mesh = 13;
    for (int i = 0; i < 2; i++) {
        vector_copy3(&particle.position, point);
        Vector drift;
        drift.x = (random_fraction() - 0.5F) * 0.02F;
        drift.y = 0.0F;
        drift.z = (random_fraction() - 0.5F) * 0.02F;
        vector_normalize(&drift, &drift);
        vector_scale(&drift, &drift, 0.0025F);
        vector_copy3(&particle.velocity, &drift);
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 80);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_defeat_emit_shape_pair(Unit *unit, Model *model, short mesh,
                                   unsigned short life)
{
    Vector offset;
    Vector drift;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    ParticleList *list = follow_part_particles;
    Particle particle;
    particle_reset(&particle);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.kind = EFFECT_DEFEAT;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = 0.0F;
    particle.model = model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    // @hack redundant: bounce and velocity set as particle_reset leaves them
    particle.bounce = 0.0F;
    particle.unit = unit;
    particle.sets_states = 1;
    particle.alpha = 0.0F;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle.vars[4], 0.0F, 0.0F, 0.0F, 0.0F);
    int count = model_file_info(unit->model->file)->part_count;
    int index = rand() % count;
    particle.mesh = mesh;
    matrix_stack_push();
    for (int pass = 0; pass < 2; pass++) {
        float reach = 0.0F;
        short particle_life = rand() % 10 + life - 10;
        particle.life = particle_life;
        particle.follow_fade_in = particle_life / 5;
        particle.follow_fade_out = particle_life - particle_life / 5;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 80);
        // @hack redundant: nothing reads the combined unit and part matrix
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current,
                       &unit->matrices[UNIT_OWN_MATRICES + index],
                       &matrix_current);
        ModelShape *shape = 0;
        // @hack redundant: no pass reaches the third branch
        if (pass == 0) {
            index = life % count;
        } else if (pass == 1) {
            index = (count / 2 + index) % count;
        } else {
            index = rand() % count;
        }
        for (int tries = 0; tries < count && !shape; tries++) {
            for (int j = 0; j < count; j++) {
                if (unit->part_used[j] && unit->part_entries[j] == index) {
                    shape = model_file_shape(unit->model->file, index);
                    break;
                }
            }
            if (!shape) {
                index = rand() % count;
            }
        }
        if (!shape) {
            continue;
        }
        matrix_load(&unit->matrices[UNIT_OWN_MATRICES + index]);
        // @hack redundant: unk_1f4 here, and shape_class and vars[2].x below,
        // which neither the particle's step nor its draw reads
        particle.unk_1f4 = index;
        particle.part = index;
        switch (model_shape_class(shape->kind)) {
        case MODEL_SHAPE_CLASS_SPHERE:
            vector_random_sphere(&offset, shape->sphere.radius);
            reach = shape->sphere.radius;
            break;
        case MODEL_SHAPE_CLASS_CAPSULE: {
            vector_random_axis_capsule(&offset, &shape->capsule, 1);
            float length = shape->capsule.high - shape->capsule.low;
            reach = shape->capsule.radius;
            if (length > reach) {
                reach = length;
            }
            break;
        }
        case MODEL_SHAPE_CLASS_BOX: {
            vector_random_extents_face(&offset, &shape->box.x);
            float side_x = shape->box.x.high - shape->box.x.low;
            float side_y = shape->box.y.high - shape->box.y.low;
            float side_z = shape->box.z.high - shape->box.z.low;
            reach = side_x;
            if (side_y > reach) {
                reach = side_y;
            }
            if (side_z > reach) {
                reach = side_z;
            }
            break;
        }
        }
        vector_copy3(&particle.velocity_scale, &offset);
        // position is in the unit's space until particle_step_follow_part puts
        // the particle on its part in the world
        matrix_current_transform_point(&particle.position.x, &offset.x);
        particle.shape_class = model_shape_class(shape->kind);
        particle.vars[2].x = reach;
        float size = random_fraction() * 0.015F + 0.04F;
        vector_set(&particle.vars[0], size, size, size, 1.0F);
        float least = reach + 0.3F;
        // @hack spelling: the negated comparison takes this branch on equality
        // or NaN as well as on values below 0.8
        if (!(least > 0.8F)) {
            least = 0.8F;
        }
        float grown = random_fraction() * 0.3F + least;
        vector_set(&particle.vars[1], grown, grown, grown, 1.0F);
        drift.x = (random_fraction() - 0.5F) * 0.02F;
        drift.y = 0.0F;
        drift.z = (random_fraction() - 0.5F) * 0.02F;
        vector_normalize(&drift, &drift);
        vector_scale(&drift, &drift, 0.0035F);
        vector_copy3(&particle.velocity, &drift);
        particle_emit(list, &particle, &spread.x);
    }
    matrix_stack_pop();
}

// number of leading parts eligible for CHAR_MIST and CHAR_MIMIC shape selection
#define MIST_SHAPE_PARTS 3

void effect_defeat_emit_shapes(Unit *unit, Model *model)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    ParticleList *list = follow_part_particles;
    Particle particle;
    particle_reset(&particle);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.kind = EFFECT_DEFEAT;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = 0.0F;
    particle.model = model;
    particle.meshes = list->meshes;
    particle.faces_camera = 1;
    // @hack redundant: bounce and velocity set as particle_reset leaves them
    particle.bounce = 0.0F;
    particle.unit = unit;
    // @hack redundant: sets_states set, which the loop sets again
    particle.sets_states = 1;
    particle.alpha = 0.0F;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle.vars[4], 0.0F, 0.0F, 0.0F, 0.0F);
    int count = model_file_info(unit->model->file)->part_count;
    int index = rand() % count;
    if (unit->kind == CHAR_MIST || unit->kind == CHAR_MIMIC) {
        count = MIST_SHAPE_PARTS;
    }
    matrix_stack_push();
    for (int pass = 0; pass < 4; pass++) {
        ModelShape *shape = 0;
        for (short tries = 0; tries < count && !shape; tries++) {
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
        // @hack redundant: unk_1f4 here, and shape_class and vars[2].x below,
        // which neither the particle's step nor its draw reads
        particle.unk_1f4 = index;
        particle.part = index;
        float reach = shape_random_point(&offset, shape);
        vector_copy3(&particle.velocity_scale, &offset);
        matrix_current_transform_point(&particle.position.x, &offset.x);
        particle.shape_class = model_shape_class(shape->kind);
        particle.vars[2].x = reach;
        float size = (random_fraction() * 0.5F + 0.3F) + reach * 0.8F;
        if (pass < 1) {
            particle.sets_states = 1;
            particle.life = rand() % 10 + 20;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.mesh = rand() % 2 ? 8 : 9;
        } else {
            particle.sets_states = 0;
            particle.life = rand() % 15 + 30;
            particle.angles.z = 0.0F;
            if (pass < 3) {
                particle.mesh = 10;
            } else {
                size *= 1.8F;
                particle.mesh = 12;
            }
        }
        int fade_in = particle.life / 4;
        particle.follow_fade_in = fade_in;
        vector_set(&particle.size, size, size, size, 1.0F);
        vector_set(&particle.vars[0], size, size, size, 1.0F);
        float grown = size * 1.4F;
        vector_set(&particle.vars[1], grown, grown, grown, 1.0F);
        particle.follow_fade_out = particle.life - fade_in;
        if (unit->kind == CHAR_HAMU) {
            if (pass < 1) {
                continue;
            }
            particle.life = rand() % 8 + 24;
            vector_scale(&particle.vars[0], &particle.vars[0], 1.8F);
            vector_scale(&particle.vars[1], &particle.vars[1], 1.8F);
            particle.follow_fade_in = 6;
            particle.follow_fade_out = particle.life - 6;
            // @bug logic: part 0's matrix is in the unit's space, and its
            // point in the world. on a turned unit, the particle lies about the
            // point as if the unit were not turned
            matrix_load_at(&unit->matrices[UNIT_OWN_MATRICES],
                           &unit->points[0].x);
            vector_scale(&particle.velocity_scale, &particle.velocity_scale,
                         0.2F);
            particle.velocity_scale.y -= 0.3F;
            matrix_current_transform_point(&particle.position.x,
                                           &particle.velocity_scale.x);
            particle.part = -1;
        } else if (unit->kind == CHAR_MIST || unit->kind == CHAR_MIMIC) {
            if (pass < 1) {
                continue;
            }
            particle.life = rand() % 8 + 20;
            particle.follow_fade_in = 8;
            particle.follow_fade_out = particle.life - 8;
            // @hack redundant: angles' z cleared again
            particle.angles.z = 0.0F;
            size = random_fraction() * 0.2F + 0.4F;
            vector_set(&particle.size, size, size, size, 1.0F);
            vector_set(&particle.vars[0], size, size, size, 1.0F);
            grown = size * 1.4F;
            vector_set(&particle.vars[1], grown, grown, grown, 1.0F);
        }
        particle_emit(list, &particle, &spread.x);
    }
    matrix_stack_pop();
}

void effect_defeat_emit_shapes_growing(Unit *unit, Model *model, short life)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    ParticleList *list = follow_part_particles;
    Particle particle;
    particle_reset(&particle);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.kind = EFFECT_DEFEAT;
    particle.variant = EFFECT_DEFEAT_GROWING_SHAPES;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = -0.003F;
    particle.model = model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    // @hack redundant: bounce and velocity set as particle_reset leaves them
    particle.bounce = 0.0F;
    particle.unit = unit;
    particle.sets_states = 1;
    particle.alpha = 0.0F;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle.vars[4], 0.0F, 0.0F, 0.0F, 0.0F);
    int count = model_file_info(unit->model->file)->part_count;
    int passes;
    if (unit->kind == CHAR_YOKU) {
        passes = 4;
    } else if (unit->kind == CHAR_MARUB) {
        passes = 1;
    } else {
        passes = 2;
    }
    matrix_stack_push();
    for (int pass = 0; pass < passes; pass++) {
        ModelShape *shape = 0;
        int index;
        for (short tries = 0; tries < count && !shape; tries++) {
            index = rand() % count;
            for (int j = 0; j < count; j++) {
                if (unit->part_entries[j] == index) {
                    shape = model_file_shape(unit->model->file, index);
                    break;
                }
            }
        }
        if (!shape) {
            continue;
        }
        int row = rand() % 4;
        // @bug logic: the offset uses a local part matrix around a world
        // position. missing the unit rotation can place a particle outside the
        // capsule or box
        matrix_load_at(&unit->matrices[UNIT_OWN_MATRICES + index],
                       &unit->points[index].x);
        // @hack redundant: unk_1f4 here, and shape_class and vars[2].x below,
        // which neither the particle's step nor its draw reads
        particle.unk_1f4 = index;
        particle.part = -1;
        float reach = shape_random_point(&offset, shape);
        vector_copy3(&particle.velocity_scale, &offset);
        matrix_current_transform_point(&particle.position.x, &offset.x);
        particle.shape_class = model_shape_class(shape->kind);
        particle.vars[2].x = reach;
        float size;
        if (reach > 1.5F) {
            size = random_fraction() * 0.7F + 1.4F;
        } else {
            size = random_fraction() * 0.6F + 1.2F;
        }
        switch (unit->kind) {
        case CHAR_FURAU:
        case CHAR_HYUDO:
            size *= 0.9F;
            break;
        case CHAR_MARUB:
        case CHAR_HYU_R:
        case CHAR_HYU_L:
            size *= 0.7F;
            break;
        case CHAR_ARUMA:
        case CHAR_WHIP:
        case CHAR_ARUB:
            size *= 0.5F;
            break;
        }
        // @hack redundant: sets_states set to the 1 it holds
        particle.sets_states = 1;
        particle.life = life - rand() % 5;
        if (unit->kind == CHAR_YOKU) {
            particle.mesh = rand() % 3 + row * 4 + 120;
        } else {
            particle.mesh = rand() % 3 + row * 4;
        }
        vector_set(&particle.size, size, size, size, 1.0F);
        vector_set(&particle.vars[0], size, size, size, 1.0F);
        float grown = size * 2.3F;
        vector_set(&particle.vars[1], grown, grown, grown, 1.0F);
        particle.follow_fade_in = 10;
        particle.follow_fade_out = particle.life - 9;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 60);
        if (!particle_emit(list, &particle, &spread.x) &&
            !particle_emit(meshes_sohei_magic_particles, &particle,
                           &spread.x)) {
            particle_emit(shape_particles, &particle, &spread.x);
        }
    }
    matrix_stack_pop();
}

void effect_defeat_emit_half_ring(Unit *unit)
{
    // @hack redundant: outward set, though velocity takes only the x, y and z
    // that the loop sets
    Vector outward;
    vector_set(&outward, 0.0F, -1.0F, 0.0F, 0.0F);
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &unit->points[24]);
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
    particle.sets_states = 1;
    particle.tinted = 1;
    meshes_outward_puffs_particles->meshes_end = PARTICLE_MESHES_LOOP;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    Vector centre;
    centre.x = particle.position.x;
    centre.z = particle.position.z;
    float x = centre.x - camera.position.x;
    float z = centre.z - camera.position.z;
    float facing;
    if (0.0F == x) {
        facing = z >= 0.0F ? QUARTER_TURN_RADIANS : -QUARTER_TURN_RADIANS;
    } else {
        facing = atan2(z, x);
    }
    float height = particle.position.y + 0.1F;
    for (int i = 0; i < 8; i++) {
        particle.position.x = centre.x;
        particle.position.z = centre.z;
        particle.position.y = height;
        float radius = random_fraction() + 2.0F;
        float angle = random_fraction() * HALF_TURN_RADIANS + facing +
                      QUARTER_TURN_RADIANS;
        particle.position.x += cos(angle) * radius;
        outward.x = particle.position.x - centre.x;
        particle.position.z += sinf(angle) * radius;
        outward.z = particle.position.z - centre.z;
        outward.y = 0.0F;
        particle.life = rand() % 10 + 60;
        particle.fall = -0.32F;
        vector_normalize(&outward, &outward);
        vector_scale(&outward, &outward, 0.42F);
        outward.y = -0.09F;
        vector_copy3(&particle.velocity, &outward);
        vector_set(&particle.velocity_scale, 0.92F, 0.92F, 0.92F, 1.0F);
        vector_set(&particle.size, 3.0F, 3.0F, 3.0F,
                   random_fraction() * 0.6F + 2.4F);
        particle.holds_nodes = 1;
        particle.nodes[0] = node_add(particle.model->file,
                                     &particle.model->nodes, particle.mesh);
        particle.node_count = 1;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 80);
        particle_emit(meshes_outward_puffs_particles, &particle, &spread.x);
    }
}
