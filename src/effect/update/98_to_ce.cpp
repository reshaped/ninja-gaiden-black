// the updates of kinds EFFECT_ONIBI, 0xa0, EFFECT_HYOGA, EFFECT_HYOGA_PIECES,
// EFFECT_SPARK and EFFECT_KL_TWIST

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/start.h"
#include "effect/update.h"
#include "lighting/effect_light.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_hyoga_lower_update(Effect *effect);
void effect_hyoga_level_3_update(Effect *effect);

// the last play_steps at which kind 0xa0 stepped its textures
int effect_a0_animated_at;

#define EFFECT_ONIBI_LAST_FRAME 23
// the unit's move in which the effect fades out
#define EFFECT_ONIBI_END_MOVE 3

// plays with EFFECT_ONIBI_SOUND, and nothing stops it
#define EFFECT_ONIBI_PAIRED_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ONIBI, 2)

// variant delays the sounds by three steps per ITEM_ONIBI or ITEM_E_ONIBI
// counted at startup
void effect_onibi_update(Effect *effect)
{
    Unit *unit = effect->unit;
    bool lost = !unit || !unit->model;
    if (lost) {
        effect_release(effect);
        return;
    }
    if (effect->age % 2 == 0) {
        effect->frame++;
        if (effect->frame > EFFECT_ONIBI_LAST_FRAME) {
            effect->frame = 0;
        }
    }
    vector_copy3(&effect->position, &unit->positions[0]);
    for (int i = EFFECT_PAST_POINTS - 1; i > 0; i--) {
        vector_copy3(&effect->onibi.past_points[i],
                     &effect->onibi.past_points[i - 1]);
    }
    vector_copy3(&effect->onibi.past_points[0], &effect->position);
    if (unit_begins_move(effect->unit, EFFECT_ONIBI_END_MOVE)) {
        effect->age = 0;
        effect->onibi_words.ending = 1;
    }
    if (effect->onibi_words.ending != 0) {
        effect->fade = 1.0F - effect->age * 0.1F;
    } else {
        effect->fade = 1.0F;
    }
    // @bug logic: the end move takes the age back to 0. an item that lasts
    // variant + 1 steps into it plays both sounds again
    if (effect->age == effect->variant + 1) {
        effect_sound(EFFECT_ONIBI, EFFECT_ONIBI_PAIRED_SOUND, &effect->position,
                     effect->unit - units, 0);
        effect_sound(EFFECT_ONIBI, EFFECT_ONIBI_SOUND, &effect->position,
                     effect->unit - units, 0);
    }
}

// other is the player
void effect_a0_update(Effect *effect)
{
    short meshes[2] = {0x1b, 0x1c};
    // @bug logic: all effects share this guard. if two models update in one
    // step the second draws without its animated textures
    if (effect_a0_animated_at != play_steps) {
        for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: without either mesh the update reads animations
            // through a null node
            if (node->animations) {
                texture_animations_tick_inline(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_a0_animated_at = play_steps;
    }
    vector_copy3(&effect->position, &effect->other->positions[0]);
}

void effect_hyoga_update(Effect *effect)
{
    if (effect->level == 3) {
        effect_hyoga_level_3_update(effect);
    } else {
        effect_hyoga_lower_update(effect);
    }
}

// at this age the lower levels reset age and variant to zero and begin the same
// fade as level 3
#define EFFECT_HYOGA_END_AGE 168
#define EFFECT_HYOGA_END_STEPS 12
#define EFFECT_HYOGA_BURST_SHAKE 23
// reduce the lifetime of new ring particles by one step per step beyond this
// age
#define EFFECT_HYOGA_RING_CUT_AGE 132
// the alpha of the ring's particles, in a packed colour's top byte
#define EFFECT_HYOGA_RING_ALPHA (0x30 << 24)

// other is the carrier or owner. the effect follows the player
void effect_hyoga_lower_update(Effect *effect)
{
    vector_copy3(&effect->position, &units[0].positions[0]);
    if (effect->age > 53) {
        effect->hyoga.orbit.y = (effect->age - 53) * (TURN_RADIANS / 60);
    }
    float grow;
    if (effect->variant >= 1 && effect->variant <= 3) {
        if (effect->age < 20) {
            grow = effect->age * 0.05F;
            effect->hyoga.facing_scale.w = grow;
            effect->hyoga.facing_scale.y = effect->hyoga.full_scale.y * grow;
            effect->hyoga.upright_scale.w = grow;
            effect->hyoga.upright_scale.y = effect->hyoga.facing_scale.y;
            effect->hyoga.ground_scale.x = effect->hyoga.full_scale.x * grow;
            effect->hyoga.ground_scale.z = effect->hyoga.full_scale.z * grow;
        } else {
            effect->hyoga.facing_scale.y = effect->hyoga.full_scale.y;
            effect->hyoga.upright_scale.y = effect->hyoga.full_scale.y;
            effect->hyoga.ground_scale.x = effect->hyoga.full_scale.x;
            effect->hyoga.facing_scale.w = 1.0F;
            effect->hyoga.upright_scale.w = 1.0F;
            effect->hyoga.ground_scale.z = effect->hyoga.full_scale.z;
        }
        float rise;
        if (effect->age < 20) {
            rise = 0.0F;
        } else if (effect->age < 40) {
            // @hack type: the steps past 20 go through a short cast though int
            // holds them
            rise = (short)(effect->age - 20) * 0.05F;
        } else {
            rise = 1.0F;
        }
        effect->hyoga.spin_scale.w = rise;
        effect->hyoga.ground_turn += effect->hyoga.ground_turn_step;
        effect->hyoga.first_spin += effect->hyoga.first_spin_step;
        effect->hyoga.second_spin += effect->hyoga.second_spin_step;
        if (effect->variant >= 2) {
            if (effect->age == effect->hyoga_words.impact_age) {
                short variant = EFFECT_IMPACT_LONG_CHARGE_TILTED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
                variant = EFFECT_IMPACT_LONG_CHARGE_CROSSED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
            }
            if (effect->age < effect->hyoga_words.burst_age) {
                effect->hyoga.rising_scale.w = sqrt(
                    (float)effect->age / (effect->hyoga_words.burst_age - 1));
                effect->hyoga.rising_scale.y =
                    effect->hyoga.rising_scale.w * effect->hyoga.rising_scale.x;
                if (effect->age == effect->hyoga_words.burst_age - 7) {
                    short variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
                    effect_request(EFFECT_IMPACT, effect->unit, &variant, 1);
                }
            }
            if (effect->age < 1) {
                effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_AGE_0_SOUND,
                             &effect->position, effect->unit - units, 0);
            } else if (effect->age == effect->hyoga_words.burst_age) {
                Particle particle;
                Vector out;
                particle_reset(&particle);
                vector_copy3(&particle.position, &effect->position);
                particle.unit = effect->unit;
                particle.model = effect->unit->model;
                particle.meshes = flicker_points->meshes;
                particle.life = 50;
                particle.color = color_pack(effect_colors[2]);
                particle.fall = 0.4F;
                particle.bounce = 0.98F;
                // @hack redundant: particle_reset's faces_camera set again
                particle.faces_camera = 0;
                particle.kind = EFFECT_FURAU_ICE;
                Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
                // each particle flies out along the line from the effect to
                // its starting point
                for (int i = 0; i < effect->hyoga_words.burst_pieces; i++) {
                    particle.mesh = rand() % 4 + 0x15;
                    out.x = (random_fraction() - 0.5F) * 2.0F;
                    out.y = random_fraction() * 2.5F;
                    out.z = (random_fraction() - 0.5F) * 2.0F;
                    particle.position.x = out.x + effect->position.x;
                    particle.position.y = effect->position.y + out.y;
                    particle.position.z = effect->position.z + out.z;
                    float speed = (RANDOM_FRACTION() * 0.06F + 0.04F) * 2.0F;
                    vector_normalize(&out, &out);
                    vector_scale(&out, &out, speed);
                    particle.velocity.x = out.x;
                    particle.velocity.y = out.y;
                    particle.velocity.z = out.z;
                    float width = RANDOM_FRACTION() * 0.6F + 0.2F;
                    float height = RANDOM_FRACTION() * 0.6F + 0.2F;
                    vector_set(&particle.size, width, height,
                               RANDOM_FRACTION() * 0.6F + 0.2F, 1.0F);
                    vector_scale(&particle.size, &particle.size, 4.0F);
                    float x = RANDOM_FRACTION() * TURN_RADIANS;
                    float y = RANDOM_FRACTION() * TURN_RADIANS;
                    vector_set(&particle.angles, x, y,
                               RANDOM_FRACTION() * TURN_RADIANS, 1.0F);
                    x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
                    y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
                    vector_set(&particle.spin, x, y,
                               (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40),
                               1.0F);
                    particle_emit(fade_from_one_particles, &particle,
                                  &spread.x);
                }
                camera_rig_shake_at(camera_system.current,
                                    EFFECT_HYOGA_BURST_SHAKE,
                                    &effect->position.x);
                effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_BURST_SOUND,
                             &effect->position, effect->unit - units, 0);
                effect_sound(EFFECT_HYOGA_PIECES,
                             EFFECT_HYOGA_BURST_SECOND_SOUND, &effect->position,
                             effect->unit - units, 0);
            } else if (effect->age == effect->hyoga_words.burst_age + 1) {
                effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_BURST_SOUND,
                             &effect->position, effect->unit - units, 0);
            }
        }
        // the ring lies square to rest_normal
        if (effect->age % 3 == 0) {
            int count;
            if (effect->variant < 2) {
                if (effect->age < 15) {
                    count = 0;
                } else {
                    count = effect->age < 160;
                }
            } else if (effect->age < 15) {
                count = 0;
            } else if (effect->age < 45) {
                count = 2;
            } else {
                count = effect->age < 120 ? 1 : 2;
            }
            if (!(mesh_draw_count_before * (1.0F / MESH_DRAWS) >
                      EFFECT_LOAD_LIMIT ||
                  part_draw_count_before * (1.0F / PART_DRAWS) >
                      EFFECT_LOAD_LIMIT ||
                  count <= 0)) {
                Particle particle;
                Vector axis;
                Vector out;
                particle_reset(&particle);
                vector_copy3(&particle.position, &effect->position);
                particle.unit = effect->unit;
                particle.model = effect->unit->model;
                particle.meshes = flicker_points->meshes;
                particle.mesh = 0x1a;
                particle.life = 45;
                particle.color =
                    color_pack(effect_colors[4]) | EFFECT_HYOGA_RING_ALPHA;
                particle.fall = 0.004F;
                // @hack redundant: bounce stored as particle_reset left it
                particle.bounce = 0.0F;
                particle.faces_camera = 1;
                particle.kind = EFFECT_FURAU_ICE;
                Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
                float size;
                if (effect->variant == 2) {
                    size = random_fraction() * 0.4F + 1.1F;
                    particle.life = 80;
                } else {
                    size = random_fraction() * 0.2F + 0.6F;
                }
                particle.size.x = particle.size.y = particle.size.z = size;
                particle.size.w = 1.0F;
                matrix_load_base();
                vector_cross_inline(&axis, &axis_y, &effect->hyoga.rest_normal);
                vector_normalize(&axis, &axis);
                matrix_rotate_axis(
                    &axis.x,
                    vector_angle_units(&axis_y, &effect->hyoga.rest_normal));
                for (int i = 0; i < count; i++) {
                    float turn = random_fraction() * TURN_RADIANS;
                    if (particle.life <
                        effect->age - EFFECT_HYOGA_RING_CUT_AGE + 2) {
                        break;
                    }
                    float radius;
                    float height;
                    float lift;
                    if (effect->variant >= 2) {
                        radius = random_fraction() * 0.3F + 1.2F;
                        height = 0.1F;
                        lift = 0.25F;
                    } else {
                        radius = random_fraction() * 0.15F + 0.8F;
                        height = 0.03F;
                        lift = 0.09F;
                    }
                    out.x = sin(turn);
                    out.z = cos(turn);
                    out.x *= radius;
                    out.y = random_fraction() * height;
                    out.z *= radius;
                    matrix_current_transform_direction_in_place(&out.x);
                    // @hack spelling: the x and z sums reach their stores
                    // through references, not directly. the y sum has needless
                    // parentheses
                    const float &x = out.x + effect->position.x;
                    const float &z = effect->position.z + out.z;
                    particle.position.x = x;
                    particle.position.z = z;
                    particle.position.y = (out.y + effect->position.y) + lift;
                    float speed = random_fraction() * 0.015F + 0.03F;
                    if (effect->variant < 2) {
                        speed *= 0.3F;
                    }
                    int age = effect->age;
                    if (age > EFFECT_HYOGA_RING_CUT_AGE) {
                        if (effect->variant >= 2) {
                            speed += (age - EFFECT_HYOGA_RING_CUT_AGE) * 0.006F;
                        }
                        // @bug logic: reusing particle.life applies the age
                        // reduction twice to the second particle in the same
                        // step
                        particle.life +=
                            EFFECT_HYOGA_RING_CUT_AGE - effect->age;
                    }
                    out.y = 0.0F;
                    out.x = sin(turn - HALF_TURN_RADIANS / 2);
                    out.z = cos(turn - HALF_TURN_RADIANS / 2);
                    matrix_current_transform_direction_in_place(&out.x);
                    vector_set_length(&out, &out, speed);
                    particle.velocity.x = out.x;
                    particle.velocity.y = out.y;
                    particle.velocity.z = out.z;
                    particle.angles.z = random_fraction() * HALF_TURN_RADIANS;
                    float spin = random_fraction();
                    if (!(spin > 0.5F)) {
                        spin -= 1.0F;
                    }
                    particle.spin.z = spin * (TURN_RADIANS / 120);
                    particle_emit(shape_particles, &particle, &spread.x);
                }
            }
        }
    } else {
        grow = (1.0F / effect->life) * effect->age;
        float fade = 1.0F - grow;
        effect->hyoga.facing_scale.x += grow;
        effect->hyoga.facing_scale.z += grow;
        const float &half = grow * 0.5F;
        effect->hyoga.facing_scale.y += half;
        effect->hyoga.facing_scale.w = fade;
        effect->hyoga.upright_scale.x += grow;
        effect->hyoga.upright_scale.z += grow;
        effect->hyoga.upright_scale.y += half;
        effect->hyoga.upright_scale.w = fade * 0.6F;
        effect->hyoga.spin_scale.x += grow;
        effect->hyoga.spin_scale.z += grow;
        effect->hyoga.spin_scale.y += half;
        effect->hyoga.spin_scale.w = fade;
    }
    // the start took no light. both light calls below have no effect
    if (effect->age == EFFECT_HYOGA_END_AGE && effect->level) {
        if (effect->variant >= 2) {
            short variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
            effect_request(EFFECT_IMPACT, effect->unit, &variant, 1);
        }
        effect->variant = 0;
        effect->age = 0;
        effect->life = EFFECT_HYOGA_END_STEPS;
        effect->level = 0;
        effect_light_release(effect->light);
    } else {
        Vector color;
        vector_scale(
            &color, &effect->color,
            float_round(ABS(effect->age % 6 - 3) * (55.0F / 3) + 200.0F) *
                (1.0F / 255));
        effect_light_set_color(effect->light, color.x, color.y, color.z);
    }
}

#define EFFECT_HYOGA_LEVEL_3_END_AGE 227
#define EFFECT_HYOGA_LEVEL_3_DELAY 60
// after this age plus the delay, each step shortens a new wisp's life by one
#define EFFECT_HYOGA_WISP_CUT_AGE 144

// level 3 replaces the ring with wisps orbiting the player
void effect_hyoga_level_3_update(Effect *effect)
{
    int delay = 0;
    vector_copy3(&effect->position, &units[0].positions[0]);
    // @hack redundant: the test of variant, which holds at level 3: its low
    // byte is the level
    if (effect->variant >= 3) {
        delay = EFFECT_HYOGA_LEVEL_3_DELAY;
    }
    if (effect->age - delay > 53) {
        effect->hyoga.orbit.y =
            (effect->age - delay - 53) * (TURN_RADIANS / 60);
    }
    float grow;
    // @hack redundant: the test of variant, which is 3 as
    // item_unit_effect_request gives it. the else arm never runs. the end
    // clears level, so effect_hyoga_lower_update fades the effect out
    if (effect->variant >= 1 && effect->variant <= 3) {
        if (effect->age < 20) {
            grow = effect->age * 0.05F;
            effect->hyoga.facing_scale.w = grow;
            effect->hyoga.facing_scale.y = effect->hyoga.full_scale.y * grow;
            effect->hyoga.upright_scale.w = grow;
            effect->hyoga.upright_scale.y = effect->hyoga.facing_scale.y;
            effect->hyoga.ground_scale.x = effect->hyoga.full_scale.x * grow;
            effect->hyoga.ground_scale.z = effect->hyoga.full_scale.z * grow;
        } else {
            float sway =
                1.0F -
                sinf((effect->age - 20) * (TURN_RADIANS / TURN_DEGREES)) * 0.1F;
            effect->hyoga.facing_scale.y = effect->hyoga.full_scale.y;
            effect->hyoga.upright_scale.y = effect->hyoga.full_scale.y;
            effect->hyoga.facing_scale.w = 1.0F;
            effect->hyoga.upright_scale.w = 1.0F;
            effect->hyoga.ground_scale.x = effect->hyoga.full_scale.x;
            effect->hyoga.ground_scale.z = effect->hyoga.full_scale.z;
            effect->hyoga.facing_scale.x = sway * effect->hyoga.full_scale.x;
            effect->hyoga.facing_scale.z = sway * effect->hyoga.full_scale.z;
        }
        float rise;
        if (effect->age < 20) {
            rise = 0.0F;
        } else if (effect->age < 40) {
            // @hack type: the steps past 20 are cast to short though int
            // holds them
            rise = (short)(effect->age - 20) * 0.05F;
        } else {
            rise = 1.0F;
        }
        effect->hyoga.spin_scale.w = rise;
        effect->hyoga.ground_turn += effect->hyoga.ground_turn_step;
        effect->hyoga.unk_48 += HALF_TURN_RADIANS * 0.003F;
        effect->hyoga.first_spin += effect->hyoga.first_spin_step;
        effect->hyoga.second_spin += effect->hyoga.second_spin_step;
        if (effect->age == effect->hyoga_words.impact_age) {
            short variant = EFFECT_IMPACT_LONG_CHARGE_TILTED;
            effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
            variant = EFFECT_IMPACT_LONG_CHARGE_CROSSED;
            effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
        }
        if (effect->age <
            effect->hyoga_words.burst_age + effect->hyoga_words.burst_delay) {
            effect->hyoga.rising_scale.w =
                sqrtf((float)(effect->age - effect->hyoga_words.burst_delay) /
                      (effect->hyoga_words.burst_age - 1));
            effect->hyoga.rising_scale.y =
                effect->hyoga.rising_scale.w * effect->hyoga.rising_scale.x;
            if (effect->age == effect->hyoga_words.burst_age +
                                   effect->hyoga_words.burst_delay - 7) {
                short variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
                effect_request(EFFECT_IMPACT, effect->unit, &variant, 1);
            }
        }
        short life = 50;
        if (effect->age < 1) {
            effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_AGE_0_SOUND,
                         &effect->position, effect->unit - units, 0);
        } else if (effect->age == effect->hyoga_words.burst_delay +
                                      effect->hyoga_words.burst_age) {
            Particle particle;
            Vector out;
            particle_reset(&particle);
            vector_copy3(&particle.position, &effect->position);
            particle.unit = effect->unit;
            particle.model = effect->unit->model;
            particle.meshes = flicker_points->meshes;
            particle.life = life;
            particle.color = color_pack(effect_colors[2]);
            particle.fall = 0.4F;
            particle.bounce = 0.98F;
            // @hack redundant: as at the other levels, faces_camera stored as
            // particle_reset left it
            particle.faces_camera = 0;
            particle.kind = EFFECT_FURAU_ICE;
            Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
            for (int i = 0; i < effect->hyoga_words.burst_pieces; i++) {
                particle.mesh = rand() % 4 + 0x15;
                out.x = (random_fraction() - 0.5F) * 2.0F;
                out.y = random_fraction() * 2.5F;
                out.z = (random_fraction() - 0.5F) * 2.0F;
                particle.position.x = out.x + effect->position.x;
                particle.position.y = effect->position.y + out.y;
                particle.position.z = effect->position.z + out.z;
                float speed = (RANDOM_FRACTION() * 0.06F + 0.04F) * 2.0F;
                vector_normalize(&out, &out);
                vector_scale(&out, &out, speed);
                particle.velocity.x = out.x;
                particle.velocity.y = out.y;
                particle.velocity.z = out.z;
                float width = RANDOM_FRACTION() * 0.6F + 0.2F;
                float height = RANDOM_FRACTION() * 0.6F + 0.2F;
                vector_set(&particle.size, width, height,
                           RANDOM_FRACTION() * 0.6F + 0.2F, 1.0F);
                vector_scale(&particle.size, &particle.size, 4.0F);
                float x = RANDOM_FRACTION() * TURN_RADIANS;
                float y = RANDOM_FRACTION() * TURN_RADIANS;
                vector_set(&particle.angles, x, y,
                           RANDOM_FRACTION() * TURN_RADIANS, 1.0F);
                x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
                y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40);
                vector_set(&particle.spin, x, y,
                           (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 40),
                           1.0F);
                particle_emit(fade_from_one_particles, &particle, &spread.x);
            }
            camera_rig_shake_at(camera_system.current, EFFECT_HYOGA_BURST_SHAKE,
                                &effect->position.x);
            effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_BURST_SOUND,
                         &effect->position, effect->unit - units, 0);
            effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_BURST_SECOND_SOUND,
                         &effect->position, effect->unit - units, 0);
        } else if (effect->age == effect->hyoga_words.burst_delay +
                                      effect->hyoga_words.burst_age + 1) {
            effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_BURST_SOUND,
                         &effect->position, effect->unit - units, 0);
            effect->hyoga_words.burst_count++;
        }
        if (effect->age % 2 == 0) {
            // first mesh in each of 14 groups of four. each wisp picks one for
            // mesh and flicker_mesh
            int runs[14] = {0x1e, 0x22, 0x26, 0x2a, 0x2e, life, 0x36,
                            0x3a, 0x3e, 0x42, 0x46, 0x4a, 0x4e, 0x52};
            int wisps = 1;
            if (effect->age < 30) {
                wisps = 0;
            }
            if (!(mesh_draw_count_before * (1.0F / MESH_DRAWS) >
                      EFFECT_LOAD_LIMIT ||
                  part_draw_count_before * (1.0F / PART_DRAWS) >
                      EFFECT_LOAD_LIMIT) &&
                wisps > 0) {
                Particle particle;
                Vector along;
                Vector rim;
                particle_reset(&particle);
                particle.unit = effect->unit;
                particle.model = effect->unit->model;
                particle.meshes = flicker_points->meshes;
                unsigned int run = rand() % (sizeof(runs) / sizeof(runs[0]));
                particle.unk_1fc = 0;
                particle.life = 20;
                // @hack redundant: particle_reset already set the
                // colour, bounce, velocity and faces_camera values
                // stored here and below
                particle.color = OPAQUE_WHITE;
                particle.fall = 0.0F;
                particle.bounce = 0.0F;
                particle.kind = EFFECT_HYOGA;
                Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
                particle.velocity.x = 0.0F;
                particle.velocity.y = 0.0F;
                particle.velocity.z = 0.0F;
                particle.velocity.w = 0.0F;
                particle.mesh = runs[run];
                particle.flicker_mesh = particle.mesh;
                for (int i = 0; i < wisps; i++) {
                    rand();
                    // @hack type: cut_age uses short. int is enough for it
                    short cut_age = delay + EFFECT_HYOGA_WISP_CUT_AGE;
                    if (particle.life < effect->age - cut_age + 2) {
                        break;
                    }
                    if (effect->age > cut_age) {
                        particle.life += cut_age - effect->age;
                    }
                    float radius = RANDOM_FRACTION() * 0.4F + 1.9F - 0.2F;
                    vector_set_length(&along, &effect->hyoga.rest_normal, 2.0F);
                    vector_random_cylinder(&particle.position, &rim,
                                           &effect->position, &along, radius);
                    particle.position.y -= 0.25F;
                    // particle_step turns the offset in vars[1] about the
                    // player's position in vars[0]
                    particle.vars[0].x = units[0].positions[0].x;
                    particle.vars[0].y = units[0].positions[0].y;
                    particle.vars[0].z = units[0].positions[0].z;
                    particle.vars[1].x =
                        particle.position.x - units[0].positions[0].x;
                    particle.vars[1].y =
                        particle.position.y - units[0].positions[0].y;
                    particle.vars[1].z =
                        particle.position.z - units[0].positions[0].z;
                    float size = (random_fraction() * 0.3F + 0.7F) * 2.5F;
                    particle.size.x = size;
                    particle.size.y = size;
                    particle.size.z = size;
                    particle.size.w = 1.0F;
                    // @bug logic: replacing the mesh puts it below 0x1e.
                    // particle_step then turns the wisp instead of playing
                    // its run from flicker_mesh
                    particle.mesh = rand() % 4 + 0x15;
                    particle.angles.z = random_fraction() * TURN_RADIANS;
                    particle.spin.z =
                        (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
                    particle.faces_camera = 0;
                    particle_emit(shape_particles, &particle, &spread.x);
                }
            }
        }
    } else {
        grow = (1.0F / effect->life) * effect->age;
        float fade = 1.0F - grow;
        effect->hyoga.facing_scale.x += grow;
        effect->hyoga.facing_scale.z += grow;
        effect->hyoga.facing_scale.y += grow * 0.5F;
        effect->hyoga.facing_scale.w = fade;
        effect->hyoga.upright_scale.x += grow;
        effect->hyoga.upright_scale.z += grow;
        effect->hyoga.upright_scale.y += grow * 0.5F;
        effect->hyoga.upright_scale.w = fade * 0.6F;
        effect->hyoga.spin_scale.x += grow;
        effect->hyoga.spin_scale.z += grow;
        effect->hyoga.spin_scale.y += grow * 0.5F;
        effect->hyoga.spin_scale.w = fade;
    }
    // @hack redundant: the test of level, which holds at level 3
    if (effect->age == EFFECT_HYOGA_LEVEL_3_END_AGE && effect->level) {
        short variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
        effect_request(EFFECT_IMPACT, effect->unit, &variant, 1);
        effect->variant = 0;
        effect->age = 0;
        effect->life = EFFECT_HYOGA_END_STEPS;
        effect->level = 0;
    }
}

void effect_hyoga_pieces_update(Effect *effect)
{
    // @hack redundant: placement_count truncated, whose result nothing reads
    float_to_int(effect->hyoga_pieces.placement_count);
    effect->fade = random_fraction();
    if (effect->age == 60) {
        effect_hyoga_pieces_emit(effect);
    }
}

// the unit's moves in which it strikes, and in which the effect ends
#define EFFECT_SPARK_STRIKE_MOVE 13
#define EFFECT_SPARK_END_MOVE 7
#define EFFECT_SPARK_SHAKE 19 // as it strikes
// at EFFECT_SPARK_LATE_LEVEL and above, how much later the impacts and the
// pieces' hold and fall come
#define EFFECT_SPARK_LEVEL_3_DELAY 60
// the pieces' scale follows the player's height until the hold. from the fall,
// they narrow to nothing by EFFECT_SPARK_FALLEN_AGE
#define EFFECT_SPARK_HOLD_AGE 83
#define EFFECT_SPARK_FALL_AGE 96
#define EFFECT_SPARK_LATE_FALL_AGE 108
#define EFFECT_SPARK_FALLEN_AGE 116
// the life of a flicker. one thrown nearer to EFFECT_SPARK_FLICKER_END_AGE than
// that lives only up to it
#define EFFECT_SPARK_FLICKER_LIFE 32
#define EFFECT_SPARK_FLICKER_END_AGE 184

// variant is the spell level. other points to the player. level 3 also
// queues a heavy hit before the level 2 flashes
#define SPARK_LEVEL_1 1
#define SPARK_LEVEL_2 2
#define SPARK_LEVEL_3 3

void effect_spark_update(Effect *effect)
{
    int delay = 0;
    if (effect->variant >= EFFECT_SPARK_LATE_LEVEL) {
        delay = EFFECT_SPARK_LEVEL_3_DELAY;
    }
    // if the drop misses, the effect follows the player in x and z alone
    {
        Vector from;
        Vector to;
        Vector point;
        vector_copy3(&from, &units[0].positions[0]);
        vector_copy3(&to, &units[0].positions[0]);
        from.y += 0.5F;
        to.y -= 3.0F;
        if (probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
            vector_copy3(&effect->position, &point);
        } else {
            effect->position.x = units[0].positions[0].x;
            effect->position.z = units[0].positions[0].z;
        }
    }
    if (effect->spark_words.ending == 0 &&
        effect->unit->move == EFFECT_SPARK_END_MOVE) {
        effect->spark_words.ending = 1;
        effect->spark_words.ending_age = effect->age;
    }
    // the pieces' scale is how far part 1 of the player stands above part 3, as
    // a share of start_height
    if (effect->spark_words.ending == 0) {
        Unit *other = effect->other;
        effect->spark.piece_scale_y =
            (other->points[1].y - other->points[3].y) *
            (1.0F / effect->spark.start_height);
        if (effect->variant >= EFFECT_SPARK_LATE_LEVEL) {
            if (effect->age < delay + EFFECT_SPARK_HOLD_AGE) {
                effect->spark.piece_scale_x =
                    (effect->spark.piece_scale_y * 0.8F + 0.2F) * 1.6F;
                effect->spark.piece_scale_y =
                    effect->spark.piece_scale_y * 0.8F + 0.2F;
                effect->spark.piece_scale_x = effect->spark.piece_scale_x > 1.6F
                                                  ? 1.6F
                                                  : effect->spark.piece_scale_x;
                effect->spark.piece_scale_x =
                    1.37F > effect->spark.piece_scale_x
                        ? 1.37F
                        : effect->spark.piece_scale_x;
                effect->spark.piece_scale_y =
                    effect->spark.piece_scale_y > 1.15F
                        ? 1.15F
                        : effect->spark.piece_scale_y;
                effect->spark.piece_scale_y =
                    0.83F > effect->spark.piece_scale_y
                        ? 0.83F
                        : effect->spark.piece_scale_y;
            } else if (effect->age < delay + EFFECT_SPARK_LATE_FALL_AGE) {
                effect->spark.piece_scale_x = 1.37F;
                effect->spark.piece_scale_y = 0.83F;
            } else {
                // @bug arithmetic: EFFECT_SPARK_FALLEN_AGE omits the delay. the
                // fall begins at age 168, after its calculated end. width drops
                // from 1.37 to zero in one step
                effect->spark.piece_scale_x =
                    (EFFECT_SPARK_FALLEN_AGE - effect->age) *
                    (1.37F /
                     (EFFECT_SPARK_FALLEN_AGE - EFFECT_SPARK_LATE_FALL_AGE));
                effect->spark.piece_scale_y = 0.83F;
                LEVEL_CLAMP(effect->spark.piece_scale_x);
            }
        } else if (effect->age < EFFECT_SPARK_HOLD_AGE) {
            if (effect->variant == SPARK_LEVEL_2) {
                effect->spark.piece_scale_x =
                    effect->spark.piece_scale_y * 1.3F;
                effect->spark.piece_scale_y =
                    effect->spark.piece_scale_y * 0.95F;
            } else {
                effect->spark.piece_scale_x =
                    effect->spark.piece_scale_y * 0.98F;
                effect->spark.piece_scale_y =
                    effect->spark.piece_scale_y * 0.8F;
            }
            effect->spark.piece_scale_x = effect->spark.piece_scale_x > 1.3F
                                              ? 1.3F
                                              : effect->spark.piece_scale_x;
            effect->spark.piece_scale_x = 0.9F > effect->spark.piece_scale_x
                                              ? 0.9F
                                              : effect->spark.piece_scale_x;
            effect->spark.piece_scale_y = effect->spark.piece_scale_y > 1.0F
                                              ? 1.0F
                                              : effect->spark.piece_scale_y;
            effect->spark.piece_scale_y = 0.7F > effect->spark.piece_scale_y
                                              ? 0.7F
                                              : effect->spark.piece_scale_y;
        } else if (effect->age < EFFECT_SPARK_FALL_AGE) {
            effect->spark.piece_scale_x = 0.9F;
            effect->spark.piece_scale_y = 0.7F;
        } else {
            effect->spark.piece_scale_x =
                (EFFECT_SPARK_FALLEN_AGE - effect->age) *
                (0.9F / (EFFECT_SPARK_FALLEN_AGE - EFFECT_SPARK_FALL_AGE));
            effect->spark.piece_scale_y = 0.7F;
            LEVEL_CLAMP(effect->spark.piece_scale_x);
        }
        effect->spark.piece_scale_z = effect->spark.piece_scale_x;
    }
    if (effect->spark_words.ending == 0) {
        if (effect->age < 20) {
            float grow = effect->age * 0.05F;
            effect->spark.ground_scale = effect->spark.ground_full_scale * grow;
            effect->spark.ring_scale = effect->spark.ring_full_scale * grow;
            effect->spark.unk_34 = effect->spark.unk_30 * grow;
            effect->spark.facing_width = effect->spark.facing_full_width * grow;
            effect->spark.facing_height =
                effect->spark.facing_full_height * grow;
            effect->spark.ground_alpha = grow;
            effect->spark.ring_alpha = grow;
            effect->spark.unk_38 = grow;
            effect->spark.facing_alpha = grow;
        } else {
            effect->spark.facing_width =
                (1.0F -
                 sin((effect->age - 20) * (TURN_RADIANS / TURN_DEGREES)) *
                     0.2F) *
                effect->spark.facing_full_width;
        }
        if (effect->variant >= EFFECT_SPARK_LATE_LEVEL) {
            // particle_step picks a random mesh of a run's four each step
            int runs[11] = {32, 36, 40, 44, 48, 52, 56, 60, 64, 68, 72};
            int count = 1;
            if (effect->age % 3 == 0) {
                count = 0;
            }
            if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
                    EFFECT_LOAD_LIMIT ||
                part_draw_count_before * (1.0F / PART_DRAWS) >
                    EFFECT_LOAD_LIMIT) {
                count = 0;
            }
            if (count > 0) {
                Particle particle;
                particle_reset(&particle);
                particle.unit = effect->unit;
                particle.model = effect->unit->model;
                particle.meshes = flicker_points->meshes;
                short first = runs[rand() % (sizeof(runs) / sizeof(runs[0]))];
                particle.fall = 0.0F;
                // @hack redundant: bounce and, below, the colour stored as
                // particle_reset left them
                particle.bounce = 0.0F;
                particle.unk_1fc = 0;
                particle.color = OPAQUE_WHITE;
                particle.faces_camera = 1;
                particle.kind = EFFECT_SPARK;
                particle.mesh = first;
                particle.flicker_mesh = first;
                Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
                // mesh 31 starts 0.05 nearer the camera than its partner
                for (int i = 0; i < count; i++) {
                    random_fraction();
                    particle.velocity.x = random_fraction() - 0.5F;
                    particle.velocity.y = random_fraction() - 0.5F;
                    particle.velocity.z = random_fraction() - 0.5F;
                    vector_scale(&particle.velocity, &particle.velocity, 0.02F);
                    particle.life = EFFECT_SPARK_FLICKER_LIFE;
                    int age = effect->age;
                    if (age - 150 > 32) {
                        break;
                    }
                    if (age > EFFECT_SPARK_FLICKER_END_AGE -
                                  EFFECT_SPARK_FLICKER_LIFE) {
                        particle.life =
                            EFFECT_SPARK_FLICKER_END_AGE - effect->age;
                    }
                    // @hack spelling: extra parentheses around the product and
                    // 1.8F - 0.3F for 1.5F
                    float radius = (RANDOM_FRACTION() * 0.6F) + 1.8F - 0.3F;
                    Vector direction;
                    Vector rim;
                    vector_set_length(&direction, &effect->spark.rest_normal,
                                      2.6F);
                    vector_random_cylinder(&particle.position, &rim,
                                           &effect->position, &direction,
                                           radius);
                    particle.position.y += 0.35F;
                    float size = random_fraction() * 0.25F + 0.75F;
                    particle.size.x = size;
                    particle.size.y = size;
                    particle.size.z = size;
                    particle.size.w = 1.0F;
                    particle.mesh = first;
                    particle.angles.z = 0.0F;
                    particle_emit(shape_particles, &particle, &spread.x);
                    particle.mesh = 31;
                    particle.angles.z = random_fraction() * TURN_RADIANS;
                    // @bug logic: at age 178 and later, mesh 31 gets
                    // nonpositive life and no longer expires by age
                    particle.life -= 6;
                    Vector toward;
                    vector_subtract(&toward, &camera.position,
                                    &particle.position);
                    vector_set_length(&toward, &toward, 0.05F);
                    particle.position.x += toward.x;
                    particle.position.y += toward.y;
                    particle.position.z += toward.z;
                    particle_emit(shape_particles, &particle, &spread.x);
                }
            }
        }
    } else {
        int fading = effect->age - effect->spark_words.ending_age;
        if (fading < 20) {
            float level = 1.0F - fading * 0.05F;
            effect->spark.ground_alpha = level;
            effect->spark.ring_alpha = level;
            effect->spark.unk_38 = level;
            effect->spark.facing_alpha = level;
        } else {
            effect->spark_words.shown = 0;
        }
    }
    if (effect->age == 1) {
        Particle particle;
        particle_reset(&particle);
        Unit *other = effect->other;
        vector_copy3(&particle.position, &other->positions[0]);
        particle.kind = EFFECT_SPARK;
        particle.unit = other;
        switch (effect->variant) {
        case SPARK_LEVEL_2:
            particle.life = 202;
            break;
        case SPARK_LEVEL_3:
            particle.life = 282;
            break;
        default:
            particle.life = 168;
            break;
        }
        effect_spark_emit(&particle, other, effect->model);
    }
    {
        short variant;
        if (effect->age == delay + 20) {
            switch (effect->variant) {
            case SPARK_LEVEL_3:
                variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
                // fall through
            case SPARK_LEVEL_2:
                variant = EFFECT_IMPACT_CHARGE_TILTED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
                variant = EFFECT_IMPACT_CHARGE_CROSSED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
                break;
            case SPARK_LEVEL_1:
                variant = EFFECT_IMPACT_SMALL_TILTED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
                variant = EFFECT_IMPACT_SMALL_CROSSED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 0);
                break;
            }
        }
        if (effect->spark_words.struck == 0 &&
            effect->unit->move == EFFECT_SPARK_STRIKE_MOVE) {
            int started = 0;
            effect_sound(EFFECT_SPARK_BOLT, EFFECT_SPARK_STRIKE_SOUND,
                         &effect->other->positions[0], effect->unit - units, 0);
            switch (effect->variant) {
            case SPARK_LEVEL_3:
                variant = EFFECT_IMPACT_FACING_RUNS;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
                // fall through
            case SPARK_LEVEL_2:
                variant = EFFECT_IMPACT_CHARGE_CROSSED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
                variant = EFFECT_IMPACT_CHARGE_TILTED;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
                break;
            }
            variant = EFFECT_IMPACT_QUEUE_HEAVY_HIT;
            effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
            camera_rig_shake_at(camera_system.current, EFFECT_SPARK_SHAKE,
                                effect->other->position);
            // target each newly contacted visible character at the struck part.
            // if no bolt starts, target the player
            for (int i = 0; i < CONTACT_PAIRS; i++) {
                if (effect->unit->contacts[0].pairs[i].used &&
                    !effect->unit->contacts[1].pairs[i].used) {
                    Unit *partner =
                        &units[effect->unit->contacts[0].pairs[i].other];
                    if (partner->family == UNIT_CHARACTER &&
                        partner->shown == 1) {
                        short data[2];
                        data[0] = effect->variant;
                        data[1] = effect->unit->contacts[0].pairs[i].other_part;
                        effect_request(EFFECT_SPARK_BOLT, partner, data, 1);
                        started = 1;
                    }
                }
            }
            if (!started) {
                // effect_spark_bolt_start reads the part from the word
                // following variant. that word is struck, still zero
                effect_request(EFFECT_SPARK_BOLT, effect->other,
                               &effect->variant, 1);
                variant = EFFECT_IMPACT_GROUND_BURST;
                effect_request(EFFECT_IMPACT, effect->other, &variant, 1);
            }
            effect->spark_words.struck = 1;
        }
    }
}

// the item's move in which the effect fades out
#define EFFECT_KL_TWIST_END_MOVE 0x9d

// other is the item. once it is in its end move, or gone, the effect goes back
// to variant 0 and fades out
void effect_kl_twist_update(Effect *effect)
{
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    effect->kl_twist.orbit.y = effect->age * (TURN_RADIANS / 60);
    if (effect->variant >= 1 && effect->variant <= 3) {
        if (effect->age < 50) {
            effect->kl_twist.facing_scale.y = 0.0F;
            effect->kl_twist.facing_scale.w = 0.0F;
            effect->kl_twist.upright_scale.y = 0.0F;
            effect->kl_twist.upright_scale.w = 0.0F;
            effect->kl_twist.turning_scale.x = 0.0F;
            effect->kl_twist.turning_scale.z = 0.0F;
        } else if (effect->age < 70) {
            float rise = (effect->age - 50) * 0.05F;
            effect->kl_twist.facing_scale.y =
                effect->kl_twist.full_scale.y * rise;
            effect->kl_twist.facing_scale.w = rise;
            effect->kl_twist.upright_scale.y =
                effect->kl_twist.full_scale.y * rise;
            effect->kl_twist.upright_scale.w = rise;
            effect->kl_twist.turning_scale.x =
                effect->kl_twist.full_scale.x * rise;
            effect->kl_twist.turning_scale.z =
                effect->kl_twist.full_scale.z * rise;
        } else {
            effect->kl_twist.facing_scale.y = effect->kl_twist.full_scale.y;
            effect->kl_twist.facing_scale.w = 1.0F;
            effect->kl_twist.upright_scale.y = effect->kl_twist.full_scale.y;
            effect->kl_twist.upright_scale.w = 1.0F;
            effect->kl_twist.turning_scale.x = effect->kl_twist.full_scale.x;
            effect->kl_twist.turning_scale.z = effect->kl_twist.full_scale.z;
        }
        if (effect->age < 50) {
            effect->kl_twist.spin_scale.w = 0.0F;
        } else if (effect->age < 70) {
            // @hack type: the steps past 50 are cast to short though int
            // holds them
            effect->kl_twist.spin_scale.w = (short)(effect->age - 50) * 0.05F;
        } else {
            effect->kl_twist.spin_scale.w = 1.0F;
        }
        effect->kl_twist.turn += effect->kl_twist.turn_step;
        effect->kl_twist.first_spin += effect->kl_twist.first_spin_step;
        effect->kl_twist.second_spin += effect->kl_twist.second_spin_step;
    } else {
        float grow = (1.0F / effect->life) * effect->age;
        float fade = 1.0F - grow;
        effect->kl_twist.facing_scale.x += grow;
        effect->kl_twist.facing_scale.z += grow;
        const float half = grow * 0.5F;
        effect->kl_twist.facing_scale.y += half;
        effect->kl_twist.facing_scale.w = fade;
        effect->kl_twist.upright_scale.x += grow;
        effect->kl_twist.upright_scale.z += grow;
        effect->kl_twist.upright_scale.y += half;
        effect->kl_twist.upright_scale.w = fade * 0.6F;
        effect->kl_twist.spin_scale.x += grow;
        effect->kl_twist.spin_scale.z += grow;
        effect->kl_twist.spin_scale.y += half;
        effect->kl_twist.spin_scale.w = fade;
    }
    Unit *other = effect->other;
    unsigned short ended_variant =
        (other->family != UNIT_ITEM || other->move == EFFECT_KL_TWIST_END_MOVE)
            ? effect->variant
            : 0;
    if (ended_variant) {
        effect->variant = 0;
        effect->age = 0;
        effect->life = 30;
        // @bug logic: effect->light keeps the released index. when the fade
        // ends 30 steps later effect_release can free another effect's light
        effect_light_release(effect->light);
    } else if (effect->variant != 0) {
        Vector color;
        vector_scale(
            &color, &effect->color,
            float_round(ABS(effect->age % 6 - 3) * (55.0F / 3) + 200.0F) *
                (1.0F / 255));
        // @bug logic: outside the end move this effect can outlive its 600-step
        // light lease. reusing the index lets it recolour and release another
        // light
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        if (effect->life < effect->age + 2) {
            effect->life = effect->age + 2;
        }
    }
}
