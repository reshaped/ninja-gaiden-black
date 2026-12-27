// the updates of EFFECT_FIRE_NINPO and of EFFECT_KAEN_BALL, which starts with
// it. from level 3, both last longer

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/rig.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/update.h"
#include "lighting/effect_light.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "render/vertex.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// last texture update in play_steps for each kind, tracked separately below
// level 3 and from level 3 onward
int effect_fire_ninpo_animated_at;
int effect_fire_ninpo_level_3_animated_at;
int effect_kaen_ball_animated_at;
int effect_kaen_ball_level_3_animated_at;

#define EFFECT_FIRE_NINPO_FLASH_AGE 112
#define EFFECT_FIRE_NINPO_LEVEL_3_FLASH_AGE 172

void effect_fire_ninpo_update(Effect *effect)
{
    Particle particle;
    // @hack redundant: a store to particle under a test that never holds
    if (false) {
        particle.position.z = 0.0F;
    }
    if (effect->level < 3) {
        short meshes[5] = {0xe, 0xf, 0x10, 0x11, 0x12};
        // @bug logic: below level 3 all effects share a guard. with two
        // different models in a step the second draws without its animated
        // textures
        if (effect_fire_ninpo_animated_at != play_steps) {
            for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
                ModelNode *node =
                    model_node_find_inline(effect->model, meshes[i]);
                // @bug memory: a missing mesh here or in the level 3 loop
                // leaves node null. the update reads animations through it
                if (node->animations) {
                    texture_animations_tick_inline(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_fire_ninpo_animated_at = play_steps;
        }
        vector_copy3(&effect->position, &effect->other->positions[0]);
        if (effect->age <= 45) {
            if (effect->age <= 10) {
                effect->fire_ninpo.mesh_scales[0].w += 0.1F;
                effect->fire_ninpo.mesh_scales[1].w += 0.1F;
                effect->fire_ninpo.mesh_scales[2].w += 0.1F;
                LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[0].w, 0.995F);
                LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[1].w, 0.995F);
                LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[2].w, 0.995F);
            }
            float rise = effect->age * (1.0F / 45);
            effect->fire_ninpo.mesh_scales[0].y = rise;
            effect->fire_ninpo.mesh_scales[1].y = rise;
            effect->fire_ninpo.mesh_scales[2].y = rise;
            LEVEL_CLAMP(effect->fire_ninpo.mesh_scales[0].y);
            LEVEL_CLAMP(effect->fire_ninpo.mesh_scales[1].y);
            LEVEL_CLAMP(effect->fire_ninpo.mesh_scales[2].y);
            float alpha = effect->age * (1.0F / 30);
            effect->fire_ninpo.mesh_scales[3].w = alpha;
            effect->fire_ninpo.mesh_scales[4].w = alpha;
            // @bug logic: these clamps affect y. alpha is in w, exceeds 1 at
            // ages 31 through 45 and peaks at 1.5
            LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[3].y, 0.995F);
            LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[4].y, 0.995F);
        } else {
            int age = effect->age;
            if (age <= 110) {
                effect->fire_ninpo.mesh_scales[2].w = 0.991F;
                effect->fire_ninpo.mesh_scales[0].y = 1.0F;
                effect->fire_ninpo.mesh_scales[1].y = 1.0F;
                effect->fire_ninpo.mesh_scales[2].y = 1.0F;
                float steps = age - 45;
                float first_degrees = steps * 22.5F;
                float second_degrees = steps * 11.25F;
                int first = angle_from_degrees_by_reciprocal(first_degrees);
                int second = angle_from_degrees_by_reciprocal(second_degrees);
                effect->fire_ninpo.mesh_scales[0].w = 0.995F;
                effect->fire_ninpo.mesh_scales[1].w = 0.995F;
                effect->fire_ninpo.mesh_scales[3].w =
                    cos(angle_radians(first)) * 0.25F + 0.75F;
                effect->fire_ninpo.mesh_scales[4].w =
                    cos(angle_radians(second)) * 0.25F + 0.75F;
                // @hack redundant: age is already at least 46
                if (age >= 46) {
                    effect->fire_ninpo.mesh_scales[5].w = (age - 46) * 0.05F;
                    LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[5].w, 0.995F);
                }
            } else {
                effect->fire_ninpo.mesh_scales[0].w -= 0.1F;
                effect->fire_ninpo.mesh_scales[1].w -= 0.1F;
                effect->fire_ninpo.mesh_scales[2].w -= 0.1F;
                effect->fire_ninpo.mesh_scales[3].w -= 0.1F;
                effect->fire_ninpo.mesh_scales[4].w -= 0.1F;
                effect->fire_ninpo.mesh_scales[5].w -= 0.09F;
                for (int i = 0; i < 6; i++) {
                    Vector *scale = &effect->fire_ninpo.mesh_scales[i];
                    if (effect->level >= 2) {
                        scale->x += 0.15F;
                        scale->y += 0.05F;
                        scale->z += 0.15F;
                    } else {
                        scale->x -= 0.09F;
                        scale->y -= 0.02F;
                        scale->z -= 0.09F;
                    }
                    LEVEL_CLAMP_TO(scale->w, 0.995F);
                }
            }
        }
        if (effect->age == EFFECT_FIRE_NINPO_FLASH_AGE) {
            Vector point = {-0.096087F, 0.921621F, 0.753972F};
            matrix_load_at(effect->other->matrices, effect->other->position);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &effect->fire_ninpo.flash_point.x);
            matrix_angle_radians_xyz(effect->fire_ninpo.flash_turns,
                                     effect->other->matrices);
            effect->fire_ninpo.flash_alpha = 1.0F;
        }
        if (effect->age >= EFFECT_FIRE_NINPO_FLASH_AGE) {
            if (effect->level >= 2) {
                effect->fire_ninpo.flash_alpha -= 0.05F;
            } else {
                effect->fire_ninpo.flash_alpha -= 0.07F;
            }
            LEVEL_CLAMP_TO(effect->fire_ninpo.flash_alpha, 0.995F);
            effect->fire_ninpo.flash_scale += 0.2F;
            effect->fire_ninpo.flash_share += 0.1F;
        }
        // @hack spelling: here and below, ITEM_E_KAEN_3 is tested before _1 and
        // _2. a helper could test all six kinds in order
        if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM &&
            (units[effect->variant].family != UNIT_ITEM ||
             (units[effect->variant].kind != ITEM_NINPO_00 &&
              units[effect->variant].kind != ITEM_KAEN_1 &&
              units[effect->variant].kind != ITEM_KAEN_2 &&
              units[effect->variant].kind != ITEM_E_KAEN_3 &&
              units[effect->variant].kind != ITEM_E_KAEN_1 &&
              units[effect->variant].kind != ITEM_E_KAEN_2))) {
            effect->life = effect->age + 2;
            effect->variant = EFFECT_FIRE_NINPO_NO_ITEM;
        }
        // the particles rise from parts 11 and 5 of the carrier or owner
        if (effect->age < 86 &&
            mesh_draw_count_before * (1.0F / MESH_DRAWS) < EFFECT_LOAD_LIMIT &&
            part_draw_count_before * (1.0F / PART_DRAWS) < EFFECT_LOAD_LIMIT) {
            float size = random_fraction() * 0.2F + 0.45F;
            particle_reset(&particle);
            particle.kind = EFFECT_FIRE_NINPO;
            particle.variant = PARTICLE_FIRE_NINPO_RISING;
            particle.life = 24;
            particle.trail_count = 0;
            particle.color =
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(effect_colors[2][3]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][0]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][1]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][2]));
            particle.fall = -0.08F;
            // @hack redundant: here and below, the stores to bounce, velocity,
            // size.z and size.w repeat the values already there
            particle.bounce = 0.0F;
            particle.alpha = 0.0F;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.unit = effect->unit;
            particle.spin.z = TURN_RADIANS / 60;
            particle.mesh = rand() % 2 + 0x1b;
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.velocity.w = 0.0F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = 1.0F;
            particle.size.w = 0.0F;
            Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
            // @hack spelling: separate scopes let both offsets use the same
            // name
            {
                Vector offset = {-0.125F, -0.05F, 0.0F};
                matrix_load_at(effect->other->matrices,
                               effect->other->position);
                matrix_product(&matrix_current,
                               &effect->other->matrices[UNIT_OWN_MATRICES + 11],
                               &matrix_current);
                matrix_transform_point(&matrix_current, &particle.position.x,
                                       &offset.x);
            }
            Vector jitter;
            jitter.x = (random_fraction() - 0.5F) * 0.1F;
            jitter.y = 0.0F;
            jitter.z = (random_fraction() - 0.5F) * 0.1F;
            vector_add(&particle.position, &particle.position, &jitter);
            particle_emit(shape_particles, &particle, &spread.x);
            {
                Vector offset = {0.125F, -0.05F, 0.0F};
                matrix_load_at(effect->other->matrices,
                               effect->other->position);
                matrix_product(&matrix_current,
                               &effect->other->matrices[UNIT_OWN_MATRICES + 5],
                               &matrix_current);
                matrix_transform_point(&matrix_current, &particle.position.x,
                                       &offset.x);
            }
            particle.mesh = rand() % 2 + 0x1b;
            size = random_fraction() * 0.3F + 0.6F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = 1.0F;
            particle.size.w = 0.0F;
            jitter.x = (random_fraction() - 0.5F) * 0.1F;
            jitter.y = 0.0F;
            jitter.z = (random_fraction() - 0.5F) * 0.1F;
            vector_add(&particle.position, &particle.position, &jitter);
            particle_emit(shape_particles, &particle, &spread.x);
        }
        if (effect->level >= 2) {
            return;
        }
        for (int i = 0; i < 6; i++) {
            LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[i].x, 0.8F);
            LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[i].y, 0.6F);
            LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[i].z, 0.8F);
        }
    } else {
        short meshes[16] = {0xe,  0xf,  0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b,
                            0x1c, 0x1e, 0x1f, 0x20, 0x22, 0x23, 0x24, 0x25};
        // @bug logic: all effects from level 3 share this guard. a second
        // model misses its animated textures that step
        if (effect_fire_ninpo_level_3_animated_at != play_steps) {
            for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
                ModelNode *node =
                    model_node_find_inline(effect->model, meshes[i]);
                if (node->animations) {
                    texture_animations_tick_inline(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_fire_ninpo_level_3_animated_at = play_steps;
        }
        vector_copy3(&effect->position, &effect->other->positions[0]);
        if (effect->age <= 40) {
            if (effect->age <= 10) {
                effect->fire_ninpo.mesh_scales[0].w += 0.1F;
                effect->fire_ninpo.mesh_scales[1].w += 0.1F;
                LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[0].w, 0.995F);
                LEVEL_CLAMP_TO(effect->fire_ninpo.mesh_scales[1].w, 0.995F);
            }
            float rise = effect->age * (1.0F / 40);
            effect->fire_ninpo.mesh_scales[0].y = rise;
            effect->fire_ninpo.mesh_scales[1].y = rise;
            LEVEL_CLAMP(effect->fire_ninpo.mesh_scales[0].y);
            LEVEL_CLAMP(effect->fire_ninpo.mesh_scales[1].y);
            effect->fire_ninpo.mesh_scales[0].z =
                1.3F - effect->age * (1.0F / 70);
            effect->fire_ninpo.mesh_scales[0].z =
                effect->fire_ninpo.mesh_scales[0].z > 1.2F
                    ? 1.2F
                    : effect->fire_ninpo.mesh_scales[0].z;
            effect->fire_ninpo.mesh_scales[0].z =
                0.8F > effect->fire_ninpo.mesh_scales[0].z
                    ? 0.8F
                    : effect->fire_ninpo.mesh_scales[0].z;
        } else {
            int age = effect->age;
            if (age <= 170) {
                effect->fire_ninpo.mesh_scales[0].y = 1.0F;
                effect->fire_ninpo.mesh_scales[1].y = 1.0F;
                effect->fire_ninpo.mesh_scales[0].w = 0.995F;
                effect->fire_ninpo.mesh_scales[1].w = 0.995F;
                float along = FLOAT_QUOTIENT((age - 40.0F), 130.0F);
                effect->fire_ninpo.mesh_scales[0].z = along * 0.54F + 0.8F;
            } else {
                effect->fire_ninpo.mesh_scales[0].w -= 0.04F;
                effect->fire_ninpo.mesh_scales[1].w -= 0.08F;
                for (int i = 0; i < 2; i++) {
                    Vector *scale = &effect->fire_ninpo.mesh_scales[i];
                    scale->x += 0.15F;
                    scale->y += 0.05F;
                    scale->z += 0.15F;
                    LEVEL_CLAMP_TO(scale->w, 0.995F);
                }
            }
        }
        if (effect->age == EFFECT_FIRE_NINPO_LEVEL_3_FLASH_AGE) {
            Vector point = {-0.096087F, 0.921621F, 0.753972F};
            matrix_load_at(effect->other->matrices, effect->other->position);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &effect->fire_ninpo.flash_point.x);
            matrix_angle_radians_xyz(effect->fire_ninpo.flash_turns,
                                     effect->other->matrices);
            effect->fire_ninpo.flash_alpha = 1.0F;
        }
        if (effect->age >= EFFECT_FIRE_NINPO_LEVEL_3_FLASH_AGE) {
            effect->fire_ninpo.flash_alpha -= 0.033F;
            LEVEL_CLAMP_TO(effect->fire_ninpo.flash_alpha, 0.995F);
            effect->fire_ninpo.flash_scale += 0.2F;
            effect->fire_ninpo.flash_share += 0.1F;
        }
        if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM &&
            (units[effect->variant].family != UNIT_ITEM ||
             (units[effect->variant].kind != ITEM_NINPO_00 &&
              units[effect->variant].kind != ITEM_KAEN_1 &&
              units[effect->variant].kind != ITEM_KAEN_2 &&
              units[effect->variant].kind != ITEM_E_KAEN_3 &&
              units[effect->variant].kind != ITEM_E_KAEN_1 &&
              units[effect->variant].kind != ITEM_E_KAEN_2))) {
            effect->life = effect->age + 2;
            effect->variant = EFFECT_FIRE_NINPO_NO_ITEM;
        }
        // the first particle of the pair is two and a half times its usual size
        // at ages 43 to 46
        if (effect->age < 150 &&
            mesh_draw_count_before * (1.0F / MESH_DRAWS) < EFFECT_LOAD_LIMIT &&
            part_draw_count_before * (1.0F / PART_DRAWS) < EFFECT_LOAD_LIMIT) {
            float size = random_fraction() * 0.3F + 0.6F;
            particle_reset(&particle);
            if (effect->age >= 43 && effect->age <= 46) {
                size *= 2.5F;
            }
            particle.kind = EFFECT_FIRE_NINPO;
            particle.variant = PARTICLE_FIRE_NINPO_RISING;
            particle.life = 30;
            particle.trail_count = 0;
            particle.color =
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(effect_colors[2][3]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][0]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][1]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][2]));
            particle.fall = -0.06F;
            particle.bounce = 0.0F;
            particle.alpha = 0.0F;
            particle.model = effect->model;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.unit = effect->unit;
            particle.spin.z = TURN_RADIANS / 60;
            particle.mesh = rand() % 2 + 0xe;
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.velocity.w = 0.0F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = 1.0F;
            particle.size.w = 0.0F;
            Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
            {
                Vector offset = {-0.125F, -0.05F, 0.0F};
                matrix_load_at(effect->other->matrices,
                               effect->other->position);
                matrix_product(&matrix_current,
                               &effect->other->matrices[UNIT_OWN_MATRICES + 11],
                               &matrix_current);
                matrix_transform_point(&matrix_current, &particle.position.x,
                                       &offset.x);
            }
            Vector jitter;
            jitter.x = (random_fraction() - 0.5F) * 0.1F;
            jitter.y = 0.0F;
            jitter.z = (random_fraction() - 0.5F) * 0.1F;
            vector_add(&particle.position, &particle.position, &jitter);
            particle_emit(shape_particles, &particle, &spread.x);
            {
                Vector offset = {0.125F, -0.05F, 0.0F};
                matrix_load_at(effect->other->matrices,
                               effect->other->position);
                matrix_product(&matrix_current,
                               &effect->other->matrices[UNIT_OWN_MATRICES + 5],
                               &matrix_current);
                matrix_transform_point(&matrix_current, &particle.position.x,
                                       &offset.x);
            }
            particle.mesh = rand() % 2 + 0xe;
            size = random_fraction() * 0.3F + 0.6F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = 1.0F;
            particle.size.w = 0.0F;
            jitter.x = (random_fraction() - 0.5F) * 0.1F;
            jitter.y = 0.0F;
            jitter.z = (random_fraction() - 0.5F) * 0.1F;
            vector_add(&particle.position, &particle.position, &jitter);
            particle_emit(shape_particles, &particle, &spread.x);
        }
        // particle_step puts the first 16 places on one ring round the unit
        // and the next 16 on a second. every third step it picks a mesh from
        // ring_mesh up
        if (effect->age >= 10 && effect->age < 42) {
            float size = random_fraction() * 0.3F + 0.4F;
            // @hack type: run has type short rather than int
            short run = rand() % 14;
            particle_reset(&particle);
            particle.kind = EFFECT_FIRE_NINPO;
            particle.variant = PARTICLE_FIRE_NINPO_RING;
            particle.trail_count = 0;
            particle.life = 200 - effect->age;
            particle.color =
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(effect_colors[2][3]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][0]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][1]),
                              (unsigned int)FLOAT_WORD(effect_colors[2][2]));
            particle.model = effect->model;
            particle.unit = effect->unit;
            particle.fall = 0.0F;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.bounce = 0.0F;
            particle.alpha = 0.0F;
            particle.ring_place = effect->age - 10;
            particle.ring_mesh = run * 4 + 0x26;
            particle.ring_shine = 0;
            particle.mesh = rand() % 4 + particle.ring_mesh;
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.velocity.w = 0.0F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = 1.0F;
            particle.size.w = 0.0F;
            vector_copy3(&particle.vars[0], &effect->position);
            Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
            particle_emit(shape_particles, &particle, &spread.x);
        }
    }
}

// delay every kaen ball age check by this many steps at level 3 and above
#define EFFECT_KAEN_BALL_LEVEL_3_DELAY 60
// the camera shakes as the flash starts and at each of its first seven steps
#define EFFECT_KAEN_BALL_FLASH_SHAKE 22
#define EFFECT_KAEN_BALL_FLASH_STEP_SHAKE 24
#define EFFECT_KAEN_BALL_LIGHT_STEPS 600

// the ball stays on part 11 of the item's carrier or owner until age 112 plus
// the delay, and then follows the item. linked keeps its last three places
void effect_kaen_ball_update(Effect *effect)
{
    Effect *trail = effect->linked;
    int delay = 0;
    if (effect->variant == EFFECT_FIRE_NINPO_NO_ITEM) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_ITEM &&
                ((effect->unit->kind == ITEM_NINPO_00 ||
                  effect->unit->kind == ITEM_KAEN_1 ||
                  effect->unit->kind == ITEM_KAEN_2) &&
                     (unit->kind == ITEM_NINPO_00 ||
                      unit->kind == ITEM_KAEN_1 || unit->kind == ITEM_KAEN_2) ||
                 (effect->unit->kind == ITEM_E_KAEN_1 ||
                  effect->unit->kind == ITEM_E_KAEN_2 ||
                  effect->unit->kind == ITEM_E_KAEN_3) &&
                     (unit->kind == ITEM_E_KAEN_1 ||
                      unit->kind == ITEM_E_KAEN_2 ||
                      unit->kind == ITEM_E_KAEN_3)) &&
                unit->move == EFFECT_FIRE_NINPO_ITEM_MOVE) {
                effect->variant = i;
            }
        }
    }
    if (effect->age == 0 && effect->level < 2) {
        effects_impact_end_variant(EFFECT_IMPACT_LONG_FULL_CROSSED);
    }
    if (effect->level >= 3) {
        delay = EFFECT_KAEN_BALL_LEVEL_3_DELAY;
    }
    if (trail) {
        vector_copy3(&trail->vectors[2], &trail->vectors[1]);
        vector_copy3(&trail->vectors[1], &trail->vectors[0]);
        vector_copy3(&trail->vectors[0], &effect->kaen_ball.ball_point);
    }
    if (delay + 44 == effect->age) {
        effect_sound(EFFECT_FIRE_NINPO, EFFECT_KAEN_BALL_FORM_SOUND,
                     &effect->kaen_ball.ball_point, effect->unit - units, 0);
    }
    if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM &&
        delay + 110 == effect->age) {
        effect_sound(EFFECT_FIRE_NINPO, EFFECT_KAEN_BALL_FLIGHT_SOUND,
                     &effect->kaen_ball.ball_point, effect->unit - units, 0);
    }
    if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM) {
        if (units[effect->variant].move == EFFECT_KAEN_BALL_FLIGHT_MOVE) {
            effect->life = effect->age + 16;
            effect->kaen_ball.ball_point.w += 0.2F;
            LEVEL_CLAMP_TO(effect->kaen_ball.ball_point.w, 0.995F);
            if (effect->level < 2) {
                effect->kaen_ball.ball_scale += 0.15F;
                LEVEL_CLAMP_TO(effect->kaen_ball.ball_scale, 0.3F);
                effect->kaen_ball.near_mesh_scale += 0.15F;
                LEVEL_CLAMP_TO(effect->kaen_ball.near_mesh_scale, 0.3F);
            } else {
                effect->kaen_ball.ball_scale += 0.3F;
                LEVEL_CLAMP_TO(effect->kaen_ball.ball_scale, 0.995F);
                effect->kaen_ball.near_mesh_scale += 0.3F;
                LEVEL_CLAMP_TO(effect->kaen_ball.near_mesh_scale, 0.995F);
            }
            vector_copy3(&effect->kaen_ball.ball_point,
                         &units[effect->variant].positions[0]);
            if (effect->kaen_ball_words.touched == 0) {
                for (int i = 0; i < CONTACT_STRIKES; i++) {
                    if (units[effect->variant].contacts[0].strikes[i].used) {
                        effect->kaen_ball_words.touched = 1;
                        break;
                    }
                }
            }
            if (effect->kaen_ball_words.touched == 0) {
                for (int i = 0; i < CONTACT_PAIRS; i++) {
                    if (units[effect->variant].contacts[0].pairs[i].used) {
                        effect->kaen_ball_words.touched = 1;
                        break;
                    }
                }
            }
            if (effect->kaen_ball_words.touched == 0) {
                for (int i = 0; i < CONTACT_POINTS; i++) {
                    if (units[effect->variant].contacts[0].points[i].used) {
                        effect->kaen_ball_words.touched = 1;
                        break;
                    }
                }
            }
        } else if (units[effect->variant].move == EFFECT_KAEN_BALL_END_MOVE) {
            // a ball that touched something flashes before it fades
            if (effect->kaen_ball_words.touched == 1) {
                if (effect->kaen_ball_words.end_steps == 0) {
                    short variant = EFFECT_IMPACT_HOLD_EFFECTS;
                    effect_request(EFFECT_IMPACT, effect->unit, &variant, 1);
                    camera_rig_shake_at(camera_system.current,
                                        EFFECT_KAEN_BALL_FLASH_SHAKE,
                                        &effect->position.x);
                    channels_stop(EFFECT_KAEN_BALL_FLIGHT_SOUND);
                    effect_sound(
                        EFFECT_FIRE_NINPO, EFFECT_KAEN_BALL_FLASH_SOUND,
                        &effect->kaen_ball.ball_point, effect->unit - units, 0);
                    effect->kaen_ball.near_mesh_scale += 3.5F;
                }
                effect->kaen_ball_words.end_steps++;
                effect->life = effect->age + 2;
                vector_copy3(&effect->kaen_ball.ball_point,
                             &units[effect->variant].positions[0]);
                float steps = effect->kaen_ball_words.end_steps;
                float glow = 1.0F - steps * (1.0F / 18);
                float bright = 1.0F - steps * 0.05F;
                LEVEL_CLAMP_TO(glow, 0.999F);
                LEVEL_CLAMP_TO(bright, 0.999F);
                effect->kaen_ball.ball_point.w = glow * glow;
                effect->kaen_ball.near_mesh_peak_alpha = bright;
                if (effect->level < 2) {
                    effect->kaen_ball.ball_scale += 0.13F;
                    effect->kaen_ball.near_mesh_peak_alpha = bright - 0.03F;
                } else {
                    effect->kaen_ball.ball_scale += 0.16F;
                }
                LEVEL_CLAMP_TO(effect->kaen_ball.ball_point.w, 0.995F);
                LEVEL_CLAMP_TO(effect->kaen_ball.near_mesh_peak_alpha, 0.995F);
                if (effect->kaen_ball_words.end_steps < 8) {
                    camera_rig_shake_at(camera_system.current,
                                        EFFECT_KAEN_BALL_FLASH_STEP_SHAKE,
                                        &effect->position.x);
                }
            } else {
                float fade = 1.0F - effect->kaen_ball_words.end_steps * 0.05F;
                LEVEL_CLAMP(fade);
                float square = fade * fade;
                if (effect->level < 2) {
                    effect->kaen_ball.ball_point.w = square * square;
                    effect->kaen_ball.near_mesh_peak_alpha = square * 0.5F;
                    effect->kaen_ball.ball_scale = 0.5F - square * 0.2F;
                    effect->kaen_ball.near_mesh_scale = 1.0F - square * 0.7F;
                } else {
                    effect->kaen_ball.near_mesh_peak_alpha = fade;
                    effect->kaen_ball.ball_point.w = square;
                    effect->kaen_ball.ball_scale = 1.8F - square * 0.8F;
                    effect->kaen_ball.near_mesh_scale = square;
                }
                effect->kaen_ball_words.end_steps++;
                effect->life = effect->age + 2;
                vector_copy3(&effect->kaen_ball.ball_point,
                             &units[effect->variant].positions[0]);
            }
        }
        // a contact pair used now, but in neither of the two steps before,
        // triggers a burst at the first active strike on the character. stop
        // checking seven steps into the ending
        if ((units[effect->variant].move == EFFECT_KAEN_BALL_FLIGHT_MOVE ||
             units[effect->variant].move == EFFECT_KAEN_BALL_END_MOVE) &&
            effect->kaen_ball_words.end_steps < 8) {
            for (int i = 0; i < CONTACT_PAIRS; i++) {
                ContactPair *pair = &effect->unit->contacts[0].pairs[i];
                if (pair->used && !effect->unit->contacts[1].pairs[i].used &&
                    !effect->unit->contacts[2].pairs[i].used) {
                    Unit *other = &units[pair->other];
                    if (other->family == UNIT_CHARACTER && other->shown == 1) {
                        for (int j = 0; j < CONTACT_STRIKES; j++) {
                            if (other->contacts[0].strikes[j].used) {
                                effect_body_puffs_emit_burst(
                                    other,
                                    &other->contacts[0].strikes[j].point.x,
                                    1.0F, 45);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    int placed_until = delay + 112;
    if (placed_until >= effect->age) {
        Vector offset = {-0.125F, -0.05F, 0.0F};
        matrix_load_at(effect->other->matrices, effect->other->position);
        matrix_product(&matrix_current,
                       &effect->other->matrices[UNIT_OWN_MATRICES + 11],
                       &matrix_current);
        matrix_transform_point_from_to(&matrix_current, &offset.x,
                                       &effect->kaen_ball.ball_point.x);
        // ball_point.w sets the starting radius of the streaks. the growth
        // code below reuses it for alpha
        if (delay + 52 <= effect->age && effect->age < delay + 80) {
            float rise = (effect->age - delay - 32) * (1.0F / 23);
            if (effect->level < 2) {
                effect->kaen_ball.ball_point.w = 0.9F - rise * 0.15F;
            } else {
                effect->kaen_ball.ball_point.w = 2.1F - rise * 0.4F;
            }
            if (mesh_draw_count_before * (1.0F / MESH_DRAWS) <
                    EFFECT_LOAD_LIMIT &&
                part_draw_count_before * (1.0F / PART_DRAWS) <
                    EFFECT_LOAD_LIMIT) {
                for (int i = 0; i < effect->level + 1; i++) {
                    effect_streaks_emit(effect->other, EFFECT_STREAKS_KAEN_BALL,
                                        0, &effect->kaen_ball.ball_point, 0);
                }
            }
        }
        if (effect->age < delay + 16) {
            effect->kaen_ball.ball_point.w = 0.0F;
            effect->kaen_ball.near_mesh_peak_alpha = 0.0F;
            effect->kaen_ball.ball_scale = 0.0F;
            effect->kaen_ball.near_mesh_scale = 0.0F;
        } else if (effect->age < delay + 106) {
            float grow = (effect->age - delay - 16) * (1.0F / 90);
            LEVEL_CLAMP(grow);
            float square = grow * grow;
            effect->kaen_ball.ball_point.w = square * square;
            effect->kaen_ball.near_mesh_peak_alpha = grow * 1.5F;
            LEVEL_CLAMP(effect->kaen_ball.near_mesh_peak_alpha);
            if (effect->level < 2) {
                effect->kaen_ball.ball_scale =
                    (1.0F - square * grow) * 0.55F + 0.075F;
                effect->kaen_ball.near_mesh_scale = square * 0.15F;
                effect->kaen_ball.near_mesh_peak_alpha *= 0.5F;
            } else {
                effect->kaen_ball.ball_scale =
                    (1.0F - square * grow) * 1.2F + 0.15F;
                effect->kaen_ball.near_mesh_scale = square * 0.4F;
            }
        } else {
            effect->kaen_ball.ball_point.w = 1.0F;
            effect->kaen_ball.near_mesh_peak_alpha = 1.0F;
            if (effect->level < 2) {
                effect->kaen_ball.ball_scale = 0.075F;
                effect->kaen_ball.near_mesh_scale = 0.15F;
                effect->kaen_ball.near_mesh_peak_alpha = 0.5F;
            } else {
                effect->kaen_ball.ball_scale = 0.15F;
                effect->kaen_ball.near_mesh_scale = 0.4F;
            }
        }
    }
    // @hack spelling: ITEM_E_KAEN_3 tested before _1 and _2, where one
    // helper could test all six kinds in order
    if (effect->variant != EFFECT_FIRE_NINPO_NO_ITEM &&
        (units[effect->variant].family != UNIT_ITEM ||
         units[effect->variant].kind != ITEM_NINPO_00 &&
             units[effect->variant].kind != ITEM_KAEN_1 &&
             units[effect->variant].kind != ITEM_KAEN_2 &&
             units[effect->variant].kind != ITEM_E_KAEN_3 &&
             units[effect->variant].kind != ITEM_E_KAEN_1 &&
             units[effect->variant].kind != ITEM_E_KAEN_2)) {
        effect->life = effect->age + 2;
        effect->variant = EFFECT_FIRE_NINPO_NO_ITEM;
    }
    int turn = angle_from_degrees_by_reciprocal(effect->age / 2 * 90);
    effect->kaen_ball.near_mesh_alpha =
        (sin(angle_radians(turn)) * 0.2F + 0.8F) *
        effect->kaen_ball.near_mesh_peak_alpha;
    LEVEL_CLAMP_TO(effect->kaen_ball.near_mesh_alpha, 0.995F);
    effect->kaen_ball.turns[0].x += 2.4F;
    effect->kaen_ball.turns[0].y -= 8.0F;
    effect->kaen_ball.turns[0].z -= 2.4F;
    effect->kaen_ball.turns[1].x -= 2.4F;
    effect->kaen_ball.turns[1].y += 8.0F;
    effect->kaen_ball.turns[1].z += 2.4F;
    if (placed_until == effect->age) {
        matrix_angle_radians_xyz(&effect->kaen_ball.carrier_angles.x,
                                 effect->other->matrices);
    }
    if (delay + 118 < effect->age) {
        effect->kaen_ball.unk_98 += 12.0F;
        effect->kaen_ball.unk_9c += 0.6F;
        LEVEL_CLAMP_TO(effect->kaen_ball.unk_9c, 0.72F);
    }
    // @bug logic: one guard per level group skips the second model's
    // animated textures if two models update in one step
    if (effect->level < 3) {
        short meshes[3] = {0x17, 0x18, 0x19};
        if (effect_kaen_ball_animated_at != play_steps) {
            for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
                ModelNode *node =
                    model_node_find_inline(effect->model, meshes[i]);
                // @bug memory: both loops read animations through a null
                // node if a mesh is missing
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_kaen_ball_animated_at = play_steps;
        }
    } else {
        short meshes[6] = {0x13, 0x14, 0x15, 0x5e, 0x5f, 0x60};
        if (effect_kaen_ball_level_3_animated_at != play_steps) {
            for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
                ModelNode *node =
                    model_node_find_inline(effect->model, meshes[i]);
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_kaen_ball_level_3_animated_at = play_steps;
        }
    }
    PointLight light;
    light.color[0] = 1.0F;
    light.color[1] = 0.75F;
    light.color[2] = 0.5F;
    floats3_copy(light.position, &effect->kaen_ball.ball_point.x);
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 10.0F;
    light.priority = 1;
    // @hack spelling: age - delay > 117 rather than age > delay + 117. size and
    // group are set in each arm rather than once
    if (effect->age - delay > 117) {
        effect->size = 10.0F;
        light.group = 0;
        light.color[0] = effect->kaen_ball.near_mesh_peak_alpha;
        light.color[1] = effect->kaen_ball.near_mesh_peak_alpha * 0.75F;
        light.color[2] = effect->kaen_ball.near_mesh_peak_alpha * 0.5F;
        if (effect->level < 2) {
            light.range = 3.0F;
        }
    } else {
        effect->size = 10.0F;
        light.group = 0;
    }
    if (effect->light == EFFECT_NO_LIGHT) {
        // @bug logic: a full light table leaves -1 in light. only
        // EFFECT_NO_LIGHT triggers a retry, so the effect stays unlit
        effect->light = effect_light_take(&light, EFFECT_KAEN_BALL_LIGHT_STEPS);
    } else {
        // @bug logic: the ball can outlive its light lease during flight or
        // fade. after the light index is reused, this call and effect_release
        // affect the new owner's light
        effect_light_set(effect->light, &light);
    }
    if (effect->life <= effect->age + 1) {
        channels_stop(EFFECT_KAEN_BALL_FLIGHT_SOUND);
    }
}
