// the starts of EFFECT_KL_TWIST, EFFECT_HIT_DEBRIS, EFFECT_KASEK_DEBRIS,
// EFFECT_BOMB_BURST, EFFECT_WRECK_BURST, EFFECT_POINT_LIGHT and
// EFFECT_FOG_FLASH

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/query.h"
#include "effect/effect.h"
#include "effect/start.h"
#ifdef NGB_ARM64
#include "effect/turn_order.h"
#endif
#include "file/loaded.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/fog.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/start/ce_to_a5/values.inc"

#define EFFECT_FOG_FLASHES 1
FogFlash effect_fog_flashes[EFFECT_FOG_FLASHES] = {
#include "effect/start/ce_to_a5/effect_fog_flashes.inc"
};

short unread_422f5c[4] = {
#include "effect/start/ce_to_a5/unread_422f5c.inc"
};
float unread_422f64 = UNREAD_FLOAT_INITIAL;

// the effect moves to the first rider and draws its model. without one it
// stays on unit, and draws unit's
void effect_kl_twist_start(Effect *effect, Unit *unit, const short *variant)
{
    short variant_value = *variant;
    effect->variant = variant_value;
    // @hack redundant: this kind ignores at_end
    effect->at_end = (unsigned char)variant_value;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = 170;
    short i;
    Unit *rider;
    for (i = 0, rider = units; i < UNITS; i++, rider++) {
        if (rider->family == UNIT_CHARACTER &&
            (rider->kind == CHAR_RIDER || rider->kind == CHAR_S_RID)) {
            effect->unit = rider;
            break;
        }
    }
    effect->model = effect->unit->model;
    effect->other = unit;
    vector_set(&effect->kl_twist.orbit, 0.2F, 0.0F, 0.0F, 0.0F);
    floats3_copy(&effect->position.x, effect->other->position);
    vector_set(&effect->kl_twist.facing_scale, 2.0F, 0.0F, 2.0F, 0.0F);
    vector_set(&effect->kl_twist.full_scale, 2.0F, 2.0F, 2.0F, 0.0F);
    vector_set(&effect->kl_twist.upright_scale, 1.5F, 0.0F, 1.5F, 0.0F);
    effect->kl_twist.turn = random_fraction() * TURN_RADIANS;
    effect->kl_twist.turn_step =
        (random_fraction() * 0.8F + 0.2F) * -(TURN_RADIANS / 160);
    // @hack redundant: turning_scale cleared, as effect_reset left it
    vector_set(&effect->kl_twist.turning_scale, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&effect->kl_twist.spin_scale, 1.5F, 2.0F, 1.5F, 0.0F);
    // @hack redundant: the spins and their steps cleared before each is set
    floats4_set(&effect->kl_twist.first_spin, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->kl_twist.first_spin = random_fraction() * TURN_RADIANS;
    effect->kl_twist.first_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    effect->kl_twist.second_spin = random_fraction() * TURN_RADIANS;
    effect->kl_twist.second_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    // @bug logic: ITEM_KL_TWIST is an item. only characters supply a rest
    // normal, so it stays zero here. the light stays at the effect position and
    // the upright meshes shrink almost to zero
    unit_ground_normals_get(0, &effect->kl_twist.rest_normal.x,
                            effect->other - units);
    Vector at;
    vector_copy3(&at, &effect->position);
    Vector along_normal;
    vector_set_length(&along_normal, &effect->kl_twist.rest_normal, 0.5F);
    vector_add(&at, &along_normal, &at);
    vector_set(&effect->color, 1.0F, 1.0F, 1.5F, 1.0F);
    PointLight light = {
        {1.0F, 1.0F, 1.5F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 5.0F, 1, 1};
    // @hack redundant: this kind ignores size
    effect->size = 5.0F;
    effect->light = effect_light_take(&light, 600);
}

void effect_hit_debris_start(Effect *effect, Unit *unit,
                             const EffectHitDebrisStart *at)
{
    float speed;
    int tilt;
    float degrees;
    int heading;
    // @hack redundant: life set to 2, which a non-null at replaces with 60
    effect->life = 2;
    effect->animates = 0;
    if (!at) {
        return;
    }
    effect->bound = 0;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->life = 60;
    vector_copy3(&effect->position, &at->position);
    vector_copy3(&effect->hit_debris.direction, &at->direction);
    // @hack redundant: base, which nothing reads
    __declspec(align(16)) Matrix base;
    matrix_copy_inline(&base, &matrix_base);
    // @hack redundant: space, whose angles nothing reads
    Vector work;
    vector_set(&work, 0.0F, 1.0F, 0.0F, 1.0F);
    Vector side;
    vector_cross_inline(&side, &work, &effect->hit_debris.direction);
    vector_cross_inline(&work, &effect->hit_debris.direction, &side);
    vector_normalize(&side, &side);
    vector_normalize(&work, &work);
    Vector forward;
    vector_normalize(&forward, &effect->hit_debris.direction);
    Matrix space;
    space.m[MATRIX_ROW_X] = side.x;
    space.m[MATRIX_ROW_X + 1] = side.y;
    space.m[MATRIX_ROW_X + 2] = side.z;
    space.m[MATRIX_ROW_Y] = work.x;
    space.m[MATRIX_ROW_Y + 1] = work.y;
    space.m[MATRIX_ROW_Y + 2] = work.z;
    space.m[MATRIX_ROW_Z] = forward.x;
    space.m[MATRIX_ROW_Z + 1] = forward.y;
    space.m[MATRIX_ROW_Z + 2] = forward.z;
    matrix_angle_radians_xyz(&effect->hit_debris.direction_angles.x, &space);
    vector_set(&effect->hit_debris.still_mesh_scale, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&effect->hit_debris.growing_mesh_scale, 0.5F, 0.5F, 0.5F, 1.0F);

    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    // @hack redundant: each burst overwrites velocity. color and bounce match
    // the defaults. later resets also preserve kind, model and meshes. the
    // resets before bursts two and four preserve fall too
    vector_copy3(&particle.velocity, &effect->hit_debris.direction);
    particle.kind = EFFECT_HIT_DEBRIS;
    particle.life = 60;
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.2F;
    particle.bounce = 0.0F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x88;
    vector_set(&work, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < 2; i++) {
        turn_set(&particle.angles, (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS);
        turn_set(&particle.spin,
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100));
        speed = rand() / (RAND_MAX + 1.0F);
        speed *= 0.05F;
        tilt = angle_from_degrees_by_reciprocal(
            random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
        degrees = random_fraction() * TURN_DEGREES;
        heading = angle_from_degrees_by_reciprocal(degrees);
        // velocity.w holds the horizontal speed
        particle.velocity.w = cos(angle_radians(tilt)) * speed;
        particle.velocity.y = sin(angle_radians(tilt)) * speed;
        particle.velocity.x = cos(angle_radians(heading)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(heading)) * particle.velocity.w;
        particle.size.x = particle.size.y = particle.size.z =
            random_fraction() * 0.4F + 0.2F;
        particle_emit(meshes_08_particles, &particle, &work.x);
    }

    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    vector_copy3(&particle.velocity, &effect->hit_debris.direction);
    particle.kind = EFFECT_HIT_DEBRIS;
    particle.life = 60;
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.2F;
    particle.bounce = 0.0F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x86;
    // @hack redundant: the spread cleared, as the first burst left it
    vector_set(&work, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < 4; i++) {
        turn_set(&particle.angles, (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS);
        turn_set(&particle.spin,
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100));
        speed = rand() / (RAND_MAX + 1.0F);
        speed *= 0.1F;
        tilt = angle_from_degrees_by_reciprocal(
            random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
        degrees = random_fraction() * TURN_DEGREES;
        heading = angle_from_degrees_by_reciprocal(degrees);
        particle.velocity.w = cos(angle_radians(tilt)) * speed;
        particle.velocity.y = sin(angle_radians(tilt)) * speed;
        particle.velocity.x = cos(angle_radians(heading)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(heading)) * particle.velocity.w;
        particle.size.x = particle.size.y = particle.size.z =
            random_fraction() * 0.4F + 0.2F;
        particle_emit(meshes_08_particles, &particle, &work.x);
    }
    // the third burst throws the second's particle along the direction
    vector_set_length(&particle.velocity, &effect->hit_debris.direction, 0.08F);
    vector_set_length(&work, &effect->hit_debris.direction, 0.5F);
    for (int i = 0; i < 4; i++) {
        turn_set(&particle.angles, (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS);
        turn_set(&particle.spin,
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100));
        particle.size.x = particle.size.y = particle.size.z =
            random_fraction() * 0.4F + 0.2F;
        particle_emit(meshes_08_particles, &particle, &work.x);
    }

    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    vector_copy3(&particle.velocity, &effect->hit_debris.direction);
    particle.kind = EFFECT_HIT_DEBRIS;
    particle.life = 60;
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.2F;
    particle.bounce = 0.0F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x89;
    vector_set(&work, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < 2; i++) {
        turn_set(&particle.angles, (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS,
                 (random_fraction() - 0.5F) * TURN_RADIANS);
        turn_set(&particle.spin,
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100));
        speed = rand() / (RAND_MAX + 1.0F);
        speed *= 0.1F;
        tilt = angle_from_degrees_by_reciprocal(
            random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
        degrees = random_fraction() * TURN_DEGREES;
        heading = angle_from_degrees_by_reciprocal(degrees);
        particle.velocity.w = cos(angle_radians(tilt)) * speed;
        particle.velocity.y = sin(angle_radians(tilt)) * speed;
        particle.velocity.x = cos(angle_radians(heading)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(heading)) * particle.velocity.w;
        particle.size.x = particle.size.y = particle.size.z =
            (random_fraction() + 1.0F) * 0.1F;
        particle_emit(meshes_08_particles, &particle, &work.x);
    }

    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    vector_copy3(&particle.velocity, &effect->hit_debris.direction);
    particle.kind = EFFECT_HIT_DEBRIS;
    particle.life = 80;
    particle.color = OPAQUE_WHITE;
    particle.fall = -0.001F;
    particle.bounce = 0.0F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x87;
    particle.faces_camera = 1;
    // @hack redundant: the spread cleared, as the fourth burst left it
    vector_set(&work, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < 2; i++) {
        turn_set(&particle.angles, (random_fraction() - 0.5F) * TURN_RADIANS,
                 0.0F, 0.0F);
        turn_set(&particle.spin,
                 (random_fraction() - 0.5F) * (TURN_RADIANS / 100), 0.0F, 0.0F);
        speed = rand() / (RAND_MAX + 1.0F);
        speed *= 0.01F;
        tilt = angle_from_degrees_by_reciprocal(
            random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
        degrees = random_fraction() * TURN_DEGREES;
        heading = angle_from_degrees_by_reciprocal(degrees);
        particle.velocity.w = cos(angle_radians(tilt)) * speed;
        particle.velocity.y = sin(angle_radians(tilt)) * speed;
        particle.velocity.x = cos(angle_radians(heading)) * particle.velocity.w;
        particle.velocity.z = sin(angle_radians(heading)) * particle.velocity.w;
        float size;
        if (unit->kind == CHAR_KASEK || unit->kind == CHAR_KAS_F) {
            size = (random_fraction() + 1.0F) * 0.6F;
        } else {
            size = (random_fraction() + 1.0F) * 0.2F;
        }
        particle.size.x = particle.size.y = particle.size.z = size;
        particle_emit(meshes_08_particles, &particle, &work.x);
    }
}

void effect_kasek_debris_start(Effect *effect)
{
    effect->bound = 0;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->animates = 0;
    effect->life = 2;
    effect->variant = EFFECT_KASEK_DEBRIS_NO_UNIT;
    effect->kasek_debris.kas_f_index = 0.1F;
    // @hack redundant: the update replaces both throwers' part indices before
    // emission
    effect->kasek_debris.throwers[0].part = 0.1F;
    effect->kasek_debris.throwers[0].wait_steps = 110.1F;
    effect->kasek_debris.throwers[0].throw_steps = 30.1F;
    effect->kasek_debris.throwers[1].part = 0.1F;
    effect->kasek_debris.throwers[1].wait_steps = 30.1F;
    effect->kasek_debris.throwers[1].throw_steps = 80.1F;
}

#define EFFECT_BOMB_BURST_RUMBLE_KIND 0x2f
#define EFFECT_BOMB_BURST_RUMBLE_PRIORITY 6

#define EFFECT_BOMB_BURST_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ARW00, 3)

void effect_bomb_burst_start(Effect *effect, Unit *unit)
{
    if (unit->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    if (unit->kind != ITEM_EX_SYURI && unit->kind != ITEM_EX_SYU2 &&
        unit->kind != ITEM_E_EX_SYU && unit->kind != ITEM_BOMB) {
        effect_release(effect);
        return;
    }
    if (!unit->model) {
        effect_release(effect);
        return;
    }
    effect->unit = unit;
    effect->model = unit->model;
    effect->bound = 1;
    effect->animates = 0;
    // @hack redundant: at_end is unused while animation is off
    effect->at_end = EFFECT_LOOP_AT_END;
    effect->bomb_burst_words.copy_count = 3;
    effect->bomb_burst_words.copy_interval = 5;
    effect->life = 45;
    effect->bomb_burst_words.falling_end_age = 12;
    effect->bomb_burst_words.rising_after_age = 12;
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, unit->position);
    vector_set_length(&toward, &toward, 0.3F);
    vector_add(&effect->position, &effect->unit->positions[0], &toward);
    for (int i = 0; i < effect->bomb_burst_words.copy_count; i++) {
        vector_copy3(&effect->bomb_burst.copies[i], &effect->position);
        effect->bomb_burst.copies[i].x += random_fraction() - 0.5F;
        effect->bomb_burst.copies[i].y += random_fraction() - 0.5F;
        effect->bomb_burst.copies[i].z += random_fraction() - 0.5F;
        effect->bomb_burst.copies[i].w = random_fraction() * TURN_RADIANS;
        effect->nodes[i] = model_node_add(effect->model, 2);
    }
    effect_sound(EFFECT_DOKU, EFFECT_BOMB_BURST_SOUND,
                 &effect->unit->positions[0], unit - units, 0);
    rumble_request_set(player_pads[0], EFFECT_BOMB_BURST_RUMBLE_KIND,
                       EFFECT_BOMB_BURST_RUMBLE_PRIORITY, unit - units,
                       effect->unit->position);
}

void effect_wreck_burst_start(Effect *effect, Unit *unit, Effect *linked)
{
    if (!unit || unit->family != UNIT_CHARACTER) {
        effect_release(effect);
        return;
    }
    if (!unit->second_model) {
        effect_release(effect);
        return;
    }
    // @hack redundant: this kind ignores start_data
    effect->start_data = linked;
    effect->unit = unit;
    effect->animates = 0;
    effect->life = 40;
    effect->model = unit->second_model;
    effect->wreck_burst_words.flash_steps = 5;
    vector_set(&effect->wreck_burst.flash_scale, 2.0F, 2.0F, 2.0F, 1.0F);
    effect->frame = 0;
    effect->wreck_burst_words.animation_steps = 36;
    effect->wreck_burst_words.next_frame_age = 2;
    vector_set(&effect->wreck_burst.frame_scale, 2.0F, 2.0F, 2.0F, 1.0F);
    effect->wreck_burst_words.throw_start_age = 10;
}

void effect_point_light_start(Effect *effect, Unit *unit,
                              const EffectLightStart *start)
{
    if (!start) {
        return;
    }
    effect->variant = start->preset;
    effect->life = start->steps;
    effect->model = 0;
    effect->animates = 0;
    PointLight light;
    light.group = start->group;
    light.priority = start->priority;
    floats3_copy(light.position, &effect->position.x);
    // @hack spelling: the EFFECT_LIGHT_PRESET_ORANGE case precedes
    // EFFECT_LIGHT_PRESET_SPARK, against numeric order
    switch (effect->variant) {
    case EFFECT_LIGHT_PRESET_YELLOW:
        light.color_vector.x = 1.5F;
        light.color_vector.y = 1.5F;
        light.color_vector.z = 0.75F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.05F;
        light.range = 4.0F;
        effect->light = effect_light_take(&light, start->steps);
        break;
    case EFFECT_LIGHT_PRESET_PALE_YELLOW:
    case EFFECT_LIGHT_PRESET_PALE_BLUE:
        light.color_vector.x = 1.0F;
        light.color_vector.y = 1.0F;
        light.color_vector.z = 1.0F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.4F;
        light.range = 4.0F;
        effect->light = effect_light_take(&light, start->steps);
        break;
    case EFFECT_LIGHT_PRESET_BURST:
        light.color_vector = effect_light_colors[3];
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.3F;
        light.attenuation[2] = 0.5F;
        light.range = 5.0F;
        point_set(&effect->color, light.color_vector.x, light.color_vector.y,
                  light.color_vector.z);
        effect->light = effect_light_take(&light, start->steps);
        break;
    case EFFECT_LIGHT_PRESET_BLUE:
        light.color_vector.x = 1.4117647F;
        light.color_vector.y = 1.882353F;
        light.color_vector.z = 3.0F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.3F;
        light.attenuation[2] = 0.5F;
        light.range = 2.0F;
        effect->unit = unit;
        point_set(&effect->color, light.color_vector.x, light.color_vector.y,
                  light.color_vector.z);
        effect->light = effect_light_take(&light, start->steps);
        break;
    case EFFECT_LIGHT_PRESET_ORANGE:
        light.color_vector.x = 3.0F;
        light.color_vector.y = 1.882353F;
        light.color_vector.z = 1.4705882F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.3F;
        light.attenuation[2] = 0.5F;
        light.range = 2.0F;
        effect->unit = unit;
        point_set(&effect->color, light.color_vector.x, light.color_vector.y,
                  light.color_vector.z);
        effect->light = effect_light_take(&light, start->steps);
        break;
    case EFFECT_LIGHT_PRESET_SPARK:
        light.color_vector = effect_light_colors[4];
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.4F;
        light.range = 4.0F;
        point_set(&effect->color, light.color_vector.x, light.color_vector.y,
                  light.color_vector.z);
        effect->light = effect_light_take(&light, start->steps);
        break;
    default:
        return;
    }
}

void effect_fog_flash_start(Effect *effect, const short *setting)
{
    short index = *setting;
    // @bug memory: a negative setting passes the test. fog_flash_ask then
    // gets data from before effect_fog_flashes
    if (index < EFFECT_FOG_FLASHES) {
        effect->variant = index;
        effect->life = 0;
        effect->model = 0;
        effect->animates = 0;
        fog_flash_ask(&effect_fog_flashes[index]);
    } else {
        effect_release(effect);
    }
}
