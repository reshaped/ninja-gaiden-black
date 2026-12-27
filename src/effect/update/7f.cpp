// the update of EFFECT_DEFEAT, by its variant

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/update.h"
#include "game/frame.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_cast.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/ids.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/update/7f/values.inc"

void effect_defeat_shapes_update(Effect *effect);
void effect_defeat_mesh_runs_update(Effect *effect);
void effect_defeat_bursts_update(Effect *effect);
void effect_defeat_spatter_update(Effect *effect);
void effect_defeat_flakes_update(Effect *effect);
void effect_defeat_growing_shapes_update(Effect *effect);

// the settings of effect_defeat_puffs_update. it throws count particles a step,
// from lift above the effect. each goes out at up to speed_out, and up at
// rise_least to rise_least + rise_spread. it lives life_least to life_least +
// life_spread - 1 steps
float effect_defeat_puffs_lift = EFFECT_DEFEAT_PUFFS_LIFT_INITIAL;
float effect_defeat_puffs_speed_out = EFFECT_DEFEAT_PUFFS_SPEED_OUT_INITIAL;
float effect_defeat_puffs_rise_least = EFFECT_DEFEAT_PUFFS_RISE_LEAST_INITIAL;
float effect_defeat_puffs_rise_spread = EFFECT_DEFEAT_PUFFS_RISE_SPREAD_INITIAL;
float unread_422d74 = EFFECT_DEFEAT_UNREAD_0_INITIAL;
// a particle's velocity_scale is from most - spread to most
float effect_defeat_puffs_velocity_scale_most =
    EFFECT_DEFEAT_PUFFS_VELOCITY_SCALE_MOST_INITIAL;
float effect_defeat_puffs_velocity_scale_spread =
    EFFECT_DEFEAT_PUFFS_VELOCITY_SCALE_SPREAD_INITIAL;
// a particle's size is from least to least + spread
float effect_defeat_puffs_size_least = EFFECT_DEFEAT_PUFFS_SIZE_LEAST_INITIAL;
float effect_defeat_puffs_size_spread = EFFECT_DEFEAT_PUFFS_SIZE_SPREAD_INITIAL;
float effect_defeat_puffs_fall = EFFECT_DEFEAT_PUFFS_FALL_INITIAL;
unsigned short effect_defeat_puffs_count = EFFECT_DEFEAT_PUFFS_COUNT_INITIAL;
// last emission age and sound trigger age
unsigned short effect_defeat_puffs_last_age =
    EFFECT_DEFEAT_PUFFS_LAST_AGE_INITIAL;
int effect_defeat_puffs_life_least = EFFECT_DEFEAT_PUFFS_LIFE_LEAST_INITIAL;
unsigned short effect_defeat_puffs_life_spread =
    EFFECT_DEFEAT_PUFFS_LIFE_SPREAD_INITIAL;

// the load of the processor or the graphics chip, in percent, from which
// EFFECT_DEFEAT_GROWING_SHAPES throws nothing on some kinds of unit
int effect_defeat_growing_shapes_load_limit =
    EFFECT_DEFEAT_GROWING_SHAPES_LOAD_LIMIT_INITIAL;

float unread_422da0 = EFFECT_DEFEAT_UNREAD_1_INITIAL;
float unread_422da4 = EFFECT_DEFEAT_UNREAD_2_INITIAL;

// effect_defeat_puffs_update's particles start from ring_radius to ring_radius
// + ring_spread out from the point lift above the effect. nothing writes
// either, so they all start at the point itself
float effect_defeat_puffs_ring_radius = 0.0F;
float effect_defeat_puffs_ring_spread = 0.0F;

void effect_defeat_update(Effect *effect)
{
    switch (effect->variant) {
    case EFFECT_DEFEAT_SHAPES:
        effect_defeat_shapes_update(effect);
        break;
    case EFFECT_DEFEAT_MESH_RUNS:
        effect_defeat_mesh_runs_update(effect);
        break;
    case EFFECT_DEFEAT_PUFFS:
        effect_defeat_puffs_update(effect);
        break;
    // @hack spelling: the switch lists EFFECT_DEFEAT_SPATTER before
    // EFFECT_DEFEAT_BURSTS, out of order
    case EFFECT_DEFEAT_SPATTER:
        effect_defeat_spatter_update(effect);
        break;
    case EFFECT_DEFEAT_BURSTS:
        effect_defeat_bursts_update(effect);
        break;
    case EFFECT_DEFEAT_FLAKES:
        effect_defeat_flakes_update(effect);
        break;
    case EFFECT_DEFEAT_GROWING_SHAPES:
        effect_defeat_growing_shapes_update(effect);
        break;
    // @hack redundant: startup releases this variant before it can reach the
    // update
    case EFFECT_DEFEAT_DRAGN:
        effect_dragn_update(effect);
        break;
    }
}

// the effect's light follows part 0
void effect_defeat_shapes_update(Effect *effect)
{
    short meshes[4] = {8, 9, 10, 14};
    short life = effect->life;
    short drift_start = 15;
    short drift_end = (short)(life * 0.25F);
    short shapes_end = (short)(life * 0.2F);
    short pairs_end = shapes_end;
    if (effect->unit->kind != CHAR_TITAN) {
        if (life >= 200) {
            shapes_end = (short)(life * 0.75F);
            pairs_end = shapes_end;
        }
    } else {
        drift_end = (short)(life * 0.8F);
        shapes_end = (short)(life * 0.6F);
        pairs_end = shapes_end;
    }
    unsigned short kind = effect->unit->kind;
    if (kind == CHAR_HAMU) {
        shapes_end = 36;
        drift_start = 0;
        drift_end = 16;
        pairs_end = 0;
    } else if (kind == CHAR_MIST || kind == CHAR_MIMIC) {
        shapes_end = 25;
        drift_start = 0;
        drift_end = 16;
        pairs_end = 0;
    } else if (kind == CHAR_SOHEI || kind == CHAR_FISH || kind == CHAR_B_FISH) {
        drift_end += 15;
        shapes_end += 28;
        pairs_end += 24;
    }
    for (int i = 0; i < 4; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        // @bug memory: a missing mesh node leaves node null. this reads
        // animations without checking
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
    }
    if (effect->age > drift_start && effect->age < drift_end &&
        effect->age % 6 == 0) {
        kind = effect->unit->kind;
        if (kind != CHAR_HAMU && kind != CHAR_MIST && kind != CHAR_MIMIC) {
            effect_defeat_emit_point_drift(effect->model, effect->unit);
        }
    }
    if (effect->age < shapes_end && effect->age % 3 == 0) {
        effect_defeat_emit_shapes(effect->unit, effect->model);
    }
    if (effect->age < pairs_end && effect->age % 4 == 0) {
        Unit *unit = effect->unit;
        int parts = model_file_info(unit->model->file)->part_count;
        if (parts > 20) {
            parts = 20;
        }
        effect_defeat_emit_shape_pair(unit, effect->model, 0xd,
                                      effect->age % parts + 32);
    }
    // nothing reads these, here or in the updates below
    effect->vectors[0].w += 0.5F;
    effect->vectors[1].w += 0.5F;
    effect->vectors[2].w += 0.1F;
    matrix_stack_push();
    matrix_load_at(effect->unit->matrices, effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector point;
    point.x = matrix_current.m[12];
    point.y = matrix_current.m[13];
    point.z = matrix_current.m[14];
    matrix_stack_pop();
    float fade = 1.0F - (float)effect->age / (float)effect->life;
    PointLight light;
    light.color[0] = fade;
    light.color[1] = fade * 2.0F;
    light.color[2] = fade * 5.0F;
    light.position[0] = point.x;
    light.position[1] = point.y;
    light.position[2] = point.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 0;
    effect_light_set(effect->light, &light);
}

// in two scenes the effect lasts 320 steps, whatever its life, and its
// particles don't fade near the camera
#define EFFECT_DEFEAT_LONG_SCENE (scene_current == 10 || scene_current == 100)

void effect_defeat_mesh_runs_update(Effect *effect)
{
    Particle particle;
    Vector spread;
    float fall = -0.003F;
    unsigned short particles = 2;
    unsigned short sparks = 2;
    int mesh_steps = 2;
    effect->vectors[0].w += 0.5F;
    effect->vectors[2].w += 0.1F;
    int end;
    if (effect->life >= 160) {
        end = effect->life - 40;
    } else {
        end = effect->life * 3 / 4 + 1;
    }
    if (scene_is_playing() && EFFECT_DEFEAT_LONG_SCENE) {
        effect->life = 320;
        end = 280;
    }
    if (effect->age % 4 != 0) {
        return;
    }
    float scale = random_fraction() * 0.7F + 1.7F;
    if (effect->unit->kind == CHAR_GUURU) {
        int age = effect->age;
        end -= 20;
        if (age < end * 40 / 100) {
            if (age % 20 > 10) {
                return;
            }
            particles = 1;
            mesh_steps = 2;
        } else if (age < end * 72 / 100) {
            if (age % 20 > 8) {
                return;
            }
        } else if (age < end * 84 / 100) {
            mesh_steps = 2;
            scale *= 1.05F;
        } else if (age < end * 90 / 100) {
            particles = 4;
            mesh_steps = 2;
            scale *= 1.15F;
        } else {
            float left = (end - age) / (end * 0.1F);
            fall = (3.5F - left) * -0.011F;
            scale = (left * 0.2F + 0.95F) * scale;
        }
    } else if (effect->unit->kind == CHAR_HAIKI) {
        int age = effect->age;
        fall = -0.0012F;
        if (age < end * 50 / 100) {
            if (age % 10 > 5) {
                return;
            }
            particles = 1;
            mesh_steps = 2;
        } else if (age < end * 70 / 100) {
            if (age % 10 > 5) {
                return;
            }
            particles = 3;
            mesh_steps = (rand() & 1) + 2;
            scale *= 1.15F;
        } else {
            float left = (end - age) / (end * 0.3F);
            mesh_steps = 2;
            scale = (left * 0.35F + 0.7F) * scale;
        }
    } else {
        end -= 12;
        if (effect->unit->kind == CHAR_DINO) {
            particles = 5;
            scale *= 1.8F;
        } else {
            if (scene_is_playing() && EFFECT_DEFEAT_LONG_SCENE) {
                mesh_steps = (rand() & 1) + 2;
                scale *= 1.5F;
            } else if (end < 40) {
                particles = 4;
                scale *= 1.5F;
            } else {
                int age = effect->age;
                if (age < end * 40 / 100) {
                    if (age % 20 > 8) {
                        return;
                    }
                    particles = 1;
                    scale *= 1.25F;
                } else if (age < end * 62 / 100) {
                    if (age % 20 > 10) {
                        return;
                    }
                    scale *= 1.25F;
                    sparks = 0;
                } else if (age < end * 75 / 100) {
                    scale *= 1.4F;
                    sparks = 0;
                } else if (age < end * 88 / 100) {
                    scale *= 1.6F;
                    sparks = 0;
                } else {
                    float left = (end - age) / (end * 0.12F);
                    fall = (3.5F - left) * -0.012F;
                    scale = (left * 0.5F + 1.1F) * scale;
                    sparks = 0;
                }
            }
            if (effect->unit->stage == STG_CAVE_02) {
                scale *= 0.8F;
                particles = 2;
                sparks = 0;
            } else {
                scale *= 1.5F;
            }
        }
    }
    int parts;
    if (effect->age < end) {
        short meshes[4] = {0x4d, 0x17, 0x29, 0x3b};
        particle_reset(&particle);
        particle.model = effect->model;
        particle.life = 32;
        // @hack redundant: color, sets_states and fades_near stored as
        // particle_reset left them
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = EFFECT_DEFEAT;
        particle.variant = EFFECT_DEFEAT_MESH_RUNS;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.fades_near = 1;
        particle.alpha = 0.0F;
        particle.unit = effect->unit;
        particle.mesh_steps = 2;
        particle.fall = fall;
        if (scene_is_playing() && EFFECT_DEFEAT_LONG_SCENE) {
            particle.fades_near = 0;
        }
        particle.size.x = scale;
        particle.size.y = scale;
        particle.size.z = scale;
        particle.size.w = 0.0F;
        spread.x = 1.0F;
        spread.y = 1.0F;
        spread.z = 1.0F;
        spread.w = 1.0F;
        parts = model_file_info(effect->unit->model->file)->part_count;
        for (int i = 0; i < particles; i++) {
            int run;
            if (effect->age > end * 2 / 3) {
                run = (rand() & 1) + 1;
            } else {
                run = rand() % 3;
            }
            particle.mesh_run = run;
            particle.mesh = meshes[run];
            if (run) {
                // @bug logic: later run 0 particles in this step inherit
                // mesh_steps and life. the first run 0 particle would normally
                // spend two steps per mesh and live for 32
                particle.mesh_steps = mesh_steps;
                particle.life = mesh_steps * EFFECT_MESH_RUN_MESHES;
            }
            particle.from_part = rand() % parts;
            particle.stays_on_part = 0;
            // @hack redundant: here and for the sparks, the position is zeroed
            // and the offsets are added to it rather than stored directly
            particle.position.x = particle.position.y = particle.position.z =
                0.0F;
            particle.position.x += random_fraction() * 0.2F - 0.1F;
            particle.position.y += random_fraction() * 0.2F - 0.1F;
            particle.position.z += random_fraction() * 0.2F - 0.1F;
            particle.velocity_scale = particle.position;
            matrix_stack_push();
            matrix_load_at(particle.unit->matrices, particle.unit->position);
            matrix_product(&matrix_current,
                           &particle.unit->matrices[UNIT_OWN_MATRICES +
                                                    particle.from_part],
                           &matrix_current);
            matrix_transform_point(&matrix_current, &particle.position.x,
                                   &particle.velocity_scale.x);
            matrix_stack_pop();
            if (effect->unit->stage == STG_CAVE_02) {
                particle.angles.z = (random_fraction() - 0.5F) * TURN_RADIANS;
                particle.spin.z =
                    (random_fraction() - 0.5F) * (TURN_RADIANS / 120);
            } else {
                particle.angles.z = 0.0F;
                particle.spin.z = 0.0F;
            }
            float speed = random_fraction() * 0.01F;
            // @hack type: here and for the sparks, the tilt's sine and cosine
            // are taken in double rather than float
            int tilt = angle_from_degrees_by_reciprocal(
                random_fraction() * (TURN_DEGREES / 2) - (TURN_DEGREES / 4));
            float degrees = random_fraction() * TURN_DEGREES;
            int turn = angle_from_degrees_by_reciprocal(degrees);
            particle.velocity.w =
                FLOAT_UNROUNDED(cos((double)angle_radians(tilt))) * speed;
            particle.velocity.y =
                FLOAT_UNROUNDED(sin((double)angle_radians(tilt))) * speed;
            particle.velocity.x =
                cos(angle_radians(turn)) * particle.velocity.w;
            particle.velocity.z =
                sin(angle_radians(turn)) * particle.velocity.w;
            particle_emit(meshes_08_particles, &particle, &spread.x);
            // a companion from run 4 counts against the same particle budget
            if (particle.mesh_run) {
                particle.mesh_run = 4;
                particle.angles.z = (random_fraction() - 0.5F) * TURN_RADIANS;
                particle.spin.z =
                    (random_fraction() - 0.5F) * (TURN_RADIANS / 100);
                particle.mesh = 5;
                particle_emit(meshes_08_particles, &particle, &spread.x);
                i++;
            }
        }
    }
    // @hack redundant: the end tested again, which the if above has tested
    if (effect->age >= end) {
        return;
    }
    if (!(EFFECT_LOAD_LIMIT > mesh_draw_count_before * (1.0F / MESH_DRAWS))) {
        return;
    }
    if (!(EFFECT_LOAD_LIMIT > part_draw_count_before * (1.0F / PART_DRAWS))) {
        return;
    }
    particle_reset(&particle);
    particle.life = 50;
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.kind = EFFECT_DEFEAT;
    particle.variant = EFFECT_DEFEAT_MESH_RUNS;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.fades_near = 0;
    particle.alpha = 1.0F;
    particle.unit = effect->unit;
    particle.fall = 0.24F;
    particle.from_part = rand() % parts;
    particle.stays_on_part = 0;
    spread.x = 1.0F;
    spread.y = 1.0F;
    spread.z = 1.0F;
    spread.w = 1.0F;
    for (int i = 0; i < sparks; i++) {
        particle.mesh = rand() % 6 + 0x5d;
        // @bug logic: the first spark computes least before the scale cap of
        // 1.8. its minimum size can reach three times the second spark's
        // minimum
        float least = scale * 0.3F;
        if (scale > 1.8F) {
            scale = 1.8F;
        } else if (scale < 0.8F) {
            scale = 0.8F;
        }
        float size = random_fraction() * 0.5F + least;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 0.0F;
        particle.position.x = particle.position.y = particle.position.z = 0.0F;
        particle.position.x += random_fraction() * 0.2F - 0.1F;
        particle.position.y += random_fraction() * 0.2F - 0.1F;
        particle.position.z += random_fraction() * 0.2F - 0.1F;
        particle.velocity_scale = particle.position;
        matrix_stack_push();
        matrix_load_at(particle.unit->matrices, particle.unit->position);
        matrix_product(
            &matrix_current,
            &particle.unit->matrices[UNIT_OWN_MATRICES + particle.from_part],
            &matrix_current);
        matrix_transform_point(&matrix_current, &particle.position.x,
                               &particle.velocity_scale.x);
        matrix_pop(1);
        float turn_y = RANDOM_FRACTION();
        float turn_x = RANDOM_FRACTION();
        vector_set(&particle.angles, (turn_x - 0.5F) * TURN_RADIANS,
                   (turn_y - 0.5F) * TURN_RADIANS,
                   (RANDOM_FRACTION() - 0.5F) * TURN_RADIANS, 0.0F);
        float spin_y = RANDOM_FRACTION();
        float spin_x = RANDOM_FRACTION();
        vector_set(&particle.spin, (spin_x - 0.5F) * (TURN_RADIANS / 100),
                   (spin_y - 0.5F) * (TURN_RADIANS / 100),
                   (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 100), 0.0F);
        float speed = (random_fraction() + 1.0F) * (scale * 0.015F);
        int tilt = angle_from_degrees_by_reciprocal(
            random_fraction() * (TURN_DEGREES / 2) - (TURN_DEGREES / 4));
        float degrees = random_fraction() * TURN_DEGREES;
        int turn = angle_from_degrees_by_reciprocal(degrees);
        particle.velocity.w =
            FLOAT_UNROUNDED(cos((double)angle_radians(tilt))) * speed;
        particle.velocity.y =
            FLOAT_UNROUNDED(sin((double)angle_radians(tilt))) * speed;
        particle.velocity.x = cos(angle_radians(turn)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(turn)) * particle.velocity.w;
        particle_emit(fade_from_one_particles, &particle, &spread.x);
    }
}

void effect_defeat_bursts_update(Effect *effect)
{
    effect->vectors[0].w += 0.5F;
    effect->vectors[2].w += 0.1F;
    // @hack spelling: each case writes out the burst. a switch could pick the
    // radius and leave one burst after it
    switch (effect->unit->kind) {
    case CHAR_UFO:
        if (effect->age % 4 == 0) {
            Vector offset;
            Vector position;
            vector_random_sphere(&offset, 0.5F);
            vector_add(&position, &effect->position, &offset);
            effect_start_at(EFFECT_WRECK_BURST, &position.x, 0, effect->unit,
                            0);
        }
        break;
    case CHAR_TRU_K:
        if (effect->age % 4 == 0) {
            Vector offset;
            Vector position;
            vector_random_sphere(&offset, 0.4F);
            vector_add(&position, &effect->position, &offset);
            effect_start_at(EFFECT_WRECK_BURST, &position.x, 0, effect->unit,
                            0);
        }
        break;
    }
}

#define EFFECT_DEFEAT_PUFFS_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_GENIN, 0x12)

// the light follows part 0. play the final emission sound only if the camera
// can see a sphere above the unit
void effect_defeat_puffs_update(Effect *effect)
{
    Vector spread;
    Particle particle;
    effect->vectors[2].w += 0.1F;
    matrix_stack_push();
    matrix_load_at(effect->unit->matrices, effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    float x = matrix_current.m[12];
    float y = matrix_current.m[13];
    float z = matrix_current.m[14];
    matrix_pop(1);
    float fade = 1.0F - (float)effect->age / (float)effect->life;
    PointLight light;
    light.color[0] = fade * 2.0F;
    light.color[1] = fade * 3.0F;
    light.color[2] = fade * 4.0F;
    light.position[0] = x;
    light.position[1] = y;
    light.position[2] = z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 0;
    effect_light_set(effect->light, &light);
    if (effect->age > effect_defeat_puffs_last_age) {
        return;
    }
    if (effect->age == effect_defeat_puffs_last_age) {
        Vector sphere;
        vector_copy3(&sphere, &effect->unit->positions[0]);
        sphere.w = 0.5F;
        sphere.y += 1.0F;
        if (camera_sphere_visible(&sphere) == 1) {
            effect_sound(EFFECT_DEFEAT, EFFECT_DEFEAT_PUFFS_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
    }
    particle_reset(&particle);
    particle.trail_count = 0;
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.kind = EFFECT_DEFEAT;
    particle.variant = EFFECT_DEFEAT_PUFFS;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.unit = effect->unit;
    particle.fall = effect_defeat_puffs_fall;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    spread.w = 0.0F;
    for (int i = 0; i < effect_defeat_puffs_count; i++) {
        float radius =
            effect_defeat_puffs_ring_spread * (rand() / (RAND_MAX + 1.0F)) +
            effect_defeat_puffs_ring_radius;
        float angle = (rand() / (RAND_MAX + 1.0F)) * TURN_RADIANS;
        particle.position.y = effect->position.y + effect_defeat_puffs_lift;
        particle.position.x = sin(angle) * radius + effect->position.x;
        particle.position.z = cos(angle) * radius + effect->position.z;
        radius = effect_defeat_puffs_speed_out * (rand() / (RAND_MAX + 1.0F));
        angle = (rand() / (RAND_MAX + 1.0F)) * TURN_RADIANS;
        // @hack spelling: the products here and for z are already floats
        // before the casts
        particle.velocity.x = (float)(sin(angle) * radius);
        particle.velocity.y =
            effect_defeat_puffs_rise_spread * (rand() / (RAND_MAX + 1.0F)) +
            effect_defeat_puffs_rise_least;
        particle.velocity.z = (float)(cos(angle) * radius);
        particle.life = rand() % effect_defeat_puffs_life_spread +
                        effect_defeat_puffs_life_least;
        float scale = effect_defeat_puffs_velocity_scale_most -
                      effect_defeat_puffs_velocity_scale_spread *
                          (rand() / (RAND_MAX + 1.0F));
        particle.velocity_scale.x = scale;
        particle.velocity_scale.y = scale;
        particle.velocity_scale.z = scale;
        particle.velocity_scale.w = 0.0F;
        float size =
            effect_defeat_puffs_size_spread * (rand() / (RAND_MAX + 1.0F)) +
            effect_defeat_puffs_size_least;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = size;
        particle.angles.z = (rand() / (RAND_MAX + 1.0F)) * TURN_RADIANS;
        particle.mesh = rand() % 4 + 0x19;
        particle.spin.z =
            ((rand() / (RAND_MAX + 1.0F)) - 0.5F) * (TURN_RADIANS / 100);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

// emit particles from unit parts and increasingly frequent pairs of shapes. for
// CHAR_S_ARM with life at least 230, pause these emissions at ages 18 through
// 159 and start a part spurt every six steps. from age 165 emit a pair every
// two steps
void effect_defeat_spatter_update(Effect *effect)
{
    Particle particle;
    Vector spread;
    float size_least = 1.5F;
    float size_spread = 0.6F;
    float fall = 0.001F;
    float radius = 0.2F;
    int count = 1;
    effect->vectors[0].w += 0.5F;
    effect->vectors[2].w += 0.1F;
    short end = effect->life;
    if (effect->life >= 120) {
        end = 120;
    }
    Unit *unit = effect->unit;
    short pairs_end = end - 48;
    short pairs_start = 20;
    if (unit->kind == CHAR_S_ARM && effect->life >= 230) {
        unsigned short age = effect->age;
        if (age < 18) {
            size_least = 1.8F;
            size_spread = 0.9F;
            fall = -0.1F;
            effect->defeat_words.pair_interval = 2;
        } else if (age < 160) {
            short variant = 0;
            if (age % 6 == 0) {
                effect_request(EFFECT_PART_SPURT, unit, &variant, 1);
            }
            return;
        } else {
            size_least = 1.6F;
            size_spread = 0.8F;
            fall = -0.15F;
        }
        count = 2;
        radius = 0.4F;
        end = 280;
        pairs_start = 165;
        pairs_end = 237;
    }
    if (effect->age >= pairs_start && effect->age < pairs_end &&
        effect->age - pairs_start == effect->defeat_words.next_pair_step) {
        effect_defeat_emit_shape_pair(unit, effect->model, 0x21, 48);
        effect->defeat_words.next_pair_step =
            effect->defeat_words.pair_interval - pairs_start + effect->age;
        if (effect->defeat_words.pair_interval > 3) {
            effect->defeat_words.pair_interval--;
        }
    }
    matrix_stack_push();
    matrix_load_at(effect->unit->matrices, effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector point;
    point.x = matrix_current.m[12];
    point.y = matrix_current.m[13];
    point.z = matrix_current.m[14];
    matrix_pop(1);
    float fade = 1.0F - (float)effect->age / (float)effect->life;
    PointLight light;
    light.color[0] = fade * 5.0F;
    light.color[1] = fade * 2.0F;
    light.color[2] = fade;
    light.position[0] = point.x;
    light.position[1] = point.y;
    light.position[2] = point.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 0;
    effect_light_set(effect->light, &light);
    if (effect->age >= end - 25) {
        return;
    }
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(effect->unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    particle_reset(&particle);
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->unit;
    particle.kind = EFFECT_DEFEAT;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.mesh = 0x14;
    particle.life = 25;
    particle.trail_count = 5;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.fall = fall;
    particle.collides = 1;
    float size = random_fraction() * size_spread + size_least;
    particle.size.x = size;
    particle.size.y = size;
    particle.size.z = size;
    particle.size.w = 0.0F;
    spread.x = 1.0F;
    spread.y = 1.0F;
    spread.z = 1.0F;
    spread.w = 1.0F;
    int parts = model_file_info(effect->unit->model->file)->part_count;
    for (int i = 0; i < count; i++) {
        Vector drift;
        particle.pinned_part = (float)(rand() % parts);
        vector_random_sphere(&drift, radius);
        // @bug logic: this sets the drift's length, so the radius chosen above
        // for a CHAR_S_ARM changes nothing
        vector_set_length(&drift, &drift, 0.01F);
        particle.velocity.x = drift.x;
        particle.velocity.y = drift.y;
        particle.velocity.z = drift.z;
        // @hack redundant: the position is zeroed and the offsets are added to
        // it rather than stored directly
        particle.position.x = particle.position.y = particle.position.z = 0.0F;
        particle.position.x += random_fraction() * 0.2F - 0.1F;
        particle.position.y += random_fraction() * 0.2F - 0.1F;
        particle.position.z += random_fraction() * 0.2F - 0.1F;
        particle.velocity_scale = particle.position;
        matrix_stack_push();
        matrix_load_at(particle.unit->matrices, particle.unit->position);
        matrix_product(
            &matrix_current,
            &particle.unit->matrices[UNIT_OWN_MATRICES +
                                     float_to_int(particle.pinned_part)],
            &matrix_current);
        matrix_transform_point(&matrix_current, &particle.position.x,
                               &particle.velocity_scale.x);
        matrix_stack_pop();
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle_emit(list, &particle, &spread.x);
    }
}

void effect_defeat_flakes_update(Effect *effect)
{
    if (effect->age < effect->life - 36) {
        effect_flakes_throw(effect);
    }
}

// on a CHAR_YOKU the game runs at 30 frames a second for most of the effect. on
// six other kinds the effect throws nothing on odd frames, or while either load
// is at the limit or above
void effect_defeat_growing_shapes_update(Effect *effect)
{
    unsigned short kind = effect->unit->kind;
    if (kind == CHAR_YOKU) {
        short meshes[19] = {0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e,
                            0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85,
                            0x86, 0x87, 0x88, 0x89, 0x8a};
        if (effect->age == 5) {
            frame_rate_request_30();
        } else if (effect->age == effect->life - 130) {
            frame_rate_request_60();
        }
        if (effect->age == 240) {
            particle_lists_remove_unit(effect->unit);
        }
        for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: a missing mesh node leaves node null. this reads
            // animations without checking
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        int age = effect->age;
        if (age >= 155 && age <= 180 && age % 5 == 0) {
            effect_defeat_emit_half_ring(effect->unit);
        }
        age = effect->age;
        if (age >= 10 && age <= 220) {
            if (age % 2 == 0) {
                effect_defeat_emit_shapes_growing(effect->unit, effect->model,
                                                  60);
            }
            effect_defeat_emit_shapes_growing(effect->unit, effect->model, 60);
        } else if (age >= 260 && age <= 320 && age % 4 == 0) {
            effect_defeat_emit_shapes_growing(effect->unit, effect->model, 120);
        }
        return;
    }
    if (kind == CHAR_WHIP || kind == CHAR_DAINA || kind == CHAR_MARUB ||
        kind == CHAR_DOKU || kind == CHAR_ARUB || kind == CHAR_ARUMA) {
        if (effect->age < effect->life - 58 &&
            effect_defeat_growing_shapes_load_limit > system_state.cpu_load &&
            effect_defeat_growing_shapes_load_limit > system_state.gpu_load &&
            !(system_state.frame_count & 1)) {
            effect_defeat_emit_shapes_growing(effect->unit, effect->model, 60);
        }
    } else if (effect->age < effect->life - 58) {
        effect_defeat_emit_shapes_growing(effect->unit, effect->model, 60);
    }
}
