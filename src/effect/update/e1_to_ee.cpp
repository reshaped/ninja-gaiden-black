// the updates of EFFECT_DRAGN, EFFECT_ARW01_TRAIL, EFFECT_ARW01_HIT,
// EFFECT_RAY_FLARE, EFFECT_DROP_COLLECT, EFFECT_ROD_RISE, EFFECT_ROD_SPREAD,
// EFFECT_BREATH_PULSE, EFFECT_SCENE_BLOOD, EFFECT_OVERHEAD_OVERLAY,
// EFFECT_PLAYER_BLOOD_SPRAY, EFFECT_TOGGLE_OFF_FLASH, EFFECT_TOGGLE_FLASH,
// EFFECT_TITAN_SWORD and EFFECT_T_FIRE

#include <stdlib.h>
#include "actor/actor.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/start.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the index in screen_tints of the tint that EFFECT_TOGGLE_OFF_FLASH and
// EFFECT_TOGGLE_FLASH flash
#define EFFECT_TOGGLE_FLASH_TINT 2

void effect_dragn_plume_update(Effect *effect);
void effect_dragn_body_update(Effect *effect);
void effect_dragn_burst_update(Effect *effect);
// throw a particle that starts at from and flies toward to, both points in the
// space of unit's part. scale multiplies its width. it throws none where unit
// has no record of EFFECT_BLOOD, or the record no list
void effect_scene_blood_part_emit(Effect *effect, Unit *unit, int part,
                                  const float *from, const float *to,
                                  float scale);

// the play_steps at which an EFFECT_DRAGN_PLUME last stepped its meshes'
// animations. they move on once a step, however many plumes run
int effect_dragn_animated_at = 0;

void effect_dragn_update(Effect *effect)
{
    if (effect->unit && effect->unit->family != UNIT_NO_FAMILY &&
        effect->other && !effect->other->fresh &&
        effect->other->family != UNIT_NO_FAMILY) {
        // @hack spelling: case 0 duplicates the release after the switch
        switch (effect->dragn_variant) {
        case 0:
            effect_release(effect);
            return;
        case EFFECT_DRAGN_PLUME:
            effect_dragn_plume_update(effect);
            return;
        case EFFECT_DRAGN_BODY:
            effect_dragn_body_update(effect);
            return;
        case EFFECT_DRAGN_BURST:
            effect_dragn_burst_update(effect);
            return;
        }
    }
    effect_release(effect);
}

// the effect's model must have the nodes of meshes 0x53 and 0x54
void effect_dragn_plume_update(Effect *effect)
{
    short meshes[2] = {0x53, 0x54};
    if (effect_dragn_animated_at != play_steps) {
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            if (node->animations) {
                texture_animations_tick_inline(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_dragn_animated_at = play_steps;
    }
    if (effect->age > 72 || effect->age % 4 != 0) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.fall = -0.24F;
    particle.life = 72;
    // @hack redundant: color stored as particle_reset leaves it
    particle.color = OPAQUE_WHITE;
    particle.blend_op = BLEND_OP_REVERSE_SUBTRACT;
    particle.model = effect->model;
    particle.sets_states = 1;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.kind = EFFECT_DRAGN;
    particle.variant = EFFECT_DRAGN_PLUME;
    particle.mesh = 0x53;
    particle.unit = effect->unit;
    vector_set(&particle.velocity_scale, 0.98F, 0.99F, 0.98F, 1.0F);
    Vector spread;
    point_set(&spread, 0.0F, 0.0F, 0.0F);
    Vector away;
    vector_subtract(&away, &camera.position, &effect->dragn.ground_point);
    vector_set_length(&away, &away, -3.0F);
    away.y = 0.0F;
    for (int i = 0; i < 3; i++) {
        float size = random_fraction() * 5.0F + 10.0F;
        if (i > 0) {
            particle.blend_op = PARTICLE_BLEND_OP_KEEP;
            particle.model = effect->other->model;
            // @hack redundant: meshes and faces_camera stored as they stand
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.mesh = rand() % 2 + 0x55;
            particle.unit = effect->other;
            size *= 0.25F;
        }
        vector_set(&particle.size, size, size, size, 0.0F);
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 0.63F;
        offset.y = random_fraction() * 0.45F;
        offset.z = (random_fraction() - 0.5F) * 0.63F;
        vector_add(&particle.position, &effect->dragn.ground_point, &offset);
        particle.position.x = particle.position.x + away.x;
        particle.position.y += away.y;
        particle.position.z += away.z;
        vector_set_length(&particle.velocity, &offset, 0.08F);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        if (!particle_emit(meshes_sohei_magic_particles, &particle,
                           &spread.x)) {
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}

#define EFFECT_DRAGN_SPIN (TURN_RADIANS / 120)

void effect_dragn_body_update(Effect *effect)
{
    if (effect->age % 2 == 0) {
        Particle particle;
        particle_reset(&particle);
        float scale;
        // @hack spelling: the stores the arms share are written in each arm,
        // not once before the test
        // @hack redundant: each arm sets color to the value
        // particle_reset leaves
        if (effect->age % 4 == 0) {
            particle.life = 60;
            particle.color = OPAQUE_WHITE;
            particle.sets_states = 1;
            particle.fall = 0.0F;
            particle.blend_op = BLEND_OP_REVERSE_SUBTRACT;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.kind = EFFECT_DRAGN;
            particle.variant = EFFECT_DRAGN_BODY;
            particle.mesh = 0x53;
            particle.unit = effect->unit;
            scale = 12.0F;
        } else {
            particle.life = 60;
            particle.color = OPAQUE_WHITE;
            particle.sets_states = 1;
            particle.fall = 0.0F;
            particle.model = effect->other->model;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.kind = EFFECT_DRAGN;
            particle.variant = EFFECT_DRAGN_BODY;
            particle.mesh = effect->age % 8 == 2 ? 0x55 : 0x56;
            particle.unit = effect->unit;
            scale = 3.0F;
        }
        Vector spread;
        point_set(&spread, 0.0F, 0.0F, 0.0F);
        particle.position.x = effect->unit->points[EFFECT_DRAGN_PART].x;
        particle.position.y = effect->unit->points[EFFECT_DRAGN_PART].y;
        particle.position.z = effect->unit->points[EFFECT_DRAGN_PART].z;
        particle.vars[0].x = effect->unit->points[EFFECT_DRAGN_PART].x;
        particle.vars[0].y = effect->unit->points[EFFECT_DRAGN_PART].y;
        particle.vars[0].z = effect->unit->points[EFFECT_DRAGN_PART].z;
        particle.vars[0].w = 0.55F;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * EFFECT_DRAGN_SPIN;
        particle.velocity.x = random_fraction() - 0.5F;
        particle.velocity.y = random_fraction() - 0.5F;
        particle.velocity.z = random_fraction() - 0.5F;
        vector_set_length(&particle.velocity, &particle.velocity, 0.0025F);
        float size = (random_fraction() * 0.5F + 1.0F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(meshes_08_particles, &particle, &spread.x);
        effect_dragn_emit(effect->unit, effect->other);
    }
    Vector from;
    Vector to;
    vector_copy3(&from, &effect->unit->points[EFFECT_DRAGN_PART]);
    vector_copy3(&to, &effect->unit->points[EFFECT_DRAGN_PART]);
    from.y += 0.15F;
    to.y -= 0.15F;
    if (probe_segment_any_sight(&from.x, &to.x)) {
        int variant = EFFECT_DRAGN_BURST;
        effect_start(EFFECT_DRAGN, effect->unit, &variant, 1);
    }
}

void effect_dragn_burst_update(Effect *effect)
{
    Particle particle;
    particle_reset(&particle);
    particle.model = effect->model;
    particle.velocity_scale.x = 0.96F;
    particle.velocity_scale.y = 0.98F;
    particle.velocity_scale.z = 0.96F;
    // @hack redundant: color here, and unit and velocity_scale.w below, stored
    // as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.blend_op = BLEND_OP_REVERSE_SUBTRACT;
    particle.sets_states = 1;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.kind = EFFECT_DRAGN;
    particle.variant = EFFECT_DRAGN_BURST;
    particle.mesh = 0x53;
    particle.unit = 0;
    particle.velocity_scale.w = 1.0F;
    Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
    if (effect->age <= 28 && effect->age % 2 == 0) {
        particle.life = 40;
        if (effect->age > 22) {
            particle.life = 62 - effect->age;
        }
        particle.fall = -0.12F;
        Vector offset;
        offset.x = (random_fraction() - 0.5F) * 0.42F;
        offset.y = random_fraction() * 0.126F;
        offset.z = (random_fraction() - 0.5F) * 0.42F;
        vector_add(&particle.position, &effect->dragn.ground_point, &offset);
        vector_set_length(&particle.velocity, &offset, 0.075F);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float size = random_fraction() * 3.0F + 9.0F;
        vector_set(&particle.size, size, size, size, 0.0F);
        if (!particle_emit(meshes_sohei_magic_particles, &particle,
                           &spread.x)) {
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    if (effect->age <= 24 && effect->age % 2 == 0) {
        for (int i = 0; i < 4; i++) {
            particle.model = effect->model;
            particle.blend_op = BLEND_OP_REVERSE_SUBTRACT;
            particle.sets_states = 1;
            particle.variant = EFFECT_DRAGN_BURST;
            particle.mesh = 0x53;
            particle.unit = 0;
            particle.life = 48;
            if (effect->age > 18) {
                particle.life = 66 - effect->age;
            }
            particle.fall = -0.21F;
            Vector offset;
            offset.x = (random_fraction() - 0.5F) * 0.5F;
            offset.y = 0.0F;
            offset.z = (random_fraction() - 0.5F) * 0.5F;
            vector_add(&particle.position, &effect->dragn.ground_point,
                       &offset);
            vector_set_length(&particle.velocity, &offset, 0.15F);
            particle.angles.z = random_fraction() * TURN_RADIANS;
            float size = random_fraction() * 2.0F + 7.0F;
            vector_set(&particle.size, size, size, size, 0.0F);
            if (!particle_emit(meshes_sohei_magic_particles, &particle,
                               &spread.x)) {
                particle_emit(meshes_08_particles, &particle, &spread.x);
            }
            if (effect->age <= 18) {
                particle.blend_op = PARTICLE_BLEND_OP_KEEP;
                particle.sets_states = 0;
                particle.model = effect->other->model;
                particle.variant = EFFECT_DRAGN_FLICKER;
                particle.mesh = rand() % 2 + 0x57;
                particle.unit = effect->other;
                particle.fall = 0.0F;
                particle.life = rand() % 12 + 24;
                particle.angles.z = random_fraction() * TURN_RADIANS;
                particle.position.y += 0.35F;
                size = random_fraction() * 0.8F + 2.4F;
                vector_set(&particle.size, size, size, size, 0.0F);
                particle.position.x += particle.velocity.x;
                particle.position.y += particle.velocity.y;
                particle.position.z = particle.position.z + particle.velocity.z;
                if (!particle_emit(meshes_sohei_magic_particles, &particle,
                                   &spread.x)) {
                    particle_emit(meshes_08_particles, &particle, &spread.x);
                }
            }
        }
    }
}

#define EFFECT_ARW01_TRAIL_TRAIL_MOVE 1
#define EFFECT_ARW01_TRAIL_END_MOVE 4
#define EFFECT_ARW01_TRAIL_SCENE_TRAIL_AGE 470
#define EFFECT_ARW01_TRAIL_HELI_AGE 521

void effect_arw01_trail_update(Effect *effect)
{
    if (!effect->unit || effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (effect->unit->move == EFFECT_ARW01_TRAIL_TRAIL_MOVE) {
        if (effect->age % 2 == 0) {
            Vector forward;
            vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            EffectImpactStart start;
            vector_copy3(&start.position, &effect->unit->positions[0]);
            matrix_current_transform_direction(&start.direction.x, &forward.x);
            vector_set_length(&start.direction, &start.direction, 0.1F);
            start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
            effect_start(EFFECT_IMPACT, effect->unit, &start, 0);
        }
    } else if (scene_is_playing() &&
               scene_current == EFFECT_ARW01_TRAIL_SCENE) {
        if (effect->age == EFFECT_ARW01_TRAIL_HELI_AGE) {
            for (int i = 0; i < UNITS; i++) {
                Unit *unit = &units[i];
                if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_HELI) {
                    effect_start(EFFECT_ARW01_HIT, effect->unit, unit, 0);
                    return;
                }
            }
        } else if (effect->age >= EFFECT_ARW01_TRAIL_SCENE_TRAIL_AGE &&
                   effect->age % 2 == 0) {
            Vector forward;
            vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            EffectImpactStart start;
            vector_copy3(&start.position, &effect->unit->points[0]);
            matrix_current_transform_direction(&start.direction.x, &forward.x);
            vector_set_length(&start.direction, &start.direction, 0.1F);
            start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
            effect_start(EFFECT_IMPACT, effect->unit, &start, 0);
        }
    } else if (effect->unit->move == EFFECT_ARW01_TRAIL_END_MOVE) {
        effect_release(effect);
    }
}

#define EFFECT_ARW01_HIT_SPIN (TURN_RADIANS / 20)
#define EFFECT_ARW01_HIT_RUMBLE_KIND 0x30
#define EFFECT_ARW01_HIT_RUMBLE_PRIORITY 6
#define EFFECT_ARW01_HIT_SCENE_SOUND                                           \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ARW00, 2) | SOUND_CUT_BY_HIT)

void effect_arw01_hit_update(Effect *effect)
{
    effect->arw01_hit.mesh_scale.w =
        1.0F - (float)effect->age / (float)effect->life;
    effect->arw01_hit.mesh_scale.x += 0.05F;
    effect->arw01_hit.mesh_scale.y += 0.05F;
    effect->arw01_hit.mesh_scale.z += 0.05F;
    if (effect->age == 1) {
        EffectImpactStart start;
        vector_copy3(&start.position, &effect->arw01_hit.hit_point);
        vector_set_length(&start.direction, &effect->arw01_hit.direction, 0.1F);
        start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
        effect_start(EFFECT_IMPACT, effect->unit, &start, 0);
    }
    if (effect->arw01_hit_words.struck_variant == EFFECT_BLOOD_SPARKS) {
        if (effect->other && !effect->other->fresh &&
            effect->other->family != UNIT_NO_FAMILY &&
            effect->other->kind != CHAR_TRUCK &&
            effect->other->kind != CHAR_TRU_K &&
            effect->other->kind != CHAR_UFO && effect->age >= 1 &&
            effect->age < 5) {
            float scale = 1.2F;
            if (effect->other->kind == CHAR_HELI) {
                scale = 2.4F;
            }
            Vector side;
            vector_cross(&side, &axis_y, &effect->arw01_hit.direction);
            vector_set_length(&side, &side, (random_fraction() - 0.5F) * 2.0F);
            side.y = (random_fraction() - 0.5F) * scale;
            // the burst stands about local_hit_point, so it follows other
            Vector at;
            point_transform(&at.x, &effect->arw01_hit.local_hit_point.x,
                            &effect->other->matrices[0]);
            vector_add(&at, &effect->other->positions[0], &at);
            vector_add(&at, &side, &at);
            vector_scale(&side, &effect->arw01_hit.direction,
                         random_fraction() * 0.6F + 1.0F);
            vector_subtract(&at, &at, &side);
            effect_body_puffs_emit_burst(0, &at.x, scale * 0.8F, 24);
            if (effect->age == 2) {
                if (scene_is_playing()) {
                    effect_sound(EFFECT_ARW01_HIT, EFFECT_ARW01_HIT_SCENE_SOUND,
                                 &at, effect->unit - units, 0);
                }
                // @bug memory: a foreground rumble request retains the address
                // of the local point at. later steps read stale stack data for
                // the distance to the player, so falloff can give full, partial
                // or zero rumble
#ifdef NGB_ARM64
                // the xbox value is unknown. keep the burst's own place
                static Vector rumble_at;
                rumble_at = at;
                rumble_request_set(player_pads[0], EFFECT_ARW01_HIT_RUMBLE_KIND,
                                   EFFECT_ARW01_HIT_RUMBLE_PRIORITY, 0,
                                   &rumble_at.x);
#else
                rumble_request_set(player_pads[0], EFFECT_ARW01_HIT_RUMBLE_KIND,
                                   EFFECT_ARW01_HIT_RUMBLE_PRIORITY, 0, &at.x);
#endif
            }
        }
    }
    if (effect->age > 10 || effect->age % 2 != 0) {
        return;
    }
    int count = 4;
    float speed = 0.15F;
    float size_least;
    float size_range;
    Particle particle;
    particle_reset(&particle);
    vector_add(&particle.position, &effect->arw01_hit.hit_point,
               &effect->arw01_hit.direction);
    Vector spread = {0.5F, 0.0F, 0.5F, 0.0F};
    // @hack redundant: unit stored in each case as particle_reset leaves it
    switch (effect->arw01_hit_words.struck_variant) {
    case EFFECT_BLOOD_SPARKS: {
        particle.model = effect->model;
        particle.meshes = 0;
        particle.faces_camera = 1;
        particle.kind = EFFECT_ARW01_HIT;
        particle.variant = EFFECT_BLOOD_SPARKS;
        particle.mesh = rand() % 4 + 0x63;
        particle.unit = 0;
        particle.spin.z = (random_fraction() - 0.5F) * EFFECT_ARW01_HIT_SPIN;
        unsigned short kind = effect->other->kind;
        if (kind == CHAR_TRUCK || kind == CHAR_TRU_K || kind == CHAR_UFO) {
            size_range = 0.5F;
            speed = 0.36F;
            particle.fall = 0.48F;
            count = 6;
            size_least = 1.0F;
            particle.life = 36;
            vector_set(&particle.velocity_scale, 0.955F, 0.985F, 0.955F, 1.0F);
        } else if (kind == CHAR_HELI) {
            vector_copy3(&particle.position, &effect->arw01_hit.hit_point);
            particle.life = 24;
            size_least = 1.2F;
            size_range = 0.6F;
            speed = -0.96F;
            count = effect->age > 4 ? 0 : 32;
            particle.fall = 1.0F;
            vector_set(&particle.velocity_scale, 0.88F, 0.88F, 0.88F, 1.0F);
        } else {
            vector_copy3(&particle.position, &effect->arw01_hit.hit_point);
            particle.life = 24;
            size_least = 0.75F;
            size_range = 0.325F;
            speed = -0.64F;
            count = effect->age > 4 ? 0 : 32;
            particle.fall = 0.72F;
            vector_set(&particle.velocity_scale, 0.88F, 0.88F, 0.88F, 1.0F);
        }
        break;
    }
    case EFFECT_BLOOD_VARIANT_CC:
        particle.fall = 0.3F;
        particle.model = effect->model;
        particle.variant = EFFECT_BLOOD_VARIANT_CC;
        particle.mesh = 0x1b;
        particle.life = 30;
        particle.meshes = 0;
        particle.faces_camera = 1;
        particle.kind = EFFECT_ARW01_HIT;
        particle.unit = 0;
        vector_set(&particle.velocity_scale, 0.98F, 0.99F, 0.98F, 1.0F);
        size_least = 2.0F;
        size_range = 1.0F;
        break;
    case EFFECT_BLOOD_PLAIN:
        particle.fall = 0.15F;
        particle.model = effect->model;
        particle.variant = EFFECT_BLOOD_PLAIN;
        particle.mesh = 0x42;
        particle.life = 30;
        particle.meshes = 0;
        particle.faces_camera = 1;
        particle.kind = EFFECT_ARW01_HIT;
        particle.unit = 0;
        vector_set(&particle.velocity_scale, 0.98F, 0.99F, 0.98F, 1.0F);
        size_least = 2.0F;
        size_range = 1.0F;
        break;
    default:
        return;
    }
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > 0.98F ||
        part_draw_count_before * (1.0F / PART_DRAWS) > 0.98F) {
        count = 0;
    } else if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > 0.9F ||
               part_draw_count_before * (1.0F / PART_DRAWS) > 0.9F) {
        count >>= 1;
    }
    for (int i = 0; i < count; i++) {
        // a velocity within 54 degrees of direction, or of its reverse where
        // speed is below 0
        vector_random_cone(&particle.velocity, &effect->arw01_hit.direction,
                           1.0F, TURN_RADIANS / 10);
        vector_set_length(&particle.velocity, &particle.velocity, speed);
        float size = random_fraction() * size_range + size_least;
        vector_set(&particle.size, size, size, size, 1.0F);
        particle.angles.z = (random_fraction() - 0.5F) * TURN_RADIANS;
        particle_emit(meshes_sohei_magic_particles, &particle, &spread.x);
    }
}

void effect_ray_flare_update(Effect *effect)
{
    for (int i = 0; i < EFFECT_RAY_FLARE_GLOWS; i++) {
        EffectRayFlareCycle *cycle = &effect->ray_flare.glows[i];
        cycle->step += 1.0F;
        if (cycle->step >= cycle->steps) {
            cycle->step = 0.0F;
            cycle->steps = EFFECT_RAY_FLARE_CYCLE;
            cycle->turn = (random_fraction() - 0.5F) * TURN_RADIANS;
        }
    }
    for (int i = 0; i < EFFECT_RAY_FLARE_RAYS + 1; i++) {
        EffectRayFlareCycle *cycle = &effect->ray_flare.rays[i];
        cycle->step += 1.0F;
        if (cycle->step >= cycle->steps) {
            cycle->step = 0.0F;
            cycle->steps = EFFECT_RAY_FLARE_CYCLE;
            cycle->turn = (random_fraction() - 0.5F) * TURN_RADIANS;
        }
    }
}

void effect_drop_collect_update(Effect *effect)
{
    float t = (float)effect->age / (float)effect->life;
    effect->drop_collect.meshes[0].scale = lerp(0.2F, 1.5F, t);
    effect->drop_collect.meshes[0].turn += 0.1F;
    effect->drop_collect.meshes[0].alpha = 1.0F - t;
    effect->drop_collect.meshes[1].scale = lerp(0.2F, 2.1F, t);
    effect->drop_collect.meshes[1].turn -= 0.02F;
    effect->drop_collect.meshes[1].alpha = 1.0F - t;
}

void effect_rod_rise_update(Effect *effect)
{
    float t = (float)effect->age / (float)effect->life;
    effect->position.y += 0.035F;
    float scale = (t + 1.0F) * 2.0F;
    effect->rod_rise.width_scale = scale;
    effect->rod_rise.height_scale = scale;
    effect->rod_rise.turn += 0.1F;
    effect->rod_rise.alpha = 1.0F - t;
}

#define EFFECT_ROD_SPREAD_GROW_STEPS 5
#define EFFECT_ROD_SPREAD_FADE_AGE 65

void effect_rod_spread_update(Effect *effect)
{
    int age = effect->age;
    float from;
    float to;
    float t;
    float alpha;
    if (age < EFFECT_ROD_SPREAD_GROW_STEPS) {
        from = 0.0F;
        to = 1.0F;
        float left = 1.0F - age * (1.0F / EFFECT_ROD_SPREAD_GROW_STEPS);
        t = 1.0F - left * left;
        alpha = t;
    } else if (age < EFFECT_ROD_SPREAD_FADE_AGE) {
        from = 1.0F;
        to = 1.0F;
        // @hack redundant: t worked out for a lerp from 1 to 1
        t = (age - EFFECT_ROD_SPREAD_GROW_STEPS) *
            (1.0F /
             (EFFECT_ROD_SPREAD_FADE_AGE - EFFECT_ROD_SPREAD_GROW_STEPS));
        alpha = 1.0F;
    } else {
        from = 1.0F;
        to = 4.0F;
        t = (float)(age - EFFECT_ROD_SPREAD_FADE_AGE) /
            (float)(effect->life - EFFECT_ROD_SPREAD_FADE_AGE);
        t = t * t;
        alpha = 1.0F - t;
    }
    effect->rod_spread.width_scale = lerp(from, to, t);
    effect->rod_spread.height_scale = 1.0F;
    effect->rod_spread.alpha = alpha;
}

// the steps EFFECT_BREATH stays off, and then on
#define EFFECT_BREATH_PULSE_OFF_STEPS 40
#define EFFECT_BREATH_PULSE_ON_STEPS 20

void effect_breath_pulse_update(Effect *effect)
{
    if (!effect->breath_pulse_words.breath_on) {
        if (effect->age == EFFECT_BREATH_PULSE_OFF_STEPS) {
            effect_request(EFFECT_BREATH, effect->unit, 0, 1);
            effect->breath_pulse_words.breath_on = 1;
            effect->age = 0;
        }
    } else if (effect->age == EFFECT_BREATH_PULSE_ON_STEPS) {
        effect_request(EFFECT_BREATH, effect->unit, 0, 0);
        effect->breath_pulse_words.breath_on = 0;
        effect->age = 0;
    }
}

#define EFFECT_SCENE_BLOOD_SHORT_SCENE 0x6b
#define EFFECT_SCENE_BLOOD_SHRINK_SCENE 0x6e

void effect_scene_blood_update(Effect *effect)
{
    Vector from = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector to = {0.0F, 0.0F, 0.3F, 0.0F};
    // the effect throws at the ages from bounds[0] to bounds[1], and from
    // bounds[2] to bounds[3]
    int bounds[4] = {0, 10, 25, 40};
    Unit *unit = &units[0];
    float scale = 1.0F;
    if (scene_is_playing() && scene_current == EFFECT_SCENE_BLOOD_SHORT_SCENE &&
        effect->unit->kind == CHAR_S_KAG) {
        Vector start = {-0.5F, 0.0F, 0.1F};
        Vector end = {-0.5F, 0.0F, -0.2F};
        bounds[1] = 1;
        bounds[2] = 0;
        bounds[3] = 1;
        vector_copy3(&from, &start);
        vector_copy3(&to, &end);
        unit = effect->unit;
    } else if (effect->unit->kind == CHAR_M_ARM) {
        bounds[1] = 20;
        bounds[2] = 0;
        bounds[3] = 20;
        vector_set_xyz(&from, 0.0F, 0.0F, 0.1F);
        vector_set_xyz(&to, 0.0F, 0.0F, -0.2F);
    } else if (effect->unit->kind == CHAR_S_KAG) {
        bounds[1] = 10;
        bounds[2] = 0;
        bounds[3] = 10;
        vector_set_xyz(&from, 0.0F, 0.0F, 0.1F);
        vector_set_xyz(&to, 0.0F, 0.0F, -0.2F);
    } else if (scene_current == EFFECT_SCENE_BLOOD_SHRINK_SCENE) {
        unit = effect->unit;
        scale = 1.0F - effect->age * 0.05F;
        bounds[1] = 20;
        bounds[2] = 0;
        bounds[3] = 20;
        vector_set_xyz(&from, 0.0F, 0.2F, 0.0F);
        vector_set_xyz(&to, -0.2F, -0.1F, 0.1F);
    } else if (effect->age >= bounds[2] && effect->age <= bounds[3]) {
        from.y = 0.1F;
        to.y = 0.1F;
    }
    // @hack redundant: from and to taken through part 0's matrix into
    // moved_from and moved_to, which nothing reads
    Vector moved_from;
    Vector moved_to;
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_transform_point(&moved_from.x, &from.x);
    matrix_current_transform_point(&moved_to.x, &to.x);
    matrix_pop(1);
    if ((effect->age >= bounds[0] && effect->age <= bounds[1]) ||
        (bounds[2] <= effect->age && effect->age <= bounds[3])) {
        effect_scene_blood_part_emit(effect, unit, 0, &from.x, &to.x, scale);
    }
}

void effect_scene_blood_part_emit(Effect *effect, Unit *unit, int part,
                                  const float *from, const float *to,
                                  float scale)
{
    Vector position;
    Vector point;
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    matrix_current_transform_point(&position.x, from);
    matrix_current_transform_point(&point.x, to);
    matrix_pop(1);
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color, sets_states, faces_camera and collides stored
    // as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->unit;
    particle.kind = EFFECT_SWAT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = list->meshes;
    particle.mesh = particle.meshes->first;
    particle.alpha = 0.0F;
    particle.trail_count = 2;
    particle.sets_states = 0;
    particle.faces_camera = 0;
    particle.fades_near = 0;
    particle.life = list->meshes->life;
    particle.fall = 0.4F;
    particle.collides = 0;
    float size = (random_fraction() * 0.3F + 0.5F) * 3.0F;
    vector_set(&particle.size, size * scale, size, size, 0.0F);
    Vector spread = {0.0F, 0.0F, 0.5F, 1.0F};
    Vector direction;
    vector_subtract(&direction, &point, &position);
    vector_normalize(&direction, &direction);
    vector_copy3(&particle.position, &position);
    // @hack redundant: a loop of one pass
    for (int i = 0; i < 1; i++) {
        Vector push;
        __declspec(align(16)) Matrix axes;
        vector_scale(&push, &direction, 0.1F);
        vector_copy3(&particle.velocity, &push);
        {
            Vector x_axis;
            Vector y_axis;
            Vector z_axis;
            // @bug logic: the third view row supplies z_axis. it matches the
            // camera direction with no tilt or roll, but can diverge by up to
            // twice the tilt angle
            vector_normalize(&z_axis,
                             (const Vector *)&camera_matrices.view._31);
            vector_cross_inline(&x_axis, &particle.velocity, &z_axis);
            vector_normalize(&x_axis, &x_axis);
            vector_cross_inline(&y_axis, &z_axis, &x_axis);
            vector_normalize(&y_axis, &y_axis);
            matrix_copy_inline(&axes, &matrix_base);
            matrix_set_axes(&axes, &x_axis, &y_axis, &z_axis);
        }
        matrix_angles_float_root(&axes, &particle.angles.x);
        particle_emit(list, &particle, &spread.x);
    }
}

// alpha is 0.4 directly overhead and zero at 15 degrees from vertical. beyond
// 15 degrees it goes negative
void effect_overhead_overlay_update(Effect *effect)
{
    Vector to_unit;
    vector_subtract(&to_unit, &effect->unit->positions[0],
                    &units[0].positions[0]);
    vector_normalize(&to_unit, &to_unit);
    float angle = vector_angle_radians(&to_unit, &axis_y);
    effect->overhead_overlay.overlay_alpha =
        (1.0F - angle * (12.0F / HALF_TURN_RADIANS)) * 0.4F;
}

// the particle's y axis is the way it flies, and its z axis the way to the
// camera from the effect's position, made square to y
void effect_player_blood_spray_update(Effect *effect)
{
    Vector from = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector to = {0.0F, 0.0F, 0.3F, 0.0F};
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(effect->unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color, sets_states, faces_camera and collides stored
    // as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->unit;
    particle.kind = EFFECT_SWAT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = list->meshes;
    particle.mesh = particle.meshes->first;
    particle.trail_count = 2;
    particle.sets_states = 0;
    particle.faces_camera = 0;
    particle.fades_near = 0;
    particle.alpha = 0.0F;
    particle.life = list->meshes->life;
    particle.fall = 0.4F;
    particle.collides = 0;
    float size = (random_fraction() * 0.3F + 0.5F) * 3.0F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread = {0.0F, 0.0F, 0.5F, 1.0F};
    matrix_stack_push();
    matrix_load_at(&units[0].matrices[0], units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector position;
    Vector point;
    matrix_current_transform_point(&position.x, &from.x);
    matrix_current_transform_point(&point.x, &to.x);
    matrix_pop(1);
    Vector direction;
    vector_subtract(&direction, &point, &position);
    vector_normalize(&direction, &direction);
    vector_copy3(&particle.position, &position);
    // @hack redundant: a loop of one pass
    for (int i = 0; i < 1; i++) {
        Vector velocity;
        __declspec(align(16)) Matrix axes;
        vector_scale(&velocity, &direction, 0.1F);
        vector_copy3(&particle.velocity, &velocity);
        {
            Vector x_axis;
            Vector z_axis;
            Vector y_axis;
            Vector toward;
            vector_normalize(&y_axis, &particle.velocity);
            vector_subtract(&toward, &camera.position, &effect->position);
            vector_cross_inline(&x_axis, &y_axis, &toward);
            vector_normalize(&x_axis, &x_axis);
            vector_cross_inline(&z_axis, &x_axis, &y_axis);
            vector_normalize(&z_axis, &z_axis);
            matrix_copy_inline(&axes, &matrix_base);
            matrix_set_axes(&axes, &x_axis, &y_axis, &z_axis);
        }
        matrix_angles_float_root(&axes, &particle.angles.x);
        particle_emit(list, &particle, &spread.x);
    }
}

// fade the tint in and out. the effect stays active at zero alpha afterward
void effect_toggle_off_flash_update(Effect *effect)
{
    if (effect->age == 0) {
        screen_tint_start(EFFECT_TOGGLE_FLASH_TINT, SCREEN_TINT_WHITE,
                          SCREEN_TINT_HELD, 0, -1, 0);
        screen_tint_fade_to(EFFECT_TOGGLE_FLASH_TINT,
                            effect->toggle_flash_words.fade_steps,
                            effect->toggle_flash_words.flash_alpha);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
    } else if (effect->age == effect->toggle_flash_words.fade_steps) {
        screen_tint_start(EFFECT_TOGGLE_FLASH_TINT, SCREEN_TINT_WHITE,
                          SCREEN_TINT_HELD,
                          effect->toggle_flash_words.flash_alpha, -1, 0);
        screen_tint_fade_to(EFFECT_TOGGLE_FLASH_TINT,
                            effect->toggle_flash_words.fade_steps, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
    }
}

// @hack link: repeats the code of effect_toggle_off_flash_update.
// effects_update could call that function for both kinds. the copy keeps
// effects_update's cases for EFFECT_TOGGLE_OFF_FLASH and
// EFFECT_TOGGLE_FLASH apart
void effect_toggle_flash_update(Effect *effect)
{
    if (effect->age == 0) {
        screen_tint_start(EFFECT_TOGGLE_FLASH_TINT, SCREEN_TINT_WHITE,
                          SCREEN_TINT_HELD, 0, -1, 0);
        screen_tint_fade_to(EFFECT_TOGGLE_FLASH_TINT,
                            effect->toggle_flash_words.fade_steps,
                            effect->toggle_flash_words.flash_alpha);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
    } else if (effect->age == effect->toggle_flash_words.fade_steps) {
        screen_tint_start(EFFECT_TOGGLE_FLASH_TINT, SCREEN_TINT_WHITE,
                          SCREEN_TINT_HELD,
                          effect->toggle_flash_words.flash_alpha, -1, 0);
        screen_tint_fade_to(EFFECT_TOGGLE_FLASH_TINT,
                            effect->toggle_flash_words.fade_steps, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
    }
}

#define EFFECT_TITAN_SWORD_SCRIPT 0x8020

void effect_titan_sword_update(Effect *effect)
{
    if (random_fraction() < 0.6F) {
        actor_take(effect->unit, EFFECT_TITAN_SWORD_SCRIPT, 0, 0, 0);
    }
}

#define EFFECT_T_FIRE_END_MOVE 2
#define EFFECT_T_FIRE_END_SCRIPT 0x8400

void effect_t_fire_update(Effect *effect)
{
    Unit *unit = effect->unit;
    if (unit && unit->move == EFFECT_T_FIRE_END_MOVE) {
        actor_take(unit, EFFECT_T_FIRE_END_SCRIPT, 0, 0, 0);
        effect_release(effect);
    }
}
