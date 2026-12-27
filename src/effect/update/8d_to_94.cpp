// the updates of EFFECT_KASEK_DEBRIS, EFFECT_BOMB_BURST, EFFECT_WRECK_BURST,
// EFFECT_POINT_LIGHT, EFFECT_S_DOK, EFFECT_S_DOK_AURA, EFFECT_DOKU and
// EFFECT_DOKU_AURA

#include <math.h>
#include <stdlib.h>
#include "effect/effect.h"
#include "effect/trail.h"
#ifdef NGB_ARM64
#include "effect/turn_order.h"
#endif
#include "effect/update.h"
#include "file/loaded.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "ui/pulse.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the item's move in which its fire burns. as the item leaves it,
// EFFECT_S_DOK_FIRE ends and EFFECT_DOKU_FIRE starts to fade
#define FIRE_MOVE 12
// a particle lives for the remaining fade plus 0 to 4 steps
#define FIRE_FADE_STEPS 25

void effect_s_dok_fire_update(Effect *effect);
void effect_s_dok_sword_update(Effect *effect);
void effect_s_dok_homing_update(Effect *effect);
void effect_doku_fire_update(Effect *effect);
void effect_doku_burst_update(Effect *effect);
void effect_doku_homing_update(Effect *effect);

// remaining lifetime while CHAR_KASEK exists and the upper limit afterward
#define EFFECT_KASEK_DEBRIS_STAY_STEPS 6
#define EFFECT_KASEK_DEBRIS_END_STEPS 4
#define EFFECT_KASEK_DEBRIS_NO_THROW_MOTION 0x320

// @hack link: __forceinline rather than inline holds both calls in line and
// keeps the code of effects_update in place
static __forceinline void effect_kasek_debris_parts_pick(Effect *effect)
{
    int parts = model_part_count(units[effect->variant].model);
    parts +=
        model_part_count(units[(int)effect->kasek_debris.kas_f_index].model);
    effect->kasek_debris.throwers[0].part = rand() % parts + 0.1F;
    effect->kasek_debris.throwers[1].part = rand() % parts + 0.1F;
}

// variant is the CHAR_KASEK's index in units, or EFFECT_KASEK_DEBRIS_NO_UNIT
void effect_kasek_debris_update(Effect *effect)
{
    if (effect->variant == EFFECT_KASEK_DEBRIS_NO_UNIT) {
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_KASEK) {
                effect->variant = i;
                for (int j = 0; j < UNITS; j++) {
                    if (units[j].family == UNIT_CHARACTER &&
                        units[j].kind == CHAR_KAS_F) {
                        effect->kasek_debris.kas_f_index = j + 0.1F;
                    }
                }
                effect_kasek_debris_parts_pick(effect);
            }
        }
    } else if (units[effect->variant].family != UNIT_CHARACTER ||
               units[effect->variant].kind != CHAR_KASEK) {
        effect->variant = EFFECT_KASEK_DEBRIS_NO_UNIT;
    }
    if (effect->variant == EFFECT_KASEK_DEBRIS_NO_UNIT) {
        if (effect->life > effect->age + EFFECT_KASEK_DEBRIS_END_STEPS) {
            effect->life = effect->age + EFFECT_KASEK_DEBRIS_END_STEPS;
        }
        return;
    }
    effect->life = effect->age + EFFECT_KASEK_DEBRIS_STAY_STEPS;
    for (int k = 0; k < EFFECT_KASEK_DEBRIS_THROWERS; k++) {
        EffectKasekDebrisThrower *thrower = &effect->kasek_debris.throwers[k];
        if (thrower->wait_steps > 0.5F) {
            thrower->wait_steps -= 1.0F;
        } else if (thrower->throw_steps > 0.5F) {
            thrower->throw_steps -= 1.0F;
            if (units[effect->variant].motion ==
                EFFECT_KASEK_DEBRIS_NO_THROW_MOTION) {
                continue;
            }
            Particle particle;
            particle_reset(&particle);
            particle.fall = 0.12F;
            particle.kind = EFFECT_KASEK_DEBRIS;
            particle.life = 120;
            // @hack redundant: particle_reset's color and bounce set again
            particle.color = OPAQUE_WHITE;
            particle.bounce = 0.0F;
            particle.model = (Model *)loaded_files[LOADED_MODEL].data;
            particle.meshes = 0;
            int index = effect->variant;
            int parts = model_part_count(units[index].model);
            int part;
            int thrower_part = (int)thrower->part;
            if (parts > thrower_part) {
                part = thrower_part;
            } else {
                index = (int)effect->kasek_debris.kas_f_index;
                part = thrower_part - parts;
            }
            matrix_stack_push();
            matrix_load_at(&units[index].matrices[0], units[index].position);
            matrix_product(&matrix_current,
                           &units[index].matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            particle.position.x = matrix_current.m[12];
            particle.position.y = matrix_current.m[13];
            particle.position.z = matrix_current.m[14];
            matrix_pop(1);
            if (rand() % 4) {
                particle.mesh = 0x88;
                // @hack redundant: faces_camera, and velocity below, stored
                // as particle_reset leaves them
                particle.faces_camera = 0;
                Vector spread = {0.0F, 0.0F, 0.0F, 0.0F};
                particle.velocity.x = 0.0F;
                particle.velocity.y = 0.0F;
                particle.velocity.z = 0.0F;
                particle.velocity.w = 0.0F;
                turn_set(&particle.angles,
                         (random_fraction() - 0.5F) * TURN_RADIANS,
                         (random_fraction() - 0.5F) * TURN_RADIANS,
                         (random_fraction() - 0.5F) * TURN_RADIANS);
                turn_set(&particle.spin,
                         (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                         (random_fraction() - 0.5F) * (TURN_RADIANS / 100),
                         (random_fraction() - 0.5F) * (TURN_RADIANS / 100));
                float speed = (rand() / (RAND_MAX + 1.0F)) * 0.025F;
                int tilt = angle_from_degrees_by_reciprocal(
                    random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
                float degrees = random_fraction() * TURN_DEGREES;
                int heading = angle_from_degrees_by_reciprocal(degrees);
                // velocity.w holds the horizontal speed
                particle.velocity.w = cos(angle_radians(tilt)) * speed;
                particle.velocity.y = sin(angle_radians(tilt)) * speed;
                particle.velocity.x =
                    cos(angle_radians(heading)) * particle.velocity.w;
                particle.velocity.z =
                    sin(angle_radians(heading)) * particle.velocity.w;
                particle.size.x = particle.size.y = particle.size.z =
                    random_fraction() * 0.4F + 0.2F;
                particle_emit(meshes_08_particles, &particle, &spread.x);
            }
        } else {
            thrower->wait_steps = rand() % 90 + 60;
            thrower->throw_steps = rand() % 20 + 10;
            // @bug logic: restarting one thrower picks new parts for both. the
            // other can jump to a different part mid-throw
            effect_kasek_debris_parts_pick(effect);
        }
    }
}

void effect_bomb_burst_update(Effect *effect)
{
    if (effect->age < effect->bomb_burst_words.falling_end_age) {
        effect_bomb_burst_emit_falling(effect->unit, effect->model);
    }
    if (effect->age > effect->bomb_burst_words.rising_after_age) {
        effect_bomb_burst_emit_rising(effect->unit, effect->model);
    }
}

#define EFFECT_WRECK_BURST_LAST_FRAME 12
#define EFFECT_WRECK_BURST_SLOW_FRAME 8
#define EFFECT_WRECK_BURST_WIDEN_AGE 15
#define EFFECT_WRECK_BURST_THROW_STEPS 5

void effect_wreck_burst_update(Effect *effect)
{
    Unit *unit = effect->unit;
    bool gone = !unit || unit->family != UNIT_CHARACTER || !effect->model ||
                unit->fresh;
    if (gone) {
        effect_release(effect);
        return;
    }
    if (effect->age < effect->wreck_burst_words.flash_steps) {
        effect->wreck_burst.flash_scale.w =
            1.0F - (1.0F / effect->wreck_burst_words.flash_steps) * effect->age;
    }
    if (effect->age < effect->wreck_burst_words.animation_steps) {
        if (effect->age == effect->wreck_burst_words.next_frame_age) {
            int wait = effect->frame >= EFFECT_WRECK_BURST_SLOW_FRAME
                           ? effect->frame - 5
                           : 2;
            effect->wreck_burst_words.next_frame_age = effect->age + wait;
            effect->frame++;
            if (effect->frame > EFFECT_WRECK_BURST_LAST_FRAME) {
                effect->frame = 0;
            }
        }
        // @bug logic: widening only affects flash_scale. the flash disappears
        // at age 5 and the remaining meshes use frame_scale, which never widens
        if (effect->age > EFFECT_WRECK_BURST_WIDEN_AGE) {
            float width = (((1.0F / (effect->wreck_burst_words.animation_steps -
                                     EFFECT_WRECK_BURST_WIDEN_AGE)) *
                            0.5F) *
                               (effect->age - EFFECT_WRECK_BURST_WIDEN_AGE) +
                           1.0F) *
                          effect->wreck_burst.flash_scale.z;
            effect->wreck_burst.flash_scale.x =
                effect->wreck_burst.flash_scale.y = width;
        }
    }
    if (effect->age >= effect->wreck_burst_words.throw_start_age &&
        effect->age < effect->wreck_burst_words.throw_start_age +
                          EFFECT_WRECK_BURST_THROW_STEPS) {
        effect_wreck_burst_emit(unit);
    }
}

// presets YELLOW through BURST dim with the square of elapsed time. the rest
// pulse every six steps. BLUE and ORANGE also move by up to 0.1 on each axis
void effect_point_light_update(Effect *effect)
{
    int left = effect_light_steps_left(effect->light);
    Vector color;
    switch (effect->variant) {
    case EFFECT_LIGHT_PRESET_YELLOW: {
        if (left <= 0) {
            effect_light_release(effect->light);
            effect->light = EFFECT_LIGHT_NO_INDEX;
            return;
        }
        int step = effect->life - left + 1;
        float level = (1.0F / (step * step)) * 6.0F;
        color.x = color.y = level * 1.5F;
        color.z = level * 0.75F;
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        break;
    }
    case EFFECT_LIGHT_PRESET_PALE_YELLOW: {
        int step = effect->life - left + 1;
        float level = (1.0F / (step * step)) * 6.0F;
        color.x = color.y = level;
        color.z = level * 0.375F;
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        break;
    }
    case EFFECT_LIGHT_PRESET_PALE_BLUE: {
        int step = effect->life - left + 1;
        float level = (1.0F / (step * step)) * 6.0F;
        color.x = level * 0.678F;
        color.y = level * 0.824F;
        color.z = level * 0.988F;
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        break;
    }
    case EFFECT_LIGHT_PRESET_BURST: {
        int step = effect->life - left + 1;
        vector_scale(&color, &effect->color, 1.0F / (step * step));
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        break;
    }
    case EFFECT_LIGHT_PRESET_BLUE:
    case EFFECT_LIGHT_PRESET_ORANGE: {
        vector_scale(&color, &effect->color,
                     pulse(effect->age, 255, 100, 3) * (1.0F / 255));
        PointLight light;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.3F;
        light.attenuation[2] = 0.5F;
        light.range = 2.0F;
        light.priority = 0;
        light.position[0] =
            (random_fraction() - 0.5F) * 0.2F + effect->position.x;
        light.position[1] =
            (random_fraction() - 0.5F) * 0.2F + effect->position.y;
        light.position[2] =
            (random_fraction() - 0.5F) * 0.2F + effect->position.z;
        light.color[0] = color.x;
        light.color[1] = color.y;
        light.color[2] = color.z;
        light.group = 1;
        effect_light_set(effect->light, &light);
        break;
    }
    case EFFECT_LIGHT_PRESET_SPARK:
        vector_scale(&color, &effect->color,
                     pulse(effect->age, 255, 200, 3) * (1.0F / 255));
        effect_light_set_color(effect->light, color.x, color.y, color.z);
        break;
    }
}

// start the trail beyond the outer distance from other. end it at or below the
// inner distance
#define EFFECT_S_DOK_TRAIL_START 2.0F
#define EFFECT_S_DOK_TRAIL_END 1.5F

void effect_s_dok_update(Effect *effect)
{
    // @hack spelling: the switch lists cases out of order and lets
    // EFFECT_S_DOK_SOUNDING fall through. the alternative is ordered cases with
    // separate releases
    switch (effect->s_dok_words.state) {
    case EFFECT_S_DOK_FIRE:
        effect_s_dok_fire_update(effect);
        break;
    case EFFECT_S_DOK_SWORD:
        effect_s_dok_sword_update(effect);
        break;
    case EFFECT_S_DOK_TRAIL: {
        float distance = vector_distance(&effect->unit->positions[0],
                                         &effect->other->positions[0]);
        if (distance > EFFECT_S_DOK_TRAIL_START &&
            effect->s_dok_trail_words.trail_on == 0) {
            trail_start(effect->unit, TRAIL_BANDS, 1, 0);
            unit_trail_set(EFFECT_BAND_TRAIL, effect->unit, TRAIL_SET_HOLD, 0);
            effect->s_dok_trail_words.trail_on = 1;
        } else if (distance <= EFFECT_S_DOK_TRAIL_END &&
                   effect->s_dok_trail_words.trail_on != 0) {
            // @hack redundant: the code lets go of the trail just before
            // freeing it, here and in both homing updates
            unit_trail_set(EFFECT_BAND_TRAIL, effect->unit, TRAIL_SET_LET_GO,
                           0);
            unit_trail_end(effect->unit, TRAIL_BANDS);
            effect->s_dok_trail_words.trail_on = 0;
        }
        if (effect->s_dok_trail_words.trail_on != 0) {
            effect_emit(EFFECT_S_DOK, effect->unit, 0);
        }
        break;
    }
    case EFFECT_S_DOK_SOUNDING:
        if (effect->life >= 0 || effect->s_dok_sword_sound_words.other_motion ==
                                     effect->other->motion) {
            break;
        }
        channels_stop(EFFECT_S_DOK_SOUND);
        // fall through
    default:
        effect_release(effect);
        break;
    case EFFECT_S_DOK_FLASH:
        break;
    case EFFECT_S_DOK_HOMING:
        effect_s_dok_homing_update(effect);
        break;
    }
}

// the particles leave part 1 along its z axis, tilted as effect_s_dok_fire_draw
// tilts its mesh
void effect_s_dok_fire_update(Effect *effect)
{
    Vector at = {0.0F, 0.0F, 1.5F, 0.0F};
    Vector spread = {0.2F, 0.1F, 0.2F, 0.0F};
    Unit *other = effect->other;
    if (other->family != UNIT_ITEM || other->kind != ITEM_SD_FIRE ||
        other->move != FIRE_MOVE) {
        effect_release(effect);
        return;
    }
    Vector centre;
    Vector toward;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 1],
                   &matrix_current);
    matrix_current_transform_point(&centre.x, &vector_zero.x);
    matrix_rotate_x(EFFECT_S_DOK_FIRE_TILT);
    matrix_current_transform_point(&at.x, &at.x);
    vector_subtract(&toward, &at, &centre);
    short left;
    // @hack type: the fade threshold and elapsed steps are unsigned rather than
    // int, here and in EFFECT_DOKU_FIRE
    if (effect->age > (unsigned int)(effect->life - FIRE_FADE_STEPS)) {
        effect->s_dok_fire.alpha =
            1.0F -
            (unsigned int)(effect->age - effect->life + FIRE_FADE_STEPS) *
                (1.0F / FIRE_FADE_STEPS);
        left = effect->life - effect->age;
    } else {
        left = FIRE_FADE_STEPS;
    }
    if (effect->life < 0) {
        return;
    }
    meshes_0d_particles->step = particle_step_grow_damped;
    Particle particle;
    particle_reset(&particle);
    particle.model = effect->model;
    // @hack redundant: fall gets a store before the loop and another for each
    // particle inside it, here and in EFFECT_DOKU_FIRE
    particle.fall = -0.25F;
    particle.faces_camera = 1;
    particle.kind = EFFECT_S_DOK;
    particle.variant = 0;
    particle.meshes = 0;
    particle.mesh = 9;
    particle.unit = effect->unit;
    // @hack redundant: particle_reset already leaves alpha at this value, here
    // and in EFFECT_DOKU_FIRE
    particle.alpha = 1.0F;
    vector_set_length(&particle.velocity, &toward, 0.2F);
    vector_set(&particle.velocity_scale, 0.97F, 0.97F, 0.97F, 0.97F);
    for (int i = 0; i < 2; i++) {
        particle.fall = random_fraction() * -0.25F;
        vector_copy3(&particle.position, &at);
        particle.life = rand() % 5 + left;
        float size = random_fraction() * 0.2F + 0.8F;
        vector_set(&particle.size, size, size, size, size);
        particle.angles.y = HALF_TURN_RADIANS;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 24);
        particle_emit(meshes_0d_particles, &particle, &spread.x);
    }
}

void effect_s_dok_sword_update(Effect *effect)
{
    Unit *unit = effect->unit;
    if (unit->family != UNIT_ITEM || unit->kind != ITEM_SD_SW) {
        effect_release(effect);
    }
}

void effect_s_dok_homing_update(Effect *effect)
{
    // @hack spelling: here and in EFFECT_DOKU_HOMING, the ending is written
    // twice, though one copy after a combined test covers both
    if (effect->age >= effect->life) {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail =
            unit_trail_find_owned(effect->unit, TRAIL_EFFECT_BANDS, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
        return;
    }
    if (!effect_home(effect, &effect->other->points[1])) {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail =
            unit_trail_find_owned(effect->unit, TRAIL_EFFECT_BANDS, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
    }
}

// the pairs thrown at age 1 swing toward the part's axis and back. the pairs
// thrown at any other age move out
void effect_s_dok_aura_update(Effect *effect)
{
    if (effect->age == 1) {
        effect_s_dok_aura_emit(effect->unit, 1, 8);
    } else {
        effect_s_dok_aura_emit(effect->unit, 0, 2);
    }
}

// EFFECT_DOKU_SOUNDING ends here at its first step, and its sound plays on
void effect_doku_update(Effect *effect)
{
    switch (effect->doku_words.state) {
    case EFFECT_DOKU_FIRE:
        effect_doku_fire_update(effect);
        break;
    case EFFECT_DOKU_BURST:
        effect_doku_burst_update(effect);
        break;
    case EFFECT_DOKU_DEFLECT:
    case EFFECT_DOKU_FLASH:
        break;
    case EFFECT_DOKU_PUFFS:
        effect_doku_aura_emit(effect->unit);
        break;
    case EFFECT_DOKU_HOMING:
        effect_doku_homing_update(effect);
        break;
    default:
        effect_release(effect);
        break;
    }
}

// leaving FIRE_MOVE skips to the fade without emitting on that step. launch
// along the unmodified z axis of part 1
void effect_doku_fire_update(Effect *effect)
{
    Vector at = {0.0F, 0.0F, 1.5F, 0.0F};
    Vector spread = {0.2F, 0.1F, 0.2F, 0.0F};
    Unit *other = effect->other;
    if (other->family != UNIT_ITEM || other->kind != ITEM_DO_FIRE) {
        effect_release(effect);
        return;
    }
    if (other->move != FIRE_MOVE && other->move_before == FIRE_MOVE) {
        effect->age = effect->life - FIRE_FADE_STEPS;
        return;
    }
    Vector centre;
    Vector toward;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 1],
                   &matrix_current);
    matrix_current_transform_point(&at.x, &at.x);
    matrix_current_transform_point(&centre.x, &vector_zero.x);
    vector_subtract(&toward, &at, &centre);
    short left;
    if (effect->age > (unsigned int)(effect->life - FIRE_FADE_STEPS)) {
        effect->doku_fire.alpha =
            1.0F -
            (unsigned int)(effect->age - effect->life + FIRE_FADE_STEPS) *
                (1.0F / FIRE_FADE_STEPS);
        left = effect->life - effect->age;
    } else {
        left = FIRE_FADE_STEPS;
    }
    if (effect->life < 0) {
        return;
    }
    meshes_0d_particles->step = particle_step_grow_damped;
    Particle particle;
    particle_reset(&particle);
    particle.model = effect->model;
    particle.fall = -0.25F;
    particle.faces_camera = 1;
    particle.kind = EFFECT_DOKU;
    particle.variant = 0;
    particle.meshes = 0;
    particle.mesh = 0x3f;
    particle.unit = effect->unit;
    particle.alpha = 1.0F;
    vector_set_length(&particle.velocity, &toward, 0.2F);
    vector_set(&particle.velocity_scale, 0.97F, 0.97F, 0.97F, 0.97F);
    for (int i = 0; i < 2; i++) {
        particle.fall = random_fraction() * -0.25F;
        vector_copy3(&particle.position, &at);
        particle.life = rand() % 5 + left;
        float size = random_fraction() * 0.2F + 0.8F;
        vector_set(&particle.size, size, size, size, size);
        particle.angles.y = HALF_TURN_RADIANS;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 24);
        particle_emit(meshes_0d_particles, &particle, &spread.x);
    }
}

#define EFFECT_DOKU_FADE_AGE 20
#define EFFECT_DOKU_FADE_STEPS 25
#define EFFECT_DOKU_TALL_FADE_STEPS 20

// only mesh_scales[3] and [4] grow in height as well as width. both fade early
void effect_doku_burst_update(Effect *effect)
{
    if (effect->age > EFFECT_DOKU_FADE_AGE) {
        float steps = effect->age - EFFECT_DOKU_FADE_AGE;
        float width = steps * 0.44F + 3.0F;
        effect->doku_burst.mesh_scales[0].z = width;
        effect->doku_burst.mesh_scales[0].x = width;
        effect->doku_burst.mesh_scales[1].z = width;
        effect->doku_burst.mesh_scales[1].x = width;
        effect->doku_burst.mesh_scales[2].z = width;
        effect->doku_burst.mesh_scales[2].x = width;
        effect->doku_burst.mesh_scales[5].z = width;
        effect->doku_burst.mesh_scales[5].x = width;
        float alpha =
            level_clamp(1.0F - steps * (1.0F / EFFECT_DOKU_FADE_STEPS));
        effect->doku_burst.mesh_scales[0].w = alpha;
        effect->doku_burst.mesh_scales[1].w = alpha;
        effect->doku_burst.mesh_scales[2].w = alpha;
        effect->doku_burst.mesh_scales[5].w = alpha;
    } else {
        float width = effect->age * 0.113F + 0.74F;
        effect->doku_burst.mesh_scales[0].z = width;
        effect->doku_burst.mesh_scales[0].x = width;
        effect->doku_burst.mesh_scales[1].z = width;
        effect->doku_burst.mesh_scales[1].x = width;
        effect->doku_burst.mesh_scales[2].z = width;
        effect->doku_burst.mesh_scales[2].x = width;
        effect->doku_burst.mesh_scales[5].z = width;
        effect->doku_burst.mesh_scales[5].x = width;
        effect->doku_burst.mesh_scales[0].w = 1.0F;
        effect->doku_burst.mesh_scales[1].w = 1.0F;
        effect->doku_burst.mesh_scales[2].w = 1.0F;
        effect->doku_burst.mesh_scales[5].w = 1.0F;
    }
    if (effect->age > EFFECT_DOKU_FADE_AGE) {
        float steps = effect->age - EFFECT_DOKU_FADE_AGE;
        float width = steps * 0.95F + 5.0F;
        effect->doku_burst.mesh_scales[3].z = width;
        effect->doku_burst.mesh_scales[3].x = width;
        effect->doku_burst.mesh_scales[4].z = width;
        effect->doku_burst.mesh_scales[4].x = width;
        float height = steps * 0.15F + 3.0F;
        effect->doku_burst.mesh_scales[3].y = height;
        effect->doku_burst.mesh_scales[4].y = height;
        float alpha =
            level_clamp(1.0F - steps * (1.0F / EFFECT_DOKU_TALL_FADE_STEPS));
        effect->doku_burst.mesh_scales[3].w = alpha;
        effect->doku_burst.mesh_scales[4].w = alpha;
    } else {
        float width = effect->age * 0.225F + 0.5F;
        effect->doku_burst.mesh_scales[3].z = width;
        effect->doku_burst.mesh_scales[3].x = width;
        effect->doku_burst.mesh_scales[4].z = width;
        effect->doku_burst.mesh_scales[4].x = width;
        float height = effect->age * 0.1375F + 0.25F;
        effect->doku_burst.mesh_scales[3].y = height;
        effect->doku_burst.mesh_scales[4].y = height;
        effect->doku_burst.mesh_scales[3].w = 1.0F;
        effect->doku_burst.mesh_scales[4].w = 1.0F;
    }
}

void effect_doku_homing_update(Effect *effect)
{
    if (effect->age >= effect->life) {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail =
            unit_trail_find_owned(effect->unit, TRAIL_EFFECT_BANDS, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
        return;
    }
    if (!effect_home(effect, &effect->other->points[0])) {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail =
            unit_trail_find_owned(effect->unit, TRAIL_EFFECT_BANDS, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
    }
}

// the sine exceeds 0.5 at ages 11 through 53 in each 128-step cycle
void effect_doku_aura_update(Effect *effect)
{
    if (scene_is_playing()) {
        return;
    }
    if (sin(effect->age * (TURN_RADIANS / 128)) > 0.5F) {
        effect_doku_aura_emit(effect->unit);
    }
}
