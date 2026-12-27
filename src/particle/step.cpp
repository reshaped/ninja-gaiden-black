// particle_step, the step most lists of particles take, and its helpers

#include <math.h>
#include <stdlib.h>
#include "effect/kinds.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/kind_records.h"
#include "game/frame.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/texture_animation.h"
#include "stage/ids.h"
#include "system/main.h"
#include "ui/pulse.h"
#include "unit/kinds.h"
#include "unit/unit.h"

static inline void size_grow(Vector *size)
{
    size->x += 0.015F;
    size->y += 0.015F;
    size->z += 0.015F;
}

// the steps the kinds fade over, at the start of the life or at its end
#define FLICKER_FADE_STEPS 10
#define MOTES_FADE_STEPS 40
#define S_DOK_AURA_FADE_IN_STEPS 5
#define S_DOK_AURA_FADE_OUT_AGE 10 // its fade out lasts to the end
#define KAGE_PUFFS_FADE_IN_STEPS 8
#define KAGE_PUFFS_FADE_OUT_STEPS 10
#define BURST_FADE_IN_STEPS 5 // EFFECT_BOMB_BURST and EFFECT_ARW03_BLAST
#define BURST_FADE_OUT_STEPS 30
// the alpha of EFFECT_DEFEAT_PUFFS falls by DEFEAT_OPENING_FADE a step until
// DEFEAT_FADE_AGE, then to 0 over the steps left
#define DEFEAT_FADE_AGE 50
#define DEFEAT_OPENING_FADE 0.017F

// @hack link: use __forceinline instead of inline here and below to keep each
// helper inline wherever particle_step calls it
__forceinline void particle_flicker(Particle *particle)
{
    particle->mesh = rand() % 4 + particle->flicker_mesh;
    if (particle->age > (unsigned short)(particle->life - FLICKER_FADE_STEPS)) {
        particle->alpha =
            1.0F - (particle->age - particle->life + FLICKER_FADE_STEPS) *
                       (1.0F / FLICKER_FADE_STEPS);
    } else {
        particle->alpha = 1.0F;
    }
}

__forceinline void particle_node_animate(Particle *particle)
{
    if (particle->node) {
        if (particle->node->animations) {
            texture_animations_tick(particle->node->animations);
        }
        texture_animations_queue(&particle->node->states,
                                 particle->node->animations);
    }
}

void particle_step(ParticleList *list, Particle *particle)
{
    Vector point;
    Vector normal;
    float hit_distance;
    unsigned short surface;
    Vector delta;
    float fade;
    float age;
    float size;
    int loops;
    float alpha = (1.0F - particle_progress(particle)) *
                  ((particle->color >> 24) * (1.0F / 255.0F));
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    if (particle->bounce > 0.0F && (system_state.frame_count & 1)) {
        if (probe_segment(0, &particle->last_position.x, &particle->position.x,
                          &point, &normal, &hit_distance, &surface)) {
            vector_scale(&delta, &particle->velocity, -1.0F);
            Vector push;
            vector_scale(&push, &normal,
                         vector_dot_inline(&delta, &normal) * 2.0F);
            vector_add(&particle->velocity, &particle->velocity, &push);
            vector_scale(&particle->velocity, &particle->velocity,
                         particle->bounce);
        }
    }
    switch (particle->kind) {
    case EFFECT_SPLASH:
    case EFFECT_SMALL_SPLASH: {
        Vector up = {0.0F, 1.0F, 0.0F};
        vector_subtract(&delta, &particle->position, &camera.position);
        vector_normalize(&delta, &delta);
        // the sine of the camera's angle up or down to the particle
        float facing = vector_dot(&delta, &up);
        facing = float_abs(facing);
        if (facing > EIGHTH_TURN_COSINE) {
            fade = 1.0F -
                   (facing - EIGHTH_TURN_COSINE) * (1.0F / EIGHTH_TURN_COSINE);
            fade *= fade;
            fade *= fade;
            particle->alpha = fade * fade * particle->alpha;
        }
        break;
    }
    case EFFECT_WATER_DROPS:
        particle->alpha *= 0.5F;
        if (volume_kind(&particle->position.x) == VOLUME_WATER) {
            particle_list_remove(list, particle);
        }
        break;
    case EFFECT_MOTES: {
        fade = 1.0F;
        float glow =
            (sin(particle->age * 0.1025F) + cos(particle->age * 0.165F)) * 0.5F;
        glow = glow * 0.4F + 0.6F;
        if (glow > 1.0F) {
            glow = 1.0F;
        } else if (glow < 0.0F) {
            glow = 0.0F;
        }
        if (particle->age > (unsigned int)(particle->life - MOTES_FADE_STEPS)) {
            fade = 1.0F -
                   (particle->signed_age - particle->life + MOTES_FADE_STEPS) *
                       (1.0F / MOTES_FADE_STEPS);
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
        }
        particle->alpha = glow * fade;
        if ((int)(particle->age & 3) == rand() % 4) {
            Vector drift;
            drift.x =
                ((((float)rand() * (1.0F / (RAND_MAX + 1))) - 0.5F) * 0.0015F);
            drift.y = 0.0F;
            drift.z =
                ((((float)rand() * (1.0F / (RAND_MAX + 1))) - 0.5F) * 0.0015F);
            vector_add(&particle->velocity, &particle->velocity, &drift);
        }
        break;
    }
    case EFFECT_S_DOK_AURA: {
        if (particle->life < 0) {
            vector_scale(&delta, &particle->velocity,
                         cos(particle->age * particle->swing_rate) * 0.01F);
            vector_add(&particle->velocity_scale, &particle->velocity_scale,
                       &delta);
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_multiply(&particle->unit->matrices[UNIT_OWN_MATRICES]);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->velocity_scale.x);
            particle->alpha *= particle->unit->alpha;
            return;
        }
        if (particle->age < S_DOK_AURA_FADE_IN_STEPS) {
            particle->alpha =
                (particle->peak_alpha * (1.0F / S_DOK_AURA_FADE_IN_STEPS)) *
                particle->age;
        } else if (particle->age > S_DOK_AURA_FADE_OUT_AGE) {
            fade = particle->peak_alpha;
            fade -= (fade / (particle->life - S_DOK_AURA_FADE_OUT_AGE)) *
                    (particle->signed_age - S_DOK_AURA_FADE_OUT_AGE);
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
            particle->alpha = fade;
        } else {
            particle->alpha = particle->peak_alpha;
        }
        particle->alpha *= particle->unit->alpha;
        break;
    }
    case EFFECT_KAGE_PUFFS: {
        if (particle->age < KAGE_PUFFS_FADE_IN_STEPS) {
            particle->alpha = particle->age * (1.0F / KAGE_PUFFS_FADE_IN_STEPS);
        } else if (particle->signed_age >
                   particle->life - KAGE_PUFFS_FADE_OUT_STEPS) {
            fade = 1.0F - (particle->signed_age - particle->life +
                           KAGE_PUFFS_FADE_OUT_STEPS) *
                              (1.0F / KAGE_PUFFS_FADE_OUT_STEPS);
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
            particle->alpha = fade;
        } else {
            particle->alpha = 1.0F;
        }
        if (particle->unit->stage != STG_CAVE_02) {
            particle->alpha *= 0.8F;
        }
        vector_add(&particle->velocity_scale, &particle->velocity_scale,
                   &particle->velocity);
        vector_add(&particle->position, &particle->unit->positions[0],
                   &particle->velocity_scale);
        particle_node_animate(particle);
        short first;
        short last;
        switch (particle->unit->kind) {
        case CHAR_KAGE:
            if (particle->unit->stage != STG_CAVE_02) {
                first = 0x1e;
                last = 0x2d;
            } else {
                first = 0x45;
                last = 0x54;
            }
            break;
        case CHAR_KAGEX:
            first = 0x14;
            last = 0x23;
            break;
        case CHAR_S_KAG:
            first = 0x1a;
            last = 0x29;
            break;
        case CHAR_ARIO:
            first = 0x2b;
            last = 0x3a;
            break;
        default:
            particle_list_remove(list, particle);
            return;
        }
        if (!(particle->age & 1) && ++particle->mesh > last) {
            particle->mesh = first;
        }
        break;
    }
    case EFFECT_BOMB_BURST:
        if (particle->mesh != 4) {
            break;
        }
        if (particle->age < BURST_FADE_IN_STEPS) {
            particle->alpha = particle->age * (1.0F / BURST_FADE_IN_STEPS);
        } else {
            fade = 1.0F;
            if (particle->age >
                (unsigned int)(particle->life - BURST_FADE_OUT_STEPS)) {
                fade = 1.0F - (particle->signed_age - particle->life +
                               BURST_FADE_OUT_STEPS) *
                                  (1.0F / BURST_FADE_OUT_STEPS);
            }
            particle->alpha = fade;
        }
        particle->alpha *= 0.5F;
        particle->size.x += 0.01F;
        particle->size.y += 0.01F;
        break;
    case EFFECT_ARW03_BLAST:
        if (particle->age < BURST_FADE_IN_STEPS) {
            particle->alpha = particle->age * (1.0F / BURST_FADE_IN_STEPS);
        } else {
            fade = 1.0F;
            if (particle->age >
                (unsigned int)(particle->life - BURST_FADE_OUT_STEPS)) {
                fade = 1.0F - (particle->signed_age - particle->life +
                               BURST_FADE_OUT_STEPS) *
                                  (1.0F / BURST_FADE_OUT_STEPS);
            }
            particle->alpha = fade;
        }
        particle->alpha *= 0.5F;
        particle->size.x += 0.01F;
        particle->size.y += 0.01F;
        break;
        {
            Vector direction;
        case EFFECT_MARUB:
            switch (particle->node_count) {
            case EFFECT_MARUB_HELD:
                if (particle->unit->family == UNIT_NO_FAMILY) {
                    particle_list_remove(list, particle);
                    return;
                }
                vector_add(&particle->position, &particle->unit->positions[0],
                           &particle->velocity_scale);
                if (particle->unstretched < 1.0F) {
                    matrix_push_base();
                    matrix_product(&matrix_current, &matrix_current,
                                   &camera_matrices.view);
                    Matrix view;
                    matrix_current_get(&view);
                    matrix_pop(1);
                    vector_subtract(&delta, &particle->last_position,
                                    &particle->position);
                    // @bug logic: treating movement as a point adds the view
                    // matrix translation to the delta. moving the camera can
                    // turn the particle
                    point_transform(&direction.x, &delta.x, &view);
                    Vector up;
                    // @hack redundant: scale axis_y by 1 to copy it into up
                    // instead of calling vector_copy
                    vector_scale_all(&up, &axis_y, 1.0F);
                    particle->angles.z = vector_angle_radians(&up, &direction);
                    particle->size.y = (3.0F / particle->life) * particle->age;
                }
                break;
            // no emitter gives this mode
            case 1: {
                age = (float)particle->age;
                particle->size.y += age * 0.0025F;
                if (particle->age < 5) {
                    particle->alpha = age * 0.2F;
                } else {
                    particle->alpha = 1.0F - (particle->age - 5) *
                                                 (1.0F / (particle->life - 5U));
                }
                break;
            }
            case EFFECT_MARUB_GROWING: {
                size = particle->age * 0.9F + 2.5F;
                particle->size.z = particle->size.y = particle->size.x = size;
                break;
            }
            }
            break;
        case EFFECT_BODY_PUFFS:
            particle->size.x *= 0.96F;
            particle->size.y *= 0.96F;
            particle->spin.z *= 0.93F;
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            break;
        case EFFECT_FIRE_NINPO:
            switch (particle->variant) {
            case PARTICLE_FIRE_NINPO_RISING:
                particle->size.x *= 0.97F;
                particle->size.y *= 0.97F;
                particle->spin.z *= 0.93F;
                break;
            case PARTICLE_FIRE_NINPO_RING: {
                // the orbit tracks the camera and widens near the end.
                // ring_place selects the tilt and direction
                short life = particle->life;
                float radius = 1.4F;
                if ((short)((particle->ring_place & 0xf) + particle->age +
                            25) >= life) {
                    radius = ((particle->ring_place & 0xf) - life +
                              particle->age + 25) *
                                 0.126F +
                             1.4F;
                }
                float turn;
                if (particle->ring_place < 0x10) {
                    turn = (life - particle->age) * 0.026389377F;
                } else {
                    turn = (life - particle->age) * -0.035185836F;
                }
                turn += (particle->ring_place & 0xf) * (HALF_TURN_RADIANS / 8);
                int ring = particle->ring_place >> 4;
                Vector offset;
                offset.x = sin(turn) * radius;
                offset.y = 0.0F;
                offset.z = cos(turn) * radius;
                float tilt = 0.23561947F - ring * 0.70685834F;
                vector_copy3(&particle->vars[0], &particle->unit->positions[0]);
                matrix_load_base();
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_z_radians(tilt);
                matrix_rotate_y_radians(HALF_TURN_RADIANS / 36);
                matrix_move(&particle->vars[0].x);
                matrix_current_transform_point(&particle->position.x,
                                               &offset.x);
                particle->position.y += 1.05F;
                if (particle->age % 3 == 0) {
                    particle->mesh = rand() % 4 + particle->ring_mesh;
                    float shine = RANDOM_FRACTION() * 0.75F + 0.25F;
                    particle->alpha = shine;
                    particle->ring_shine =
                        (unsigned int)FLOAT_WORD((shine * 255.0F));
                    particle->color = (particle->color & 0xffffff) |
                                      particle->ring_shine << 24;
                } else {
                    particle->alpha = particle->ring_shine * (1.0F / 255.0F);
                    // @bug logic: ring_shine is below 0x100, so masking with
                    // 0xff000000 clears the packed alpha two steps in three.
                    // the draw reads the separate alpha field and hides the
                    // error
                    particle->color = (particle->color & 0xffffff) |
                                      (particle->ring_shine & 0xff000000);
                }
                break;
            }
            }
            break;
        case EFFECT_HYOGA:
            if (particle->mesh >= 0x1e && particle->mesh <= 0x55) {
                particle_flicker(particle);
            } else {
                particle->angles.y = particle->age * (HALF_TURN_RADIANS / 20);
            }
            // the particle circles the player at the offset vars[1], rising
            vector_copy3(&particle->vars[0], &units[0].positions[0]);
            particle->vars[1].y += 0.1F;
            matrix_load_base();
            matrix_rotate_y_radians(particle->age * (HALF_TURN_RADIANS / 18));
            matrix_move(&particle->vars[0].x);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->vars[1].x);
            break;
        case EFFECT_HYOGA_PIECES:
            if (particle->mesh == 0x10) {
                particle->alpha = random_fraction();
            }
            break;
        case EFFECT_SPARK:
            if (particle->mesh >= 0x20 && particle->mesh <= 0x4b) {
                particle_flicker(particle);
                break;
            }
            if (particle->mesh == 0x1f) {
                particle->alpha = random_fraction();
                break;
            }
            matrix_push(0);
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_multiply(
                &particle->unit->matrices[UNIT_OWN_MATRICES +
                                          float_to_int(particle->pinned_part)]);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->velocity_scale.x);
            matrix_pop(1);
            if (particle->age < 80) {
                float flicker = random_fraction();
                flicker *= 0.2F;
                particle->alpha =
                    (flicker + particle->age * 0.0037500001F) * 0.5F + 0.1F;
                particle->size.x = particle->size.y = particle->size.z =
                    random_fraction() * 0.5F + 0.7F;
            } else {
                particle->alpha -= 0.1F;
                particle->alpha =
                    particle->alpha > 1.0F ? 1.0F : particle->alpha;
                particle->alpha =
                    0.0F > particle->alpha ? 0.0F : particle->alpha;
            }
            break;
        case EFFECT_WEAPON_OVERLAY: {
            // @hack redundant: a direction to the camera that nothing reads
            vector_subtract(&direction, &camera.position,
                            &particle->unit->positions[0]);
            vector_set_length(&direction, &direction, 0.1F);
            matrix_push(0);
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->velocity_scale.x);
            matrix_pop(1);
            // effect_weapon_overlay_emit emits for these kinds alone, so
            // brightness is always set
            float brightness;
            switch (particle->unit->kind) {
            case ITEM_KATANA:
            case ITEM_SABER:
            case ITEM_SSABE:
            case ITEM_E_KATA:
            case ITEM_E_SABER:
            case ITEM_E_SSABE:
                if (!(particle->age & 1) && ++particle->mesh > 0xc) {
                    particle->mesh = 3;
                }
                brightness = 0.3F;
                break;
            case ITEM_KOKU:
            case ITEM_E_KOKU:
                if (!(particle->age & 1) && ++particle->mesh > 0xc) {
                    particle->mesh = 3;
                }
                brightness = 0.3F;
                break;
            case ITEM_BOKU:
            case ITEM_E_BOKU: {
                matrix_push(0);
                matrix_load_at(&particle->unit->matrices[0],
                               particle->unit->position);
                matrix_multiply(&particle->unit->matrices[UNIT_OWN_MATRICES]);
                matrix_current_transform_point(&particle->position.x,
                                               &particle->velocity_scale.x);
                matrix_pop(1);
                if (particle->mesh != 0x12) {
                    if (!(particle->age & 1) && ++particle->mesh > 0x11) {
                        particle->mesh = 3;
                    }
                } else {
                    vector_subtract(&delta, &camera.position,
                                    &particle->position);
                    vector_set_length(&delta, &delta, -0.1F);
                    vector_add(&particle->position, &particle->position,
                               &delta);
                }
                brightness = 0.15F;
                break;
            }
            case ITEM_BOKUX:
            case ITEM_E_BOKUX: {
                matrix_push(0);
                matrix_load_at(&particle->unit->matrices[0],
                               particle->unit->position);
                matrix_multiply(&particle->unit->matrices[UNIT_OWN_MATRICES]);
                matrix_current_transform_point(&particle->position.x,
                                               &particle->velocity_scale.x);
                matrix_pop(1);
                if (particle->mesh != 0x12) {
                    if (!(particle->age & 1) && ++particle->mesh > 0x11) {
                        particle->mesh = 3;
                    }
                } else {
                    vector_subtract(&delta, &camera.position,
                                    &particle->position);
                    vector_set_length(&delta, &delta, -0.1F);
                    vector_add(&particle->position, &particle->position,
                               &delta);
                }
                brightness = 0.15F;
                break;
            }
            case ITEM_ZANBA:
            case ITEM_E_ZANBA:
            case ITEM_E_ZANBA2:
            case ITEM_E_ZANBA3:
                if (!(particle->age & 1) && ++particle->mesh > 0xd) {
                    particle->mesh = 4;
                }
                brightness = 0.3F;
                break;
            case ITEM_HAMMER:
            case ITEM_E_HAMMER:
            case ITEM_E_HAMMER2:
                if (!(particle->age & 1) && ++particle->mesh > 0x17) {
                    particle->mesh = 0xe;
                }
                brightness = 0.3F;
                break;
            case ITEM_SKATA:
            case ITEM_E_SKATA:
                brightness = 0.3F;
                break;
            }
            if (particle->life < 0) {
                if (particle->age < 20) {
                    particle->alpha = (brightness * 0.05F) * particle->age;
                    break;
                }
                particle->alpha = particle->unit->alpha * brightness;
                break;
            }
            // @hack spelling: calculate progress directly instead of calling
            // particle_progress here and in EFFECT_ARMY, EFFECT_HELI,
            // EFFECT_TANK, EFFECT_TRUCK_SHOT, EFFECT_MSQUARE, EFFECT_BULLET_HIT
            // and EFFECT_BULLET_BURST
            particle->alpha = 1.0F - particle->age * (1.0F / particle->life);
            particle->alpha =
                brightness * particle->unit->alpha * particle->alpha;
            break;
        }
        case EFFECT_CHARACTER_VARIANT:
            switch (particle->variant) {
            case EFFECT_80_FLAKES: {
                // velocity moves the point in vars[0]. while the camera
                // looks toward that point, the particle is held 0.1 to 1
                // nearer the camera
                //
                // @hack redundant: direction is cleared here and in
                // EFFECT_DEFEAT_MESH_RUNS and EFFECT_DEFEAT_FLAKES, though
                // every path that reads it sets it first
                vector_set(&direction, 0.0F, 0.0F, 0.0F, 0.0F);
                particle->alpha *= 0.7F;
                if (particle->age == 1) {
                    vector_copy3(&particle->vars[0], &particle->position);
                }
                if (particle->age > 1) {
                    Vector back;
                    vector_subtract(&back, &camera.position, &camera.target);
                    vector_set_xyz(&direction,
                                   camera.position.x - particle->vars[0].x,
                                   camera.position.y - particle->vars[0].y,
                                   camera.position.z - particle->vars[0].z);
                    if (vector_dot(&back, &direction) > 0.0F) {
                        float distance = vector_length(&direction);
                        size = particle->size.x * 0.15F + 0.2F;
                        float reach = size > 1.0F ? 1.0F : size;
                        if (distance < 5.0F) {
                            reach = (distance - 2.0F) * reach * 0.33333334F;
                        }
                        if (reach > 1.0F) {
                            reach = 1.0F;
                        } else if (reach < 0.1F) {
                            reach = 0.1F;
                        }
                        vector_set_length(&direction, &direction, reach);
                        vector_add(&particle->position, &particle->vars[0],
                                   &direction);
                    }
                    vector_add(&particle->vars[0], &particle->vars[0],
                               &particle->velocity);
                }
                if (particle->unit->stage == STG_CAVE_02) {
                    switch (particle->mesh_run) {
                    case 0:
                    case 1:
                        particle->mesh = 0x65;
                        break;
                    case 2:
                    case 3:
                        particle->mesh = 0x66;
                        break;
                    case 4:
                        particle->mesh = 0x64;
                        break;
                    }
                } else {
                    short first;
                    unsigned short last;
                    switch (particle->mesh_run) {
                    case 0:
                        first = 0x4d;
                        last = 0x5c;
                        loops = 1;
                        break;
                    case 1:
                        first = 0x17;
                        last = 0x28;
                        loops = 0;
                        break;
                    case 2:
                        first = 0x29;
                        last = 0x3a;
                        loops = 0;
                        break;
                    case 3:
                        first = 0x3b;
                        last = 0x4c;
                        loops = 0;
                        break;
                    case 4: {
                        first = 5;
                        last = 0x16;
                        loops = 0;
                        vector_subtract(&direction, &particle->position,
                                        &camera.position);
                        vector_set_length(&direction, &direction, 0.05F);
                        vector_add(&particle->position, &particle->position,
                                   &direction);
                        break;
                    }
                    default:
                        first = last = particle->mesh;
                        loops = 1;
                        break;
                    }
                    if (particle->age % particle->mesh_steps == 0 &&
                        ++particle->mesh > last) {
                        if (loops) {
                            particle->mesh = first;
                        } else {
                            particle_list_remove(list, particle);
                        }
                    }
                }
                break;
            }
            }
            break;
        case EFFECT_DEFEAT:
            switch (particle->variant) {
            case EFFECT_DEFEAT_PUFFS: {
                if (particle->age > DEFEAT_FADE_AGE) {
                    float start = DEFEAT_FADE_AGE * DEFEAT_OPENING_FADE;
                    start = 1.0F - start;
                    // @hack spelling: group elapsed and length in an Interval
                    // instead of two separate ints. both count steps from
                    // DEFEAT_FADE_AGE
                    struct Interval {
                        int elapsed;
                        int length;
                    };
                    const Interval phase = {particle->signed_age -
                                                DEFEAT_FADE_AGE,
                                            particle->life - DEFEAT_FADE_AGE};
                    fade = 1.0F / phase.length;
                    particle->size.w += (fade * 0.08F) * phase.elapsed;
                    size = particle->size.w;
                    particle->alpha = start - (fade * start) * phase.elapsed;
                    particle->alpha =
                        particle->alpha > 1.0F ? 1.0F : particle->alpha;
                    particle->alpha =
                        0.0F > particle->alpha ? 0.0F : particle->alpha;
                } else {
                    age = (float)particle->age;
                    particle->size.w += age * 0.0016F;
                    size = particle->size.w;
                    particle->alpha = 1.0F - age * DEFEAT_OPENING_FADE;
                    if (particle->age < 3) {
                        floats3_multiply(&particle->velocity.x,
                                         &particle->velocity.x,
                                         &particle->velocity_scale.x);
                    }
                }
                vector_set_xyz(&particle->size, size, size, size);
                break;
            }
            case EFFECT_DEFEAT_MESH_RUNS: {
                vector_set(&direction, 0.0F, 0.0F, 0.0F, 0.0F);
                particle->alpha *= 0.7F;
                // as EFFECT_80_FLAKES, but held off its place on the part
                // instead of vars[0] while stays_on_part is set
                if (particle->stays_on_part) {
                    matrix_push(0);
                    matrix_load_at(&particle->unit->matrices[0],
                                   particle->unit->position);
                    matrix_multiply(
                        &particle->unit->matrices[UNIT_OWN_MATRICES +
                                                  particle->from_part]);
                    matrix_current_transform_point(&particle->position.x,
                                                   &particle->velocity_scale.x);
                    matrix_pop(1);
                }
                if (particle->age == 1) {
                    vector_copy3(&particle->vars[0], &particle->position);
                }
                if (particle->age > 1) {
                    Vector back;
                    vector_subtract(&back, &camera.position, &camera.target);
                    vector_subtract(&direction, &camera.position,
                                    &particle->vars[0]);
                    if (vector_dot(&back, &direction) > 0.0F) {
                        float distance = vector_length(&direction);
                        size = particle->size.x * 0.15F + 0.2F;
                        float reach = size > 1.0F ? 1.0F : size;
                        if (distance < 5.0F) {
                            reach = (distance - 2.0F) * reach * 0.33333334F;
                        }
                        if (reach > 1.0F) {
                            reach = 1.0F;
                        } else if (reach < 0.1F) {
                            reach = 0.1F;
                        }
                        vector_set_length(&direction, &direction, reach);
                        if (particle->stays_on_part) {
                            vector_add(&particle->position, &particle->position,
                                       &direction);
                        } else {
                            vector_add(&particle->position, &particle->vars[0],
                                       &direction);
                        }
                    }
                    vector_add(&particle->vars[0], &particle->vars[0],
                               &particle->velocity);
                }
                if (particle->unit->stage == STG_CAVE_02) {
                    switch (particle->mesh_run) {
                    case 0:
                    case 1:
                        particle->mesh = 0x65;
                        break;
                    case 2:
                    case 3:
                        particle->mesh = 0x66;
                        break;
                    case 4:
                        particle->mesh = 0x64;
                        break;
                    }
                } else {
                    short first;
                    unsigned short last;
                    switch (particle->mesh_run) {
                    case 0:
                        first = 0x4d;
                        last = 0x5c;
                        loops = 1;
                        break;
                    case 1:
                        first = 0x17;
                        last = 0x28;
                        loops = 0;
                        break;
                    case 2:
                        first = 0x29;
                        last = 0x3a;
                        loops = 0;
                        break;
                    case 3:
                        first = 0x3b;
                        last = 0x4c;
                        loops = 0;
                        break;
                    case 4: {
                        first = 5;
                        last = 0x16;
                        loops = 0;
                        vector_subtract(&direction, &particle->position,
                                        &camera.position);
                        vector_set_length(&direction, &direction, 0.05F);
                        vector_add(&particle->position, &particle->position,
                                   &direction);
                        break;
                    }
                    default:
                        first = last = particle->mesh;
                        loops = 1;
                        break;
                    }
                    if (particle->age % particle->mesh_steps == 0 &&
                        ++particle->mesh > last) {
                        if (loops) {
                            particle->mesh = first;
                        } else {
                            particle_list_remove(list, particle);
                        }
                    }
                }
                break;
            }
            case EFFECT_DEFEAT_FLAKES: {
                vector_set(&direction, 0.0F, 0.0F, 0.0F, 0.0F);
                particle->alpha *= 0.7F;
                if (particle->age == 1) {
                    vector_copy3(&particle->vars[0], &particle->position);
                }
                if (particle->age > 1) {
                    Vector back;
                    vector_subtract(&back, &camera.position, &camera.target);
                    vector_subtract(&direction, &camera.position,
                                    &particle->vars[0]);
                    if (vector_dot(&back, &direction) > 0.0F) {
                        float distance = vector_length(&direction);
                        size = particle->size.x * 0.15F + 0.2F;
                        float reach = size > 1.0F ? 1.0F : size;
                        if (distance < 5.0F) {
                            reach = (distance - 2.0F) * reach * 0.33333334F;
                        }
                        if (reach > 1.0F) {
                            reach = 1.0F;
                        } else if (reach < 0.1F) {
                            reach = 0.1F;
                        }
                        vector_set_length(&direction, &direction, reach);
                        vector_add(&particle->position, &particle->vars[0],
                                   &direction);
                    }
                    vector_add(&particle->vars[0], &particle->vars[0],
                               &particle->velocity);
                }
                if (particle->unit->stage == STG_CAVE_02) {
                    switch (particle->mesh_run) {
                    case 0:
                    case 1:
                        particle->mesh = 0x65;
                        break;
                    case 2:
                    case 3:
                        particle->mesh = 0x66;
                        break;
                    case 4:
                        particle->mesh = 0x64;
                        break;
                    }
                } else {
                    short first;
                    unsigned short last;
                    switch (particle->mesh_run) {
                    case 0:
                        first = 0x4d;
                        last = 0x5c;
                        loops = 1;
                        break;
                    case 1:
                        first = 0x17;
                        last = 0x28;
                        loops = 0;
                        break;
                    case 2:
                        first = 0x29;
                        last = 0x3a;
                        loops = 0;
                        break;
                    case 3:
                        first = 0x3b;
                        last = 0x4c;
                        loops = 0;
                        break;
                    case 4: {
                        first = 5;
                        last = 0x16;
                        loops = 0;
                        vector_subtract(&direction, &particle->position,
                                        &camera.position);
                        vector_set_length(&direction, &direction, 0.05F);
                        vector_add(&particle->position, &particle->position,
                                   &direction);
                        break;
                    }
                    default:
                        first = last = particle->mesh;
                        loops = 1;
                        break;
                    }
                    if (particle->age % particle->mesh_steps == 0 &&
                        ++particle->mesh > last) {
                        if (loops) {
                            particle->mesh = first;
                        } else {
                            particle_list_remove(list, particle);
                        }
                    }
                }
                break;
            }
            case EFFECT_DEFEAT_GROWING_SHAPES:
                if (particle->sets_states == 1) {
                    particle_step_follow_part(list, particle);
                } else {
                    particle->alpha *= 0.9F;
                }
                break;
            }
            break;
        }
    case EFFECT_HIT_DEBRIS:
        if (particle->mesh == 0x87) {
            size_grow(&particle->size);
        }
        break;
    case EFFECT_UFO:
        if (particle->trail_count == 1) {
            if (!(particle->age & 1) && ++particle->mesh > 0x18) {
                particle->mesh = 8;
            }
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
        }
        break;
    case EFFECT_SUMAU:
        switch (particle->mesh) {
        case SUMAU_FLICKER_MESH:
            particle->alpha = random_fraction();
            break;
        case SUMAU_BURST_MESH:
            particle_node_animate(particle);
            break;
        }
        break;
    case EFFECT_SWAT:
        if (particle->trail_count == 0) {
            particle->spin.z *= 0.99F;
            particle->size.x += 0.1F;
            particle->size.y += 0.1F;
        }
        break;
    case EFFECT_ARMY:
        if (particle->step_variant == 4) {
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            floats3_multiply(&particle->spin.x, &particle->spin.x,
                             &particle->velocity_scale.x);
            particle->alpha =
                (1.0F - (particle->age * (1.0F / particle->life))) * 0.3F;
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
        }
        break;
    case EFFECT_HELI:
        switch (particle->step_variant) {
        case 1:
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            floats3_multiply(&particle->spin.x, &particle->spin.x,
                             &particle->velocity_scale.x);
            particle->alpha =
                (1.0F - (particle->age * (1.0F / particle->life))) * 0.3F;
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
            break;
        case 2:
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
            break;
        }
        break;
    case EFFECT_TANK:
        if (particle->trail_count == 4) {
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            floats3_multiply(&particle->spin.x, &particle->spin.x,
                             &particle->velocity_scale.x);
            particle->alpha =
                (1.0F - (particle->age * (1.0F / particle->life))) * 0.3F;
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
        }
        break;
    case EFFECT_TRUCK_SHOT:
        switch (particle->trail_count) {
        case 1:
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            floats3_multiply(&particle->spin.x, &particle->spin.x,
                             &particle->velocity_scale.x);
            particle->alpha =
                (1.0F - (particle->age * (1.0F / particle->life))) * 0.3F;
            particle->size.x += 0.01F;
            particle->size.y += 0.01F;
            break;
        case 2:
            particle->spin.z *= 0.99F;
            particle->size.x += 0.1F;
            particle->size.y += 0.1F;
            break;
        }
        break;
    case EFFECT_MSQUARE:
        if (particle->pulses == 1 && particle->mesh == 7) {
            // @bug arithmetic: pulse gives 64 to 255, and nothing divides it by
            // 255. the mesh draws opaque, with neither pulse nor fade, until
            // the last steps of the life
            particle->alpha =
                pulse(particle->age, 0xff, 0x40, steps_per_second) *
                (1.0F - particle->age * (1.0F / particle->life));
        }
        break;
    case EFFECT_BULLET_HIT:
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        floats3_multiply(&particle->spin.x, &particle->spin.x,
                         &particle->velocity_scale.x);
        if (particle->scatter_unit_kind != ITEM_BULLT_02) {
            particle->alpha = 1.0F - particle->age * (1.0F / particle->life);
        } else {
            particle->alpha =
                (1.0F - particle->age * (1.0F / particle->life)) * 0.5F;
        }
        vector_add(&particle->size, &particle->size, &particle->vars[0]);
        break;
    case EFFECT_BULLET_BURST:
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        floats3_multiply(&particle->spin.x, &particle->spin.x,
                         &particle->velocity_scale.x);
        if (particle->scatter_unit_kind != ITEM_BULLT_02) {
            particle->alpha = 1.0F - particle->age * (1.0F / particle->life);
        } else {
            particle->alpha =
                (1.0F - particle->age * (1.0F / particle->life)) * 0.5F;
        }
        vector_add(&particle->size, &particle->size, &particle->vars[0]);
        break;
    case EFFECT_BLAST_00: {
        // vars[0] is a centre. the particle swings out from it along the
        // heading vars[1].y by 0.3 to 1.5 times vars[1].x, and up by 0.05 to 1
        // times vars[1].z
        float heading = particle->vars[1].y;
        float time = particle->age * (1.0F / 48);
        float radius =
            ((cos(HALF_TURN_RADIANS * 1.6F * time) + 1.0F) * 0.6F + 0.3F) *
            particle->vars[1].x;
        float height =
            (sin((time * 1.45F - 0.75F) * HALF_TURN_RADIANS) + 1.0F) *
            particle->vars[1].z * 0.5F;
        height = height > particle->vars[1].z ? particle->vars[1].z : height;
        float lowest = particle->vars[1].z * 0.05F;
        if (lowest > height) {
            height = lowest;
        }
        Vector place;
        vector_copy3(&place, &particle->vars[0]);
        place.x += cos(heading) * radius;
        place.y += height;
        place.z += sin(heading) * radius;
        vector_copy3(&particle->position, &place);
        if (particle->polar_fade_in > 0 &&
            particle->polar_fade_in > particle->age) {
            particle->alpha =
                (float)particle->age / (float)particle->polar_fade_in;
        } else {
            unsigned int fade_steps = particle->polar_fade_out;
            unsigned int steps = particle->age;
            if (steps > particle->life - fade_steps) {
                steps = steps - particle->life + fade_steps;
                particle->alpha = 1.0F - (float)steps / (float)fade_steps;
            } else {
                particle->alpha = 1.0F;
            }
        }
        particle->alpha *= 0.35F;
        break;
    }
    case EFFECT_FURAU_ICE:
        particle->alpha *= 0.4F;
        break;
    case EFFECT_SM_SY:
        if (particle->mesh == 0x51) {
            particle->alpha = random_fraction() * particle->alpha;
        }
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        break;
    case EFFECT_DRAGN:
        switch (particle->variant) {
        case EFFECT_DRAGN_FLICKER:
            particle->alpha = random_fraction();
            if (particle->age > 0 && !(particle->age & 1) &&
                ++particle->mesh > 0x59) {
                particle->mesh = 0x57;
            }
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            break;
        case EFFECT_DRAGN_PLUME:
        case EFFECT_DRAGN_BURST: {
            // @hack spelling: read velocity through a reference and scale
            // x, y and z separately. one call to floats3_multiply could
            // scale all three
            const Vector &velocity = particle->velocity;
            particle->velocity.x = velocity.x * particle->velocity_scale.x;
            particle->velocity.y = velocity.y * particle->velocity_scale.y;
            particle->velocity.z = velocity.z * particle->velocity_scale.z;
            particle->alpha *= 0.7F;
            break;
        }
        case EFFECT_DRAGN_BODY: {
            vector_subtract(&delta, &camera.position, &particle->vars[0]);
            vector_set_length(&delta, &delta, particle->vars[0].w);
            vector_add(&particle->position, &particle->vars[0], &delta);
            float progress = (float)particle->age / particle->life;
            particle->alpha = 1.0F - progress * progress;
            particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
            particle->alpha = 0.0F > particle->alpha ? 0.0F : particle->alpha;
            break;
        }
        }
        break;
    case EFFECT_REVIVE:
        particle_follow_part_fading(particle);
        break;
    case EFFECT_ARW01_HIT:
        switch (particle->variant) {
        case EFFECT_BLOOD_PLAIN:
            if (particle->age % 5 == 0) {
                particle->mesh++;
            }
            if (particle->mesh > 0x48) {
                particle->mesh = 0x48;
            }
            break;
        case EFFECT_BLOOD_VARIANT_CC:
            if (particle->age % 5 == 0) {
                particle->mesh++;
            }
            if (particle->mesh > 0x21) {
                particle->mesh = 0x21;
            }
            break;
        case EFFECT_BLOOD_SPARKS:
            if (!(particle->age & 1)) {
                particle->mesh++;
            }
            if (particle->mesh > 0x66) {
                particle->mesh = 0x63;
            }
            particle->alpha = random_fraction() * particle->alpha * 1.2F;
            particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
            particle->alpha = 0.0F > particle->alpha ? 0.0F : particle->alpha;
            break;
        }
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        break;
    }
}
