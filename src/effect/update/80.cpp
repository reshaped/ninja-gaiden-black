// the update of kind 0x80, by its variant, and the flakes that EFFECT_80_FLAKES
// and EFFECT_DEFEAT_FLAKES throw

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "effect/kinds.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/decision_block.h"
#include "character/state.h"
#include "effect/effect.h"
#include "effect/update.h"
#include "lighting/effect_light.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "particle/spray.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "render/vertex.h"
#include "stage/ids.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_80_whirl_update(Effect *effect);
void effect_80_ripple_update(Effect *effect);

// the play_steps at which an effect of the variant last stepped and queued its
// model's texture animations
int effect_80_whirl_animated_at;
int effect_80_ripple_animated_at;

void effect_80_update(Effect *effect)
{
    switch (effect->variant) {
    case EFFECT_80_WHIRL:
        effect_80_whirl_update(effect);
        break;
    case EFFECT_80_FLAKES:
        effect_flakes_throw(effect);
        break;
    case EFFECT_80_RIPPLE:
        effect_80_ripple_update(effect);
        break;
    case EFFECT_80_PUFFS:
        effect_defeat_puffs_update(effect);
        break;
    }
}

#define EFFECT_80_WHIRL_SHAKE_AGE 18 // the camera shakes at this age
// the camera shake that plays shake curve 16 upward
#define EFFECT_80_WHIRL_SHAKE 25

void effect_80_whirl_update(Effect *effect)
{
    short meshes[5] = {0, 1, 2, 3, 4};
    // @bug logic: one guard serves every whirl. where two on two units update
    // in one step, the second's model is neither stepped nor queued. its meshes
    // draw that step without their animated textures
    if (effect_80_whirl_animated_at != play_steps) {
        for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: a missing mesh node leaves node null. this reads
            // animations without checking
            if (node->animations) {
                texture_animations_tick_inline(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_80_whirl_animated_at = play_steps;
    }
    effect->kind_80_whirl.upright_copy.y += 8.0F;
    effect->kind_80_whirl.opposite_upright_copy.y += 8.0F;
    effect->kind_80_whirl.slow_copy.x += 0.35F;
    effect->kind_80_whirl.slow_copy.y += 1.4F;
    effect->kind_80_whirl.slow_copy.z += 0.35F;
    effect->kind_80_whirl.slow_copy_back.x -= 0.35F;
    effect->kind_80_whirl.slow_copy_back.y -= 1.4F;
    effect->kind_80_whirl.slow_copy_back.z -= 0.35F;
    effect->kind_80_whirl.middle_copy.x += 7.0F * 0.3F;
    effect->kind_80_whirl.middle_copy.y += 7.0F;
    effect->kind_80_whirl.middle_copy.z -= 7.0F * 0.3F;
    effect->kind_80_whirl.middle_copy_back.x -= 7.0F * 0.3F;
    effect->kind_80_whirl.middle_copy_back.y -= 7.0F;
    effect->kind_80_whirl.middle_copy_back.z += 7.0F * 0.3F;
    effect->kind_80_whirl.fast_copy.x += 14.0F * 0.3F;
    effect->kind_80_whirl.fast_copy.y -= 14.0F;
    effect->kind_80_whirl.fast_copy.z -= 14.0F * 0.3F;
    effect->kind_80_whirl.fast_copy_back.x -= 14.0F * 0.3F;
    effect->kind_80_whirl.fast_copy_back.y += 14.0F;
    effect->kind_80_whirl.fast_copy_back.z += 14.0F * 0.3F;
    effect->kind_80_whirl.mesh_1_late_turn += 2.0F;
    effect->kind_80_whirl.upright_copy.w += 0.02F;
    effect->kind_80_whirl.opposite_upright_copy.w += 0.02F;
    effect->kind_80_whirl.slow_copy.w += 0.02F;
    effect->kind_80_whirl.slow_copy_back.w += 0.02F;
    effect->kind_80_whirl.middle_copy.w += 0.02F;
    effect->kind_80_whirl.middle_copy_back.w += 0.02F;
    effect->kind_80_whirl.fast_copy.w += 0.02F;
    effect->kind_80_whirl.fast_copy_back.w += 0.02F;
    // the slow pair of copies fades in from age 0 and out from 11, the middle
    // pair from 2 and 13, and the fast pair from 4 and 15. from age 15 the
    // alphas may fall below 0
    if (effect->age >= 15) {
        effect->kind_80_whirl.mesh_1_late_size += 0.1F;
        // @hack redundant: age is already at least 15, so both tests pass
        if (effect->age >= 11) {
            effect->kind_80_whirl.slow_copy_alpha -= 0.1F;
            effect->kind_80_whirl.slow_copy_back_alpha -= 0.1F;
        }
        if (effect->age >= 13) {
            effect->kind_80_whirl.middle_copy_alpha -= 0.1F;
            effect->kind_80_whirl.middle_copy_back_alpha -= 0.1F;
        }
        effect->kind_80_whirl.fast_copy_alpha -= 0.1F;
        effect->kind_80_whirl.fast_copy_back_alpha -= 0.1F;
    } else {
        if (effect->age >= 11) {
            effect->kind_80_whirl.slow_copy_alpha -= 0.1F;
            effect->kind_80_whirl.slow_copy_back_alpha -= 0.1F;
        } else {
            effect->kind_80_whirl.slow_copy_alpha += 0.1F;
            effect->kind_80_whirl.slow_copy_back_alpha += 0.1F;
        }
        if (effect->age >= 13) {
            effect->kind_80_whirl.middle_copy_alpha -= 0.1F;
            effect->kind_80_whirl.middle_copy_back_alpha -= 0.1F;
        } else if (effect->age >= 2) {
            effect->kind_80_whirl.middle_copy_alpha += 0.1F;
            effect->kind_80_whirl.middle_copy_back_alpha += 0.1F;
        }
        if (effect->age >= 4) {
            effect->kind_80_whirl.fast_copy_alpha += 0.1F;
            effect->kind_80_whirl.fast_copy_back_alpha += 0.1F;
        }
        LEVEL_CLAMP_TO(effect->kind_80_whirl.slow_copy_alpha, 0.9F);
        LEVEL_CLAMP_TO(effect->kind_80_whirl.slow_copy_back_alpha, 0.9F);
        LEVEL_CLAMP_TO(effect->kind_80_whirl.middle_copy_alpha, 0.9F);
        LEVEL_CLAMP_TO(effect->kind_80_whirl.middle_copy_back_alpha, 0.9F);
        LEVEL_CLAMP_TO(effect->kind_80_whirl.fast_copy_alpha, 0.9F);
        LEVEL_CLAMP_TO(effect->kind_80_whirl.fast_copy_back_alpha, 0.9F);
    }
    if (!(effect->age & 1) && effect->age < 6) {
        Particle particle;
        Vector spread = {0.0F};
        Vector toward;
        vector_subtract(&toward, &camera.position, &effect->position);
        vector_set_length(&toward, &toward, 0.5F);
        animated_model_particles->meshes_end = PARTICLE_MESHES_REMOVE;
        animated_model_particles->wind = 0.0F;
        matrix_stack_push();
        matrix_load_at(effect->unit->matrices, effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        Vector centre;
        vector_copy3(&centre, (Vector *)&matrix_current._41);
        matrix_stack_pop();
        // way is random, within 45 degrees of level. it offsets a particle's
        // start from the centre. the first and third loops also throw along it,
        // with an added rise, and the second leaves the particle still
        for (int i = 0; i < 2; i++) {
            particle_reset(&particle);
            particle.life = 40;
            // @hack redundant: color and bounce repeat the reset defaults, as
            // do velocity in the second loop and sets_states in the third
            particle.color = OPAQUE_WHITE;
            particle.fall = 0.0F;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.kind = EFFECT_CHARACTER_VARIANT;
            particle.sets_states = 1;
            particle.faces_camera = 1;
            particle.alpha = 0.0F;
            particle.mesh = 5;
            float speed = random_fraction() * 0.5F;
            speed += 0.5F;
            float degrees = rand() / 32768.0F;
            degrees *= TURN_DEGREES;
            float rise, level;
            angle_sin_cos(angle_from_degrees_by_reciprocal(
                              random_fraction() * 90.0F - 45.0F),
                          &rise, &level);
            int turn = angle_from_degrees_by_reciprocal(degrees);
            Vector way;
            way.x = sin(angle_radians(turn)) * level * speed;
            way.y = rise * speed;
            way.z = cos(angle_radians(turn)) * level * speed;
            particle.position.x = way.x * 0.3F + centre.x;
            particle.position.y =
                way.y * 0.3F + centre.y - 1.3F + random_fraction() * 0.7F;
            particle.position.z = way.z * 0.3F + centre.z;
            way.y += 0.5F;
            particle.velocity.x = way.x * 0.01F;
            particle.velocity.y = way.y * 0.01F + 0.005F;
            particle.velocity.z = way.z * 0.01F;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z =
                (random_fraction() * 0.01F - 0.005F) * TURN_RADIANS;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.2F + 0.58F;
            particle.bounce = 0.0F;
            vector_add(&particle.position, &toward, &particle.position);
            particle_emit(animated_model_particles, &particle, &spread.x);
            particle.position.y += 0.8F;
            particle_emit(animated_model_particles, &particle, &spread.x);
        }
        for (int i = 0; i < 2; i++) {
            particle_reset(&particle);
            particle.life = 32;
            particle.color = OPAQUE_WHITE;
            particle.fall = 0.0F;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.kind = EFFECT_CHARACTER_VARIANT;
            particle.sets_states = 1;
            particle.faces_camera = 1;
            particle.alpha = 0.0F;
            particle.mesh = 6;
            float speed = random_fraction() * 0.5F;
            speed += 0.5F;
            float degrees = rand() / 32768.0F;
            degrees *= TURN_DEGREES;
            float rise, level;
            // @hack link: switching sin_cos_single to angle_sin_cos changes the
            // code generated for the caller, effect_80_update
            sin_cos_single(angle_radians(angle_from_degrees_by_reciprocal(
                               random_fraction() * 90.0F - 45.0F)),
                           &rise, &level);
            int turn = angle_from_degrees_by_reciprocal(degrees);
            Vector way;
            way.x = sin(angle_radians(turn)) * level * speed;
            way.y = rise * speed;
            way.z = cos(angle_radians(turn)) * level * speed;
            particle.position.x = way.x * 0.3F + centre.x;
            particle.position.y =
                way.y * 0.3F + centre.y - 1.6F + random_fraction();
            particle.position.z = way.z * 0.3F + centre.z;
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.1F + 0.4F;
            particle.bounce = 0.0F;
            vector_add(&particle.position, &toward, &particle.position);
            particle_emit(animated_model_particles, &particle, &spread.x);
        }
        for (int i = 0; i < 2; i++) {
            particle_reset(&particle);
            particle.life = 36;
            particle.color = OPAQUE_WHITE;
            particle.fall = -0.001F;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.kind = EFFECT_CHARACTER_VARIANT;
            particle.sets_states = 0;
            particle.faces_camera = 1;
            particle.alpha = 0.0F;
            particle.mesh = 7;
            float speed = random_fraction() * 0.5F;
            speed += 0.5F;
            float degrees = rand() / 32768.0F;
            degrees *= TURN_DEGREES;
            float rise, level;
            angle_sin_cos(angle_from_degrees_by_reciprocal(
                              random_fraction() * 90.0F - 45.0F),
                          &rise, &level);
            int turn = angle_from_degrees_by_reciprocal(degrees);
            Vector way;
            way.x = sin(angle_radians(turn)) * level * speed;
            way.y = rise * speed;
            way.z = cos(angle_radians(turn)) * level * speed;
            particle.position.x = way.x * 0.3F + centre.x;
            particle.position.y =
                way.y * 0.3F + centre.y - 0.8F + random_fraction();
            particle.position.z = way.z * 0.3F + centre.z;
            particle.velocity.x = way.x * 0.01F;
            particle.velocity.y = way.y * 0.01F + 0.005F;
            particle.velocity.z = way.z * 0.01F;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.2F + 1.2F;
            particle.bounce = 0.0F;
            vector_add(&particle.position, &toward, &particle.position);
            particle_emit(animated_model_particles, &particle, &spread.x);
        }
    }
    float fade = 1.0F - effect->age * (1.0F / EFFECT_80_WHIRL_LIGHT_STEPS);
    effect_light_set_color(effect->light, fade * 4.0F, fade * 3.0F,
                           fade * 2.0F);
    if (effect->age == EFFECT_80_WHIRL_SHAKE_AGE) {
        camera_rig_shake_at(camera_system.current, EFFECT_80_WHIRL_SHAKE,
                            &effect->position.x);
    }
}

#define ANGLE_FROM_DEGREES(degrees)                                            \
    ((int)(((degrees) * ANGLE_TURN) * (1.0F / TURN_DEGREES)) & (ANGLE_TURN - 1))

// the mesh_run of a flake that keeps its mesh
#define EFFECT_FLAKE_NO_RUN 0xffffffff
// the steps a flake shows each mesh of its run
#define EFFECT_FLAKE_MESH_STEPS 2

// emit flakes every fourth step and add sparks during the first half of the
// effect. runs 1 and 2 add a companion from run 4 to the flake count. a first
// flake from either run on a nonzero part also adds a third flake
//
// the four-step cadence allows one spray with 7 to 10 steps left.
// EFFECT_DEFEAT_FLAKES stops calling this routine 36 steps before expiry and
// misses the spray
void effect_flakes_throw(Effect *effect)
{
    unsigned short meshes[4];
    Particle particle;
    Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
    Vector along;
    unsigned short sparks = 4;
    float scale = effect->defeat.flake_scale;
    float size;
    if (effect->age % 4 != 0) {
        return;
    }
    if (effect->life - 10 <= effect->age && effect->age < effect->life - 6) {
        switch (effect->unit->kind) {
        case CHAR_HAIKI:
            unit_spray_emit(effect->unit, 0, 4);
            break;
        case CHAR_GARRA:
        case CHAR_GOBU:
            unit_spray_emit(effect->unit, 0, 9);
            break;
        default:
            unit_spray_emit(effect->unit, 0, 7);
            break;
        }
    }
    int life = effect->life;
    int age = effect->age;
    unsigned short flakes;
    // @hack redundant: the life / 3 and life / 2 branches both select two
    // flakes
    if (age < life / 4) {
        flakes = 3;
    } else if (age < life / 3) {
        flakes = 2;
    } else if (age < life / 2) {
        flakes = 2;
    } else {
        flakes = 1;
    }
    Unit *unit = effect->unit;
    if (unit->stage == STG_CAVE_02) {
        flakes = 2;
        sparks = 0;
    }
    int part;
    int part_count;
    if (age < life) {
        Vector offset;
        // starting meshes for runs 0 through 2
        meshes[0] = 0x4d;
        meshes[1] = 0x17;
        meshes[2] = 0x29;
        // @hack redundant: the first mesh of run 3, which nothing reads
        meshes[3] = 0x3b;
        float progress = (float)age / (float)life;
        particle_reset(&particle);
        particle.model = effect->model;
        particle.life = 32;
        // @hack redundant: color, sets_states and fades_near stored as
        // particle_reset left them
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = effect->kind;
        particle.variant = effect->variant;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.fades_near = 1;
        particle.alpha = 0.0F;
        particle.unit = effect->unit;
        particle.mesh_steps = EFFECT_FLAKE_MESH_STEPS;
        part_count = model_file_info(effect->unit->model->file)->part_count;
        for (int i = 0; i < flakes; i++) {
            particle.fall = (-0.02F - progress * 0.01F) * scale;
            size = (random_fraction() * 0.5F + 1.4F - effect->age * 0.002F) *
                   scale;
            if (effect->unit->stage == STG_CAVE_02) {
                size *= 0.8F;
            }
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = 0.0F;
            part = rand() % part_count;
            int run;
            if (effect->age > effect->life * 2 / 3) {
                run = (rand() & 1) + 1;
            } else {
                run = rand() % 3;
            }
            particle.mesh_run = run;
            particle.mesh = meshes[run];
            if (run) {
                // @bug logic: life carries over. run 0 flakes emitted after a
                // nonzero run in this step live for 36 steps instead of 32
                particle.life = particle.mesh_steps * EFFECT_MESH_RUN_MESHES;
            }
            // @hack redundant: unit already holds the value assigned
            // here and below
            unit = effect->unit;
            Vector *point = &unit->points[part];
            // the part's point slides along the unit's up axis to the height of
            // the unit's position, and the flake starts 0.05 further up that
            // line. where that axis points level or down, the flake starts at
            // the point itself
            if (unit->matrices[0]._22 > 0.0F) {
                vector_subtract(&offset, point, &unit->positions[0]);
                vector_scale(&along, (Vector *)&unit->matrices[0]._21,
                             offset.y / unit->matrices[0]._22);
                vector_subtract(&offset, &offset, &along);
                vector_set_length(
                    &along, (Vector *)&effect->unit->matrices[0]._21, 0.05F);
                unit = effect->unit;
                vector_add(&offset, &offset, &along);
                vector_add(&particle.position, &unit->positions[0], &offset);
                vector_copy3(&particle.velocity_scale, &offset);
            } else {
                // @hack redundant: a compiler barrier, which makes no code
                _WriteBarrier();
                vector_copy3(&particle.position, point);
                point_set(&offset, 0.0F, 0.05F, 0.0F);
                vector_copy3(&particle.velocity_scale, &offset);
            }
            if (unit->stage == STG_CAVE_02) {
                particle.angles.z = (random_fraction() - 0.5F) * TURN_RADIANS;
                particle.spin.z =
                    (random_fraction() - 0.5F) * (TURN_RADIANS / 120);
                particle.size.x = size * 0.7F;
                particle.size.y = size * 0.7F;
                particle.size.z = size * 0.7F;
                particle.size.w = 0.0F;
            } else {
                particle.angles.z = 0.0F;
                particle.spin.z = 0.0F;
            }
            if (part && !(rand() & 1)) {
                vector_subtract(&offset, &effect->unit->points[part],
                                &effect->unit->points[0]);
                offset.y = 0.0F;
                vector_set_length(&particle.velocity, &offset, scale * 0.014F);
            } else {
                float speed = scale * 0.009F;
                int tilt =
                    ANGLE_FROM_DEGREES(random_fraction() * 30.0F + 60.0F);
                int turn = ANGLE_FROM_DEGREES(random_fraction() * TURN_DEGREES);
                // w is the speed along the ground
                particle.velocity.w = cos(angle_radians(tilt)) * speed;
                particle.velocity.y = sin(angle_radians(tilt)) * speed;
                particle.velocity.x =
                    cos(angle_radians(turn)) * particle.velocity.w;
                particle.velocity.z =
                    sin(angle_radians(turn)) * particle.velocity.w;
            }
            particle_emit(meshes_08_particles, &particle, &spread.x);
            if (particle.mesh_run) {
                particle.mesh_run = 4;
                particle.angles.z = (random_fraction() - 0.5F) * TURN_RADIANS;
                particle.spin.z =
                    (random_fraction() - 0.5F) * (TURN_RADIANS / 100);
                particle.mesh = 5;
                particle_emit(meshes_08_particles, &particle, &spread.x);
                i++;
                // @hack redundant: mesh_run tested, which is 4 here
                if (particle.mesh_run && part && i == 1) {
                    Vector forward;
                    Vector normal;
                    vector_set(&forward, 0.0F, 0.0F, 1.0F, 0.0F);
                    Unit *character = character_in_range(effect->unit - units);
                    if (character) {
                        CharacterState *state =
                            &character_states[character->record];
                        normal.x = state->decision.rest_normal.x;
                        normal.y = state->decision.rest_normal.y;
                        normal.z = state->decision.rest_normal.z;
                    }
                    // the third flake takes the signed angles from the last
                    // ground normal to positive z
                    //
                    // @bug uninitialized: character_in_range returns null for a
                    // non-character or an index at least CHARACTERS. normal
                    // then contains stack data
                    vector_turn_and_tilt(&forward, &normal, &particle.angles.x,
                                         &particle.angles.y);
                    particle.mesh_run = EFFECT_FLAKE_NO_RUN;
                    particle.angles.z =
                        (random_fraction() - 0.5F) * TURN_RADIANS;
                    particle.spin.z =
                        (random_fraction() - 0.5F) * (TURN_RADIANS / 100);
                    particle.mesh = 0x22;
                    particle.fall = 0.0F;
                    particle.faces_camera = 0;
                    particle_emit(meshes_08_particles, &particle, &spread.x);
                    particle.faces_camera = 1;
                    particle.angles.y = 0.0F;
                    particle.angles.x = 0.0F;
                }
            }
        }
    }
    if (!(effect->age < effect->life >> 1 &&
          mesh_draw_count_before * (1.0F / MESH_DRAWS) < EFFECT_LOAD_LIMIT &&
          part_draw_count_before * (1.0F / PART_DRAWS) < EFFECT_LOAD_LIMIT)) {
        return;
    }
    particle_reset(&particle);
    // @hack redundant: alpha, color and sets_states stored as particle_reset
    // left them
    particle.alpha = 1.0F;
    particle.life = 50;
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.kind = EFFECT_DEFEAT;
    particle.variant = EFFECT_DEFEAT_MESH_RUNS;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.fades_near = 0;
    particle.unit = effect->unit;
    particle.fall = 0.08F;
    part = rand() % part_count;
    particle.stays_on_part = 0;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    particle.from_part = part;
    for (int i = 0; i < sparks; i++) {
        particle.mesh = rand() % 6 + 0x5d;
        // @bug logic: only the first spark computes least before clamping size
        // to the range 0.8 to 1.8
        float least = size * 0.3F;
        if (size > 1.8F) {
            size = 1.8F;
        } else if (size < 0.8F) {
            size = 0.8F;
        }
        float spark_size = random_fraction() * 0.5F + least;
        particle.size.w = 0.0F;
        particle.size.x = spark_size;
        particle.size.y = spark_size;
        particle.size.z = spark_size;
        Unit *unit = effect->unit;
        Vector way;
        vector_copy3(&way, &unit->points[part]);
        vector_subtract(&way, &way, &unit->positions[0]);
        if (unit->matrices[0]._22 > 0.0F) {
            vector_scale(&along, (Vector *)&unit->matrices[0]._21,
                         way.y / unit->matrices[0]._22);
            vector_subtract(&way, &way, &along);
        }
        vector_set_length(&along, (Vector *)&effect->unit->matrices[0]._21,
                          0.05F);
        vector_add(&way, &way, &along);
        floats3_copy(&particle.position.x, effect->unit->position);
        vector_set_xyz(&particle.position, particle.position.x + way.x,
                       particle.position.y + way.y,
                       particle.position.z + way.z);
        vector_copy3(&particle.velocity_scale, &way);
        float angle_fraction_y = RANDOM_FRACTION();
        float angle_fraction_x = RANDOM_FRACTION();
        vector_set(&particle.angles, (angle_fraction_x - 0.5F) * TURN_RADIANS,
                   (angle_fraction_y - 0.5F) * TURN_RADIANS,
                   (RANDOM_FRACTION() - 0.5F) * TURN_RADIANS, 0.0F);
        float spin_fraction_y = RANDOM_FRACTION();
        float spin_fraction_x = RANDOM_FRACTION();
        vector_set(&particle.spin,
                   (spin_fraction_x - 0.5F) * (TURN_RADIANS / 100),
                   (spin_fraction_y - 0.5F) * (TURN_RADIANS / 100),
                   (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 100), 0.0F);
        float speed = (random_fraction() + 1.0F) * (size * 0.015F);
        int tilt = ANGLE_FROM_DEGREES(random_fraction() * 15.0F + 5.0F);
        int turn = ANGLE_FROM_DEGREES(random_fraction() * TURN_DEGREES);
        particle.velocity.w = cos(angle_radians(tilt)) * speed;
        particle.velocity.y = sin(angle_radians(tilt)) * speed;
        particle.velocity.x = cos(angle_radians(turn)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(turn)) * particle.velocity.w;
        particle_emit(fade_from_one_particles, &particle, &spread.x);
    }
}

// meshes 0 through 5, 8 and 9 change growth rate at first_growth_end_age, then
// slow after later_growth_steps. each copy of mesh 6 starts growing once both
// first_growth_end_age and its own start age have passed
void effect_80_ripple_update(Effect *effect)
{
    short meshes[8];
    unsigned short phase_start =
        effect->kind_80_ripple_words.first_growth_end_age;
    if (effect->age > phase_start &&
        effect->age <=
            phase_start + effect->kind_80_ripple_words.later_growth_steps) {
        meshes[0] = 0;
        meshes[1] = 1;
        meshes[2] = 2;
        meshes[3] = 3;
        meshes[4] = 4;
        meshes[5] = 5;
        meshes[6] = 6;
        meshes[7] = 7;
        // @bug logic: ripples share one guard, as in effect_80_whirl_update
        if (effect_80_ripple_animated_at != play_steps) {
            for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
                ModelNode *node =
                    model_node_find_inline(effect->model, meshes[i]);
                // @bug memory: a missing mesh node leaves node null. this reads
                // animations without checking
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_80_ripple_animated_at = play_steps;
        }
    }
    unsigned short age = effect->age;
    if (age % 2 == 0) {
        effect->kind_80_ripple_words.ripple_mesh++;
        if (effect->kind_80_ripple_words.ripple_mesh >
            EFFECT_80_RIPPLE_LAST_MESH) {
            effect->kind_80_ripple_words.ripple_mesh =
                EFFECT_80_RIPPLE_FIRST_MESH;
        }
    }
    effect->kind_80_ripple.meshes_1_5_alpha =
        (15 - age) * (1.0F / 15.0F) + 1.0F;
    effect->kind_80_ripple.mesh_2_alpha = (18 - age) * (1.0F / 12.0F) + 1.0F;
    effect->kind_80_ripple.meshes_3_4_8_9_alpha =
        (12 - age) * (1.0F / 18.0F) + 1.0F;
    effect->kind_80_ripple.first_copy.w =
        (effect->kind_80_ripple_words.first_copy_after_age - age + 5) *
            (1.0F / 15.0F) +
        1.0F;
    effect->kind_80_ripple.second_copy.w =
        (effect->kind_80_ripple_words.second_copy_after_age - age + 5) * 0.1F +
        1.0F;
    effect->kind_80_ripple.third_copy.w =
        (effect->kind_80_ripple_words.third_copy_after_age - age + 5) * 0.1F +
        1.0F;
    // @hack spelling: four alphas are each held from 0 to 1 by two stores,
    // though level_clamp could apply both limits. second_copy.w and
    // third_copy.w are not held, and fall below 0 from ages 24 and 26
    effect->kind_80_ripple.meshes_1_5_alpha =
        effect->kind_80_ripple.meshes_1_5_alpha > 1.0F
            ? 1.0F
            : effect->kind_80_ripple.meshes_1_5_alpha;
    effect->kind_80_ripple.meshes_1_5_alpha =
        0.0F > effect->kind_80_ripple.meshes_1_5_alpha
            ? 0.0F
            : effect->kind_80_ripple.meshes_1_5_alpha;
    effect->kind_80_ripple.mesh_2_alpha =
        effect->kind_80_ripple.mesh_2_alpha > 1.0F
            ? 1.0F
            : effect->kind_80_ripple.mesh_2_alpha;
    effect->kind_80_ripple.mesh_2_alpha =
        0.0F > effect->kind_80_ripple.mesh_2_alpha
            ? 0.0F
            : effect->kind_80_ripple.mesh_2_alpha;
    effect->kind_80_ripple.meshes_3_4_8_9_alpha =
        effect->kind_80_ripple.meshes_3_4_8_9_alpha > 1.0F
            ? 1.0F
            : effect->kind_80_ripple.meshes_3_4_8_9_alpha;
    effect->kind_80_ripple.meshes_3_4_8_9_alpha =
        0.0F > effect->kind_80_ripple.meshes_3_4_8_9_alpha
            ? 0.0F
            : effect->kind_80_ripple.meshes_3_4_8_9_alpha;
    effect->kind_80_ripple.first_copy.w =
        effect->kind_80_ripple.first_copy.w > 1.0F
            ? 1.0F
            : effect->kind_80_ripple.first_copy.w;
    effect->kind_80_ripple.first_copy.w =
        0.0F > effect->kind_80_ripple.first_copy.w
            ? 0.0F
            : effect->kind_80_ripple.first_copy.w;
    // @hack redundant: phase_start already holds first_growth_end_age
    phase_start = effect->kind_80_ripple_words.first_growth_end_age;
    float step;
    Vector *first = &effect->kind_80_ripple.first_copy;
    Vector *second = &effect->kind_80_ripple.second_copy;
    Vector *third = &effect->kind_80_ripple.third_copy;
    // of meshes 2 and 5, of meshes 1, 4, 8 and 9, and of meshes 0 and 3
    Vector *scales = effect->vectors;
    if (age < phase_start) {
        step = 1.0F / phase_start;
        const float &growth = step * 0.6F;
        scales[0].x += growth;
        scales[0].z = scales[0].x;
        scales[1].x += step * 0.6F;
        scales[1].y += step * 0.15F;
        scales[1].z = scales[1].x;
        scales[2].x += step * 0.6F;
        scales[2].y += step * 0.2F;
        scales[2].z = scales[2].x;
    } else if (age <
               phase_start + effect->kind_80_ripple_words.later_growth_steps) {
        step = 1.0F / effect->kind_80_ripple_words.later_growth_steps;
        const float &growth = step * 0.05F;
        scales[0].x += growth;
        scales[0].z = scales[0].x;
        scales[1].x += step * 0.05F;
        scales[1].y += step * 0.5F;
        scales[1].z = scales[1].x;
        scales[2].x += step * 0.05F;
        scales[2].y += step * 0.6F;
        scales[2].z = scales[2].x;
    } else {
        scales[0].x += 0.005F;
        scales[0].z = scales[0].x;
        scales[1].x += 0.005F;
        scales[1].y += 0.005F;
        scales[1].z = scales[1].x;
        scales[2].x += 0.005F;
        scales[2].y += 0.005F;
        scales[2].z = scales[2].x;
    }
    if (age > phase_start) {
        phase_start = effect->kind_80_ripple_words.first_copy_after_age;
        int span = effect->kind_80_ripple_words.later_growth_steps;
        if (age > span + phase_start) {
            first->x += 0.05F;
            first->y += 0.05F;
            first->z = first->x;
        } else if (age > phase_start) {
            step = 0.75F / span;
            first->x += step;
            first->y += step;
            first->z = first->x;
        }
        phase_start = effect->kind_80_ripple_words.second_copy_after_age;
        // @hack redundant: reassigning span and age changes neither value,
        // here and below
        span = effect->kind_80_ripple_words.later_growth_steps;
        age = effect->age;
        if (age > span + phase_start) {
            second->x += 0.03F;
            second->y += 0.03F;
            second->z = second->x;
        } else if (age > phase_start) {
            step = 0.45F / span;
            second->x += step;
            second->y += step;
            second->z = second->x;
        }
        phase_start = effect->kind_80_ripple_words.third_copy_after_age;
        span = effect->kind_80_ripple_words.later_growth_steps;
        age = effect->age;
        if (age > span + phase_start) {
            third->x += 0.02F;
            third->y += 0.02F;
            third->z = third->x;
        } else if (age > phase_start) {
            step = 0.3F / span;
            third->x += step;
            third->y += step;
            third->z = third->x;
        }
    }
    if (effect->age > 12 && effect->age < 17) {
        Vector spread;
        Particle particle;
        Vector circle_point;
        Vector lift;
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
        particle_reset(&particle);
        particle.trail_count = 0;
        particle.color =
            D3DCOLOR_ARGB((int)effect_colors[5][3], (int)effect_colors[5][0],
                          (int)effect_colors[5][1], (int)effect_colors[5][2]);
        particle.fall = 0.01F;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_CHARACTER_VARIANT;
        particle.sets_states = 1;
        particle.faces_camera = 1;
        // @hack redundant: alpha stored as particle_reset left it
        particle.alpha = 1.0F;
        particle.unit = effect->unit;
        particle.mesh = 7;
        float rise = random_fraction();
        const float &climb = (effect->age - 9) * 0.35F;
        rise = rise * 0.2F + climb;
        vector_scale(&lift, &effect->kind_80_ripple.rest_normal, rise);
        float radius = rand() / 32768.0F;
        radius = radius * 0.2F + 0.1F;
        vector_random_circle(&circle_point, &effect->kind_80_ripple.rest_normal,
                             radius);
        for (int i = 0; i < 6; i++) {
            particle.life = rand() % 10 + 20;
            Vector jitter;
            jitter.x = (random_fraction() - 0.5F) * 0.15F;
            jitter.y = (random_fraction() - 0.5F) * 0.15F;
            jitter.z = (random_fraction() - 0.5F) * 0.15F;
            Vector point;
            vector_add(&point, &circle_point, &effect->position);
            vector_add(&point, &lift, &point);
            vector_add(&particle.position, &point, &jitter);
            vector_set_length(&particle.velocity, &jitter, 0.02F);
            particle_emit(effect_weapon_overlay_particles, &particle,
                          &spread.x);
        }
    }
    if (effect->light != EFFECT_NO_LIGHT) {
        float fade = 1.0F - (float)effect->age / (float)effect->life;
        effect_light_set_color(effect->light, fade * 2.0F, fade * 2.0F, fade);
    }
}
