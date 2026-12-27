// updates EFFECT_WRECK_SPARKS, EFFECT_ENMY_BL, EFFECT_ITEM_GLOW,
// EFFECT_BODY_PUFFS and EFFECT_BULLET_BURST, steps a particle slot's list and
// updates the EFFECT_ARMY, EFFECT_TANK, EFFECT_HELI and EFFECT_TRUCK_SHOT
// muzzle flashes

#include <stdlib.h>
#include "camera/view.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/shape.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

static inline void effect_item_glow_shown_update(Effect *effect)
{
    Unit *unit = effect->unit;
    if (unit->move == EFFECT_ITEM_GLOW_HIDING_MOVE &&
        unit->move_before != EFFECT_ITEM_GLOW_HIDING_MOVE) {
        effect->item_glow_words.meshes_shown = 0;
    } else if (unit->move != EFFECT_ITEM_GLOW_HIDING_MOVE) {
        effect->item_glow_words.meshes_shown = 1;
    }
}

// peak alpha for each spark mesh and the mesh beneath it
#define EFFECT_WRECK_SPARKS_ALPHA 0.75F
#define EFFECT_WRECK_SPARKS_BELOW_ALPHA 0.95F

// hold peak alpha through the first half of the effect. flicker and fade to
// zero during the second half
void effect_wreck_sparks_update(Effect *effect)
{
    for (int i = 0; i < EFFECT_WRECK_SPARKS_POINTS; i++) {
        EffectWreckSparksMesh *mesh = &effect->wreck_sparks.point_meshes[i];
        mesh->drawn_scale = (random_fraction() * 0.5F + 0.6F) * mesh->scale;
        if (effect->age > effect->life / 2) {
            mesh->alpha = ((1.0F - (float)effect->age / effect->life) * 2.0F) *
                          ((random_fraction() + 0.5F) + 0.5F);
        } else {
            mesh->alpha = (random_fraction() + 0.5F) + 0.5F;
        }
        mesh->alpha = mesh->alpha > EFFECT_WRECK_SPARKS_ALPHA
                          ? EFFECT_WRECK_SPARKS_ALPHA
                          : mesh->alpha;
        mesh->alpha = mesh->alpha < 0.0F ? 0.0F : mesh->alpha;
    }
    if (effect->wreck_sparks.below_shown > 0.0F) {
        effect->wreck_sparks.below_drawn_scale =
            (random_fraction() * 0.5F + 0.6F) *
            effect->wreck_sparks.below_scale;
        if (effect->age > effect->life / 2) {
            effect->wreck_sparks.below_alpha =
                ((1.0F - (float)effect->age / effect->life) * 2.0F) *
                ((random_fraction() + 0.25F) + 0.75F);
        } else {
            effect->wreck_sparks.below_alpha =
                (random_fraction() + 0.25F) + 0.75F;
        }
        effect->wreck_sparks.below_alpha =
            effect->wreck_sparks.below_alpha > EFFECT_WRECK_SPARKS_BELOW_ALPHA
                ? EFFECT_WRECK_SPARKS_BELOW_ALPHA
                : effect->wreck_sparks.below_alpha;
        effect->wreck_sparks.below_alpha =
            effect->wreck_sparks.below_alpha < 0.0F
                ? 0.0F
                : effect->wreck_sparks.below_alpha;
    }
    matrix_push(&camera_matrices.view);
    Vector point;
    point_transform_inline(&point.x, effect->unit->position, &matrix_current);
    matrix_stack_pop();
    unit_particle_slots_set_sort(effect->unit - units, point.z);
}

void particle_slot_step(ParticleList *list, Particle *particle)
{
    int age_is_even = 0;
    float alpha;
    if (particle->life / 2 > particle->signed_age) {
        alpha = particle->age * (1.0F / particle->life) * 4.0F;
    } else {
        alpha = 1.0F - particle->age * (1.0F / particle->life);
    }
    if (alpha > 0.75F) {
        alpha = 0.75F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    if (particle->phase != PARTICLE_SLOT_SOURCE &&
        particle->phase != PARTICLE_SLOT_FLICKER) {
        vector_add(&particle->size, &particle->size, &particle->vars[2]);
        vector_scale(&particle->velocity, &particle->velocity, 0.975F);
    }
    switch (particle->phase) {
    case PARTICLE_SLOT_SOURCE:
        // @hack spelling: extra parentheses around the product
        particle->alpha = ((random_fraction() + 1.0F) * 0.5F) * particle->alpha;
        age_is_even = !(particle->age & 1);
        // fall through
    case PARTICLE_SLOT_FIRST:
    case PARTICLE_SLOT_SECOND:
        if (particle->life / 2 == particle->age || age_is_even) {
            Vector spread = {0.0F};
            Particle shed;
            particle_reset(&shed);
            // @hack redundant: alpha here and color below stored as
            // particle_reset leaves them
            shed.alpha = 1.0F;
            vector_copy3(&shed.position, &particle->position);
            shed.trail_count = 0;
            shed.color = OPAQUE_WHITE;
            shed.fall = 0.0F;
            shed.model = particle->model;
            shed.meshes = 0;
            shed.kind = 0;
            shed.faces_camera = 1;
            shed.velocity.x = particle->velocity.x * particle->vars[1].x;
            shed.velocity.y = particle->velocity.y * particle->vars[1].y;
            shed.velocity.z = particle->velocity.z * particle->vars[1].z;
            shed.angles.z = random_fraction() * TURN_RADIANS;
            shed.spin.z = (random_fraction() - 0.5F) * PARTICLE_SLOT_SPIN_SPAN;
            shed.first_mesh = particle->first_mesh;
            vector_copy3(&shed.vars[0], &particle->vars[0]);
            vector_copy3(&shed.vars[1], &particle->vars[1]);
            shed.second_mesh = particle->second_mesh;
            shed.last_mesh = particle->last_mesh;
            vector_copy3(&shed.vars[2], &particle->vars[2]);
            switch (particle->phase) {
            case PARTICLE_SLOT_SOURCE:
                vector_copy3(&shed.size, &particle->vars[0]);
                shed.mesh = particle->first_mesh;
                shed.phase = PARTICLE_SLOT_FIRST;
                shed.life = 16;
                break;
            case PARTICLE_SLOT_FIRST:
                vector_copy3(&shed.size, &particle->size);
                shed.mesh = particle->second_mesh;
                shed.phase = PARTICLE_SLOT_SECOND;
                shed.life = 32;
                break;
            case PARTICLE_SLOT_SECOND:
                vector_copy3(&shed.size, &particle->size);
                shed.mesh = particle->last_mesh;
                shed.phase = PARTICLE_SLOT_LAST;
                shed.life = 80;
                break;
            }
            particle_emit(list, &shed, &spread.x);
        }
        break;
    case PARTICLE_SLOT_FLICKER:
        particle->alpha = RANDOM_FRACTION() * particle->alpha;
        break;
    }
}

// alpha cycle and fade durations in steps
#define EFFECT_ENMY_BL_SWING_STEPS 180
#define EFFECT_ENMY_BL_FADE_STEPS 60
// minimum alpha at the midpoint of the cycle, out of 255
#define EFFECT_ENMY_BL_ALPHA_MIDDLE 100.0F

// entering one of three moves fades in four meshes. their alpha cycles between
// 1 and EFFECT_ENMY_BL_ALPHA_MIDDLE / 255. an end request resets age and sets a
// lifetime for the fade-out. other moves reset age every step, so the fade
// cannot finish until the unit returns to one of these moves
void effect_enmy_bl_update(Effect *effect)
{
    if (effect->unit->move == EFFECT_ENMY_BL_SOUND_MOVE ||
        effect->unit->move == EFFECT_ENMY_BL_SWING_MOVE_4 ||
        effect->unit->move == EFFECT_ENMY_BL_SWING_MOVE_5) {
        int phase = effect->age % EFFECT_ENMY_BL_SWING_STEPS;
        effect->enmy_bl.first_turn += effect->enmy_bl.first_turn_step;
        effect->enmy_bl.second_turn += effect->enmy_bl.second_turn_step;
        int from_middle = phase - EFFECT_ENMY_BL_SWING_STEPS / 2;
        if (from_middle <= 0) {
            from_middle = EFFECT_ENMY_BL_SWING_STEPS / 2 - phase;
        }
        // alpha_255ths is rounded to the nearest whole 255th
        int alpha_255ths =
            (int)(((from_middle * ((255.0F - EFFECT_ENMY_BL_ALPHA_MIDDLE) /
                                   (EFFECT_ENMY_BL_SWING_STEPS / 2)) +
                    EFFECT_ENMY_BL_ALPHA_MIDDLE) *
                       10.0F +
                   5.0F) *
                  0.1F);
        float alpha = alpha_255ths * (1.0F / 255.0F);
        // @hack spelling: all three arms store the alphas. a single fade *
        // alpha store can follow the arms
        float fade;
        if (effect->life > 0) {
            fade = 1.0F - effect->age * (1.0F / EFFECT_ENMY_BL_FADE_STEPS);
            effect->enmy_bl.first_facing_scale.w =
                effect->enmy_bl.second_facing_scale.w =
                    effect->enmy_bl.animated_scale.w =
                        effect->enmy_bl.still_scale.w = fade * alpha;
        } else if (effect->age < EFFECT_ENMY_BL_FADE_STEPS) {
            fade = effect->age * (1.0F / EFFECT_ENMY_BL_FADE_STEPS);
            effect->enmy_bl.first_facing_scale.w =
                effect->enmy_bl.second_facing_scale.w =
                    effect->enmy_bl.animated_scale.w =
                        effect->enmy_bl.still_scale.w = fade * alpha;
        } else {
            effect->enmy_bl.first_facing_scale.w =
                effect->enmy_bl.second_facing_scale.w =
                    effect->enmy_bl.animated_scale.w =
                        effect->enmy_bl.still_scale.w = alpha;
        }
    } else {
        effect->age = 0;
    }
    if (effect->unit->move_before != EFFECT_ENMY_BL_SOUND_MOVE &&
        effect->unit->move == EFFECT_ENMY_BL_SOUND_MOVE) {
        effect_sound(EFFECT_ENMY_BL, EFFECT_ENMY_BL_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
    }
    if (effect->unit->move_before == EFFECT_ENMY_BL_SOUND_MOVE &&
        effect->unit->move != EFFECT_ENMY_BL_SOUND_MOVE) {
        channels_stop(EFFECT_ENMY_BL_SOUND);
    }
    // on this map the sound depends only on whether the player shares the
    // unit's room
    if (map_current == MAP_MISSION_56) {
        Unit *unit = effect->unit;
        if (units[0].room == unit->room) {
            sound_start_once(EFFECT_ENMY_BL_SOUND, 0, unit - units,
                             &unit->positions[0]);
        } else {
            channels_stop(EFFECT_ENMY_BL_SOUND);
        }
    }
}

// the first of the meshes that an EFFECT_ITEM_GLOW_SSABE picks from, and how
// many it picks from
#define EFFECT_ITEM_GLOW_FIRST_MESH 18
#define EFFECT_ITEM_GLOW_MESHES 4

void effect_item_glow_update(Effect *effect)
{
    switch (effect->item_glow_words.state) {
    case EFFECT_ITEM_GLOW_SKATA:
        effect_item_glow_shown_update(effect);
        break;
    case EFFECT_ITEM_GLOW_SSABE:
        effect_item_glow_shown_update(effect);
        if (effect->age % effect->item_glow_words.mesh_steps == 0) {
            effect->frame =
                rand() % EFFECT_ITEM_GLOW_MESHES + EFFECT_ITEM_GLOW_FIRST_MESH;
        }
        break;
    }
}

// at age 1, pick points on the surfaces of parts with shapes. the unit needs a
// model by then. sample spheres around the part origin, ignoring the sphere
// centre. points more than 0.8 from the origin emit larger, longer-lived
// particles
void effect_body_puffs_update(Effect *effect)
{
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->fresh) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (effect->other) {
        if (effect->other->family == UNIT_NO_FAMILY) {
            effect_release(effect);
            return;
        }
        if (!effect->other->model) {
            effect_release(effect);
            return;
        }
    }
    if (effect->age == 1) {
        int part_count = model_part_count(effect->unit->model);
        for (int i = 0; i < EFFECT_BODY_PUFFS_PARTS; i++) {
            ModelShape *shape = 0;
            // @bug arithmetic: the test lets i equal part_count. for a model
            // of no parts, the first pass then divides by zero at
            // rand() % part_count
            if (i > part_count) {
                effect->body_puffs_words.parts[i] = EFFECT_BODY_PUFFS_NO_PART;
                continue;
            }
            int index;
            if (i > 0) {
                unsigned int step = part_count / 3 + 1;
                if (step > 3) {
                    step += rand() % (step >> 1);
                }
                index =
                    (effect->body_puffs_words.parts[i - 1] + step) % part_count;
            } else {
                index = rand() % part_count;
            }
            for (int tries = 0; tries < part_count; tries++) {
                // @hack redundant: a test of shape, which is null here
                if (shape) {
                    break;
                }
                for (int j = 0; j < part_count; j++) {
                    if (effect->unit->part_used[j] &&
                        effect->unit->part_entries[j] == index) {
                        index = j;
                        shape =
                            model_file_shape(effect->unit->model->file, index);
                        break;
                    }
                }
                if (shape) {
                    break;
                }
                index = rand() % part_count;
            }
            if (shape) {
                Vector point;
                effect->body_puffs_words.parts[i] = index;
                switch (model_shape_class(shape->kind)) {
                case MODEL_SHAPE_CLASS_SPHERE:
                    vector_random_sphere(&point, shape->sphere.radius);
                    break;
                case MODEL_SHAPE_CLASS_CAPSULE:
                    vector_random_axis_capsule(&point, &shape->capsule, 1);
                    break;
                case MODEL_SHAPE_CLASS_BOX:
                    vector_random_extents_face(&point, &shape->box.x);
                    break;
                }
                vector_copy(&effect->body_puffs.part_points[i], &point);
            } else {
                effect->body_puffs_words.parts[i] = EFFECT_BODY_PUFFS_NO_PART;
            }
        }
    }
    // @bug logic: age 0 passes too, a step before the parts are picked. the
    // effect then throws its three particles from the origin of part 0
    if (effect->age % 3 != 0) {
        return;
    }
    if (!(mesh_draw_count_before * (1.0F / MESH_DRAWS) < EFFECT_LOAD_LIMIT &&
          part_draw_count_before * (1.0F / PART_DRAWS) < EFFECT_LOAD_LIMIT)) {
        return;
    }
    int points = EFFECT_BODY_PUFFS_PARTS;
    // @bug logic: the first test takes every age past life - 8, those past
    // life - 4 among them. points never falls to 1
    if (effect->age > effect->life - 8) {
        points = 2;
    } else if (effect->age > effect->life - 4) {
        points = 1;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_BODY_PUFFS;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = -0.24F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.unit = effect->unit;
    particle.meshes = 0;
    particle.mesh = 0xbc;
    particle.faces_camera = 1;
    // @hack redundant: particle_reset's bounce, and size.w below, set again
    particle.bounce = 0.0F;
    particle.alpha = 0.0F;
    vector_scale(&particle.velocity, &effect->unit->velocities[0], 0.7F);
    particle.velocity.y += 0.02F;
    particle.velocity_scale.x = 0.96F;
    particle.velocity_scale.y = 0.99F;
    particle.velocity_scale.z = 0.96F;
    particle.velocity_scale.w = 0.0F;
    Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
    if (effect->other && effect->other->kind == CHAR_WHIP) {
        particle.model = effect->other->model;
        particle.mesh = 0x43;
    }
    for (int k = 0; k < points; k++) {
        float size = random_fraction() * 0.8F + 2.0F;
        int part = effect->body_puffs_words.parts[k];
        // @bug memory: the test never holds, as a part is unsigned. for
        // EFFECT_BODY_PUFFS_NO_PART the update reads a matrix far past the
        // unit's, which places the particle anywhere
        if (part < 0) {
            continue;
        }
#ifdef NGB_ARM64
        // the xbox reads the kept node lights or later data there as a matrix.
        // choose no particle, but take the four random numbers left in this
        // pass and the three of particle_emit
        if (part == EFFECT_BODY_PUFFS_NO_PART) {
            for (int i = 0; i < 4 + 3; i++) {
                rand();
            }
            continue;
        }
#endif
        particle.life = rand() % 4 + 15;
        particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 60);
        if (vector_length_squared(&effect->body_puffs.part_points[k]) > 0.64F) {
            size *= 2.0F;
            particle.life += 8;
        }
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 0.0F;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
        matrix_current_transform_point(&particle.position.x,
                                       &effect->body_puffs.part_points[k].x);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 0.15F;
        offset.y = 0.0F;
        offset.z = (random_fraction() - 0.5F) * 0.15F;
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(shape_particles, &particle, &spread.x);
    }
}

// the climb_least of an EFFECT_TRUCK_SHOT's throws. they lie within 40 degrees
// of the part's z axis
#define EFFECT_TRUCK_SHOT_THROW_CLIMB DEGREES_RADIANS(50.0F)
// the particles an EFFECT_TRUCK_SHOT throws a step while mesh_queue's pools
// have room. once the last step queued more than the first share of MESH_DRAWS
// or of PART_DRAWS it throws one, and past the second none
#define EFFECT_TRUCK_SHOT_THROWS 3
#define EFFECT_TRUCK_SHOT_ONE_THROW_LOAD 0.9F
#define EFFECT_TRUCK_SHOT_LOAD_LIMIT 0.94F

// place the flash at muzzle_offset in part space and copy the part's angles.
// EFFECT_ARMY and EFFECT_TRUCK_SHOT use the mesh node indexed by part if
// present. truck shots emit particles at the previous flash position
void effect_muzzle_flash_update(Effect *effect)
{
    Vector direction;
    if (!effect->model) {
        effect_release(effect);
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.fall = -0.01F;
    particle.velocity_scale.x = 0.99F;
    particle.velocity_scale.y = 0.99F;
    particle.velocity_scale.z = 0.99F;
    particle.life = 80;
    // @hack redundant: color, velocity_scale.w and size.w stored as
    // particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.kind = effect->kind;
    particle.velocity_scale.w = 1.0F;
    float size = random_fraction() * 0.3F;
    size += 0.3F;
    particle.size.x = size;
    particle.size.y = size;
    particle.size.z = size;
    particle.size.w = 0.0F;
    vector_copy3(&particle.position, &effect->position);
    Vector spread = {1.0F, 1.0F, 1.0F, 1.0F};
    short part;
    switch (effect->kind) {
    case EFFECT_HELI:
        part = 1;
        particle.trail_count = 1;
        particle.mesh = 0x38;
        break;
    case EFFECT_TRUCK_SHOT:
        part = 0;
        particle.trail_count = 1;
        particle.mesh = 0x24;
        break;
    case EFFECT_TANK:
        part = 1;
        particle.mesh = 0x18;
        particle.trail_count = 4;
        break;
    case EFFECT_ARMY:
        part = 2;
        particle.mesh = 0x11;
        particle.trail_count = 4;
        break;
    default:
        effect_release(effect);
        return;
    }
    float life_gone = effect->age * (1.0F / effect->life);
    vector_set(&effect->muzzle_flash.flash_scale, 0.2F, 0.2F,
               random_fraction() * 0.2F + life_gone * 0.5F + 0.3F, 1.0F);
    vector_scale(&effect->muzzle_flash.flash_scale,
                 &effect->muzzle_flash.flash_scale, 3.0F);
    const float &grow = life_gone * 0.2F;
    for (int i = 0; i < 4; i++) {
        vector_set(&effect->muzzle_flash.unk_10[i], grow + 0.3F, grow + 0.3F,
                   random_fraction() * 0.2F + grow + 0.5F, 1.0F);
        vector_scale(&effect->muzzle_flash.unk_10[i],
                     &effect->muzzle_flash.unk_10[i], 3.0F);
    }
    float glow = random_fraction() * 0.5F;
    glow += 0.5F;
    vector_set(&effect->muzzle_flash.unk_10[4], glow, glow, glow, 1.0F);
    vector_scale(&effect->muzzle_flash.unk_10[4],
                 &effect->muzzle_flash.unk_10[4], 3.0F);
    glow = random_fraction() * 0.5F;
    glow += 0.5F;
    vector_set(&effect->muzzle_flash.unk_10[5], glow, glow, glow, 1.0F);
    vector_scale(&effect->muzzle_flash.unk_10[5],
                 &effect->muzzle_flash.unk_10[5], 3.0F);
    __declspec(align(16)) Matrix matrix;
    if (effect->kind == EFFECT_TRUCK_SHOT || effect->kind == EFFECT_ARMY) {
        ModelNode *node = model_node_find_inline(effect->model, part);
        if (node) {
            matrix_copy_inline(&matrix_current, node->matrix);
            matrix_current_transform_point(
                &effect->position.x, &effect->muzzle_flash.muzzle_offset.x);
        } else {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_product(&matrix_current,
                           &effect->unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            matrix_current_transform_point(
                &effect->position.x, &effect->muzzle_flash.muzzle_offset.x);
        }
        matrix_copy_inline(&matrix, &matrix_current);
    } else {
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->muzzle_flash.muzzle_offset.x);
        matrix_copy_inline(&matrix, &matrix_current);
    }
    matrix_angle_radians_xyz(effect->angles, &matrix);
    if (effect->kind != EFFECT_TRUCK_SHOT) {
        return;
    }
    int throws = EFFECT_TRUCK_SHOT_THROWS;
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
            EFFECT_TRUCK_SHOT_LOAD_LIMIT ||
        part_draw_count_before * (1.0F / PART_DRAWS) >
            EFFECT_TRUCK_SHOT_LOAD_LIMIT) {
        throws = 0;
    } else if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
                   EFFECT_TRUCK_SHOT_ONE_THROW_LOAD ||
               part_draw_count_before * (1.0F / PART_DRAWS) >
                   EFFECT_TRUCK_SHOT_ONE_THROW_LOAD) {
        throws = 1;
    }
    for (int i = 0; i < throws; i++) {
        vector_random_cone(&direction, (const Vector *)&matrix.m[8], 1.0F,
                           EFFECT_TRUCK_SHOT_THROW_CLIMB);
        vector_set_length(&particle.velocity, &direction, 0.015F);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = random_fraction() * (TURN_RADIANS / 80);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

// the meshes grow through age 10. the draw sees an age one higher and shows
// none past 10, so the last growth is never seen
void effect_bullet_burst_update(Effect *effect)
{
    if (effect->age < 1) {
        effect_bullet_burst_emit_spun(effect);
    }
    if (effect->age < 5) {
        effect_bullet_burst_emit_scatter(effect);
    }
    if (effect->age < 2) {
        effect_bullet_burst_emit_drift(effect);
    }
    if (effect->age <= 10) {
        effect->bullet_burst.mesh_scale.x += 0.2F;
        effect->bullet_burst.mesh_scale.y += 0.3F;
        effect->bullet_burst.mesh_scale.z += 0.2F;
    }
}
