// the updates of EFFECT_MSQUARE, EFFECT_WARP, EFFECT_REVIVE and
// EFFECT_IMPACT

#include <math.h>
#include <stdlib.h>
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// the steps over which EFFECT_MSQUARE's heights grow
#define EFFECT_MSQUARE_GROW_STEPS 30
// the steps of the one fall after hold_steps, except in EFFECT_MSQUARE_RISING
#define EFFECT_MSQUARE_FALL_STEPS 60
// how far first_turn and second_turn go in a step, in radians
#define EFFECT_MSQUARE_TURN_STEP (HALF_TURN_RADIANS / 160)
// the steps of one pulse of pulse_level, and its least level
#define EFFECT_MSQUARE_PULSE_STEPS 120
#define EFFECT_MSQUARE_PULSE_FLOOR 50.0F
// the slopes at which pulse_level peaks at 255 and at 230
#define EFFECT_MSQUARE_PULSE_FULL_SLOPE                                        \
    ((255.0F - EFFECT_MSQUARE_PULSE_FLOOR) / (EFFECT_MSQUARE_PULSE_STEPS / 2))
#define EFFECT_MSQUARE_PULSE_DIM_SLOPE 3.0F

void effect_msquare_full_update(Effect *effect);
void effect_msquare_dim_update(Effect *effect, float alpha_scale);
void effect_msquare_rising_update(Effect *effect);

// a level out of 255, rounded, that pulses once every
// EFFECT_MSQUARE_PULSE_STEPS steps. it falls by slope a step to
// EFFECT_MSQUARE_PULSE_FLOOR over the first half of each pulse, and rises back
// over the second
static inline int pulse_level(int age, float slope)
{
    float level =
        ABS(age % EFFECT_MSQUARE_PULSE_STEPS - EFFECT_MSQUARE_PULSE_STEPS / 2) *
        slope;
    level += EFFECT_MSQUARE_PULSE_FLOOR;
    return float_round(level);
}
// age as a share of EFFECT_MSQUARE_GROW_STEPS
static inline float grow_share(int age)
{
    float share = (float)age;
    share *= 1.0F / EFFECT_MSQUARE_GROW_STEPS;
    return share;
}

void effect_msquare_update(Effect *effect)
{
    switch (effect->msquare_words.state) {
    case EFFECT_MSQUARE_FULL:
    case EFFECT_MSQUARE_FULL_ALT:
        effect_msquare_full_update(effect);
        break;
    case EFFECT_MSQUARE_RISING:
        effect_msquare_rising_update(effect);
        break;
    case EFFECT_MSQUARE_HALF_MOVE_2:
    case EFFECT_MSQUARE_HALF_MOVE_3:
    case EFFECT_MSQUARE_HALF_MOVE_4:
    case EFFECT_MSQUARE_WIDE_MOVE_5:
    case EFFECT_MSQUARE_HALF_MOVE_6:
    case EFFECT_MSQUARE_WIDE_MOVE_7:
        effect_msquare_dim_update(effect, 0.5F);
        break;
    case EFFECT_MSQUARE_STRETCHED:
        effect_msquare_dim_update(effect, 0.6F);
        break;
    }
}

// turning_alpha and base_alpha go on pulsing through the fall, scaled by a ramp
// down to 0. the heights and the other alphas grow as the pulse starts. those
// alphas fall by the ramp alone
void effect_msquare_full_update(Effect *effect)
{
    effect->msquare.first_turn -= EFFECT_MSQUARE_TURN_STEP;
    effect->msquare.second_turn += EFFECT_MSQUARE_TURN_STEP;
    unsigned short age = effect->age;
    unsigned short rise_end = effect->msquare_words.rise_end_age;
    float level;
    float ramp;
    // @hack spelling: the pulse arm takes a goto past the stores that the other
    // two arms share. repeating those stores in each arm removes the goto
    if (age < rise_end) {
        level = rise_end;
        ramp = 1.0F / level;
        // @hack spelling: here and below, (short) casts wrap each age and each
        // difference of ages. every value could stay uncast
        level = (short)age;
    } else if (age < rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.turning_alpha =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 510.0F);
        effect->msquare.base_alpha =
            pulse_level(age, EFFECT_MSQUARE_PULSE_FULL_SLOPE) * (1.0F / 255.0F);
        goto rest;
    } else {
        float fall =
            (short)(age - effect->msquare_words.hold_steps - rise_end) *
            (1.0F / EFFECT_MSQUARE_FALL_STEPS);
        level =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 255.0F);
        ramp = 1.0F - fall;
    }
    level = ramp * level;
    effect->msquare.turning_alpha = level * 0.5F;
    effect->msquare.base_alpha = level;
rest:
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.facing_alpha =
            (short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS);
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.facing_alpha =
            1.0F - (short)(age - effect->msquare_words.hold_steps - rise_end) *
                       (1.0F / EFFECT_MSQUARE_FALL_STEPS);
    }
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.first_height =
            (short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS);
        effect->msquare.first_height_alpha = effect->msquare.first_height;
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.first_height_alpha =
            1.0F - (short)(age - effect->msquare_words.hold_steps - rise_end) *
                       (1.0F / EFFECT_MSQUARE_FALL_STEPS);
    }
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.second_height =
            (short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS);
        effect->msquare.second_height_alpha = effect->msquare.second_height;
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.second_height_alpha =
            1.0F - (short)(age - effect->msquare_words.hold_steps - rise_end) *
                       (1.0F / EFFECT_MSQUARE_FALL_STEPS);
    }
}

// effect_msquare_full_update with each alpha scaled by alpha_scale.
// EFFECT_MSQUARE_STRETCHED outlives its fall, and its alphas go on below 0
void effect_msquare_dim_update(Effect *effect, float alpha_scale)
{
    effect->msquare.first_turn -= EFFECT_MSQUARE_TURN_STEP;
    effect->msquare.second_turn += EFFECT_MSQUARE_TURN_STEP;
    unsigned short age = effect->age;
    unsigned short rise_end = effect->msquare_words.rise_end_age;
    float level;
    float ramp;
    // @hack spelling: the pulse arm takes a goto past the stores that the other
    // two arms share. repeating those stores in each arm removes the goto
    if (age < rise_end) {
        float ratio;
        for (int once = 0; once < 1; ++once) {
            ratio = 1.0F / rise_end;
        }
        // @hack spelling: here and below, (short) casts wrap each age and each
        // difference of ages. every value could stay uncast
        level = (short)age;
        ramp = ratio;
    } else if (age < rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.turning_alpha =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 510.0F);
        level = pulse_level(age, EFFECT_MSQUARE_PULSE_FULL_SLOPE);
        effect->msquare.turning_alpha *= alpha_scale;
        effect->msquare.base_alpha = level * alpha_scale * (1.0F / 255.0F);
        goto rest;
    } else {
        float fall =
            (short)(age - effect->msquare_words.hold_steps - rise_end) *
            (1.0F / EFFECT_MSQUARE_FALL_STEPS);
        float ratio;
        level =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 255.0F);
        for (int once = 0; once < 1; ++once) {
            ratio = 1.0F - fall;
        }
        ramp = ratio;
    }
    // @hack redundant: a test of level whose two arms are the same
    if (level < 1.0F) {
        level = ramp * level;
    } else {
        level = ramp * level;
    }
    {
        effect->msquare.turning_alpha = level * 0.5F;
        float low = effect->msquare.turning_alpha * alpha_scale;
        float high = level * alpha_scale;
        for (int once = 0; once < 1; ++once) {
            effect->msquare.turning_alpha = low;
        }
        effect->msquare.base_alpha = high;
    }
rest:
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.facing_alpha =
            ((short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS)) *
            alpha_scale;
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.facing_alpha =
            (1.0F - (short)(age - effect->msquare_words.hold_steps - rise_end) *
                        (1.0F / EFFECT_MSQUARE_FALL_STEPS)) *
            alpha_scale;
    }
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.first_height =
            (short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS);
        effect->msquare.first_height_alpha =
            effect->msquare.first_height * alpha_scale;
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        effect->msquare.first_height_alpha =
            (1.0F - (short)(age - effect->msquare_words.hold_steps - rise_end) *
                        (1.0F / EFFECT_MSQUARE_FALL_STEPS)) *
            alpha_scale;
    }
    if (age > rise_end && age <= rise_end + EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.second_height =
            (short)(age - rise_end) * (1.0F / EFFECT_MSQUARE_GROW_STEPS);
        effect->msquare.second_height_alpha =
            effect->msquare.second_height * alpha_scale;
    } else if (age >= rise_end + effect->msquare_words.hold_steps) {
        float drop = (short)(age - effect->msquare_words.hold_steps - rise_end);
        for (int once = 0; once < 1; ++once) {
            drop *= 1.0F / EFFECT_MSQUARE_FALL_STEPS;
        }
        effect->msquare.second_height_alpha = (1.0F - drop) * alpha_scale;
    }
}

// the age at which EFFECT_MSQUARE_RISING's alphas start to fall, and the steps
// they take to reach 0
#define EFFECT_MSQUARE_RISING_FALL_AGE 140
#define EFFECT_MSQUARE_RISING_FALL_STEPS 20

// growth stops at 29/30 of full height and 29/30 of each target alpha. when the
// fall starts, those alphas jump to 0.4 or 0.5. the effect runs ten steps past
// the fall and the alphas become negative
void effect_msquare_rising_update(Effect *effect)
{
    effect->msquare.first_turn -= EFFECT_MSQUARE_TURN_STEP;
    effect->msquare.second_turn += EFFECT_MSQUARE_TURN_STEP;
    unsigned short age = effect->age;
    float level;
    if (age < EFFECT_MSQUARE_RISING_FALL_AGE) {
        effect->msquare.turning_alpha =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 510.0F);
        level =
            pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) * (1.0F / 255.0F);
    } else {
        // @hack spelling: here and below, (short) casts wrap each difference of
        // ages. every difference could stay uncast
        float fall = (short)(age - EFFECT_MSQUARE_RISING_FALL_AGE) *
                     (1.0F / EFFECT_MSQUARE_RISING_FALL_STEPS);
        float pulse;
        for (int once = 0; once < 1; ++once) {
            pulse = pulse_level(age, EFFECT_MSQUARE_PULSE_DIM_SLOPE) *
                    (1.0F / 255.0F);
        }
        level = (1.0F - fall) * pulse;
        effect->msquare.turning_alpha = level * 0.5F;
    }
    effect->msquare.base_alpha = level;
    if (age < EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.facing_alpha = grow_share(age) * 0.4F;
    } else if (age >= EFFECT_MSQUARE_RISING_FALL_AGE) {
        effect->msquare.facing_alpha =
            (1.0F - (short)(age - EFFECT_MSQUARE_RISING_FALL_AGE) *
                        (1.0F / EFFECT_MSQUARE_RISING_FALL_STEPS)) *
            0.4F;
    }
    if (age < EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.fixed_height_alpha = grow_share(age) * 0.5F;
    } else if (age >= EFFECT_MSQUARE_RISING_FALL_AGE) {
        effect->msquare.fixed_height_alpha =
            (1.0F - (short)(age - EFFECT_MSQUARE_RISING_FALL_AGE) *
                        (1.0F / EFFECT_MSQUARE_RISING_FALL_STEPS)) *
            0.5F;
    }
    if (age < EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.first_height = grow_share(age);
        effect->msquare.first_height_alpha =
            effect->msquare.first_height * 0.4F;
    } else if (age >= EFFECT_MSQUARE_RISING_FALL_AGE) {
        effect->msquare.first_height_alpha =
            (1.0F - (short)(age - EFFECT_MSQUARE_RISING_FALL_AGE) *
                        (1.0F / EFFECT_MSQUARE_RISING_FALL_STEPS)) *
            0.4F;
    }
    if (age < EFFECT_MSQUARE_GROW_STEPS) {
        effect->msquare.second_height = grow_share(age);
        effect->msquare.second_height_alpha =
            effect->msquare.second_height * 0.5F;
    } else if (age >= EFFECT_MSQUARE_RISING_FALL_AGE) {
        effect->msquare.second_height_alpha =
            (1.0F - (short)(age - EFFECT_MSQUARE_RISING_FALL_AGE) *
                        (1.0F / EFFECT_MSQUARE_RISING_FALL_STEPS)) *
            0.5F;
    }
    if (rand() % 8 == 0 && effect->age < EFFECT_MSQUARE_RISING_FALL_AGE) {
        Vector spread = {0.0F};
        Particle particle;
        particle_reset(&particle);
        particle.life = 210;
        // @hack redundant: color, sets_states and faces_camera stored as
        // particle_reset leaves them
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.0F;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_MSQUARE;
        // only the second particle, mesh 7, derives its alpha from pulse
        particle.pulses = 1;
        particle.sets_states = 0;
        particle.faces_camera = 0;
        particle.alpha = 0.0F;
        particle.mesh = rand() % 4 + 2;
        float reach = (random_fraction() * 0.5F + 1.75F) * 2.0F;
        float turn = rand() / 32768.0F;
        turn *= TURN_RADIANS;
        particle.position.x = sin(turn) * reach;
        particle.position.y = 0.05F;
        particle.position.z = cos(turn) * reach;
        Vector up;
        floats3_copy(&up.x, &effect->unit->matrices[0].m[MATRIX_ROW_Y]);
        Vector axis;
        vector_cross(&axis, &axis_y, &up);
        vector_normalize(&axis, &axis);
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_rotate_axis(&axis.x, vector_angle_units(&axis_y, &up));
        matrix_current_transform_point_in_place(&particle.position.x);
        vector_scale(&particle.velocity, &up, 0.02F);
        particle.size.x = random_fraction() + 0.5F;
        particle.size.y = random_fraction() + 0.5F;
        particle.size.z = random_fraction() + 0.5F;
        particle_emit(meshes_08_particles, &particle, &spread.x);
        particle.mesh = 7;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
    // @hack redundant: the age read again, and a test that it is at least 0,
    // as an unsigned short always is
    unsigned short age_again = effect->age;
    if (age_again >= 0 && age_again == EFFECT_MSQUARE_RISING_FALL_AGE) {
        particle_list_set_kind_life(meshes_08_particles, EFFECT_MSQUARE,
                                    EFFECT_MSQUARE_RISING_FALL_STEPS);
    }
}

// EFFECT_WARP_SURGING starts the count of surge_steps, and EFFECT_WARP_OPEN and
// EFFECT_WARP_CLOSING carry on one that has started
void effect_warp_update(Effect *effect)
{
    Unit *unit = effect->unit;
    EffectFireNinpoRecord *record =
        (EffectFireNinpoRecord *)unit_effect_record(unit, EFFECT_WARP);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    int chance = effect->variant == EFFECT_WARP_SURGING ? 2 : 16;
    vector_copy3(&effect->position, &unit->positions[0]);
    // the life is below 0 until EFFECT_WARP_CLOSING gives the effect an end
    if (rand() % chance == 0 && effect->life < 0 &&
        effect->warp.mesh_4_scale.x > 0.8F) {
        Vector spread = {0.0F};
        Particle particle;
        particle_reset(&particle);
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->wind = 0.0F;
        particle.life = 210;
        // @hack redundant: color, faces_camera, mesh and bounce stored as
        // particle_reset leaves them
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.0F;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_WARP;
        particle.sets_states = 1;
        particle.faces_camera = 0;
        particle.alpha = 0.0F;
        particle.mesh = 0;
        float distance = random_fraction() * 0.75F;
        float degrees = random_fraction() * TURN_DEGREES;
        int turn = angle_from_degrees_by_reciprocal(degrees);
        particle.position.x = sin(angle_radians(turn)) * distance;
        particle.position.y = 0.05F;
        particle.position.z = cos(angle_radians(turn)) * distance;
        Vector up;
        floats3_copy(&up.x, &effect->unit->matrices[0].m[MATRIX_ROW_Y]);
        Vector axis;
        vector_cross(&axis, &axis_y, &up);
        vector_normalize(&axis, &axis);
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_rotate_axis(&axis.x, vector_angle_units(&axis_y, &up));
        matrix_current_transform_point_in_place(&particle.position.x);
        vector_scale(&particle.velocity, &up, 0.015F);
        particle.size.x = 0.05F;
        particle.size.y = 0.05F;
        particle.size.z = 0.05F;
        if (effect->variant == EFFECT_WARP_SURGING) {
            particle.size.z += random_fraction() * 0.05F;
            particle.size.y = particle.size.z;
            particle.size.x = particle.size.z;
            vector_scale(&particle.velocity, &particle.velocity, 2.0F);
        }
        particle.bounce = 0.0F;
        particle_emit(list, &particle, &spread.x);
    }
    // @hack spelling: EFFECT_WARP_CLOSING comes last. its case could move
    // into order
    switch (effect->variant) {
    case EFFECT_WARP_OPENING:
        effect->warp.mesh_5_scale.x +=
            (1.0F - effect->warp.mesh_5_scale.x) * 0.3F;
        effect->warp.mesh_5_scale.y = effect->warp.mesh_5_scale.z =
            effect->warp.mesh_5_scale.x;
        effect->warp.mesh_5_scale.w += 1.0F;
        LEVEL_CLAMP(effect->warp.mesh_5_scale.w);
        effect->warp.mesh_1_scale.w += 0.02F;
        LEVEL_CLAMP_TO(effect->warp.mesh_1_scale.w, 0.95F);
        if (effect->warp.mesh_5_scale.w > 0.95F) {
            effect->warp.meshes_2_3_scale.w += 0.02F;
            effect->warp.mesh_4_scale.w += 0.01F;
            LEVEL_CLAMP_TO(effect->warp.meshes_2_3_scale.w, 0.95F);
            LEVEL_CLAMP_TO(effect->warp.mesh_4_scale.w, 0.95F);
            effect->warp.mesh_6_fast_copy.w = effect->warp.mesh_7_fast_copy.w =
                effect->warp.mesh_4_scale.w;
        }
        effect->warp.mesh_0_culling_scale.w += 1.015F;
        LEVEL_CLAMP_TO(effect->warp.mesh_0_culling_scale.w, 0.95F);
        break;
    case EFFECT_WARP_OPEN:
    case EFFECT_WARP_SURGING:
        effect->warp.mesh_5_scale.x = 1.0F;
        effect->warp.mesh_5_scale.y = effect->warp.mesh_5_scale.z = 1.0F;
        effect->warp.mesh_5_scale.w = 1.0F;
        effect->warp.mesh_1_scale.w = 0.95F;
        effect->warp.meshes_2_3_scale.w = 0.95F;
        effect->warp.mesh_4_scale.w = 0.95F;
        effect->warp.mesh_6_fast_copy.w = effect->warp.mesh_7_fast_copy.w =
            0.95F;
        effect->warp.mesh_0_culling_scale.w = 0.95F;
        if (effect->variant == EFFECT_WARP_SURGING ||
            effect->warp_words.surge_steps > 0) {
            effect->warp_words.surge_steps++;
        }
        break;
    case EFFECT_WARP_CLOSING:
        if (effect->warp.mesh_4_scale.y <= 1.0F) {
            effect->warp.mesh_6_fast_copy.w = 1.0F;
            effect->warp.mesh_7_fast_copy.w = 1.0F;
        } else {
            effect->warp.mesh_6_fast_copy.y += 0.04F;
            effect->warp.mesh_6_fast_copy.w -= 0.06F;
            effect->warp.mesh_7_fast_copy.y += 0.04F;
            effect->warp.mesh_7_fast_copy.w -= 0.06F;
            // slow copies start two steps after fast copies, when the fast
            // copies reach alpha 0.88
            //
            // @hack type: compare mesh_6_slow_copy.w with double zero
            if (0.89F > effect->warp.mesh_6_fast_copy.w &&
                effect->warp.mesh_6_fast_copy.w > 0.87F) {
                effect->warp.mesh_6_slow_copy.w = 1.0F;
                effect->warp.mesh_7_slow_copy.w = 1.0F;
            } else if (effect->warp.mesh_6_slow_copy.w != 0.0) {
                effect->warp.mesh_6_slow_copy.y += 0.04F;
                effect->warp.mesh_6_slow_copy.w -= 0.06F;
                effect->warp.mesh_7_slow_copy.y += 0.04F;
                effect->warp.mesh_7_slow_copy.w -= 0.06F;
            }
            effect->warp.mesh_5_scale.w -= 0.05F;
            LEVEL_CLAMP(effect->warp.mesh_5_scale.w);
            effect->warp.mesh_1_scale.w -= 0.04F;
            LEVEL_CLAMP(effect->warp.mesh_1_scale.w);
            effect->warp.meshes_2_3_scale.w -= 0.04F;
            LEVEL_CLAMP(effect->warp.meshes_2_3_scale.w);
        }
        effect->warp.mesh_0_culling_scale.w -= 0.033F;
        effect->warp.mesh_4_scale.x -= 0.02F;
        LEVEL_CLAMP(effect->warp.mesh_4_scale.x);
        effect->warp.mesh_4_scale.y += 0.02F;
        effect->warp.mesh_4_scale.z = effect->warp.mesh_4_scale.x;
        effect->warp.mesh_4_scale.w -= 0.04F;
        if (effect->warp.mesh_4_scale.x <= 0.0F && effect->life < 0) {
            effect->life = effect->age + 60;
        }
        if (effect->life >= 0) {
            effect->warp.mesh_4_scale.w -= 0.02F;
        }
        if (effect->warp_words.surge_steps > 0) {
            effect->warp_words.surge_steps++;
        }
        break;
    }
}

// the steps at its start in which the effect throws
#define EFFECT_REVIVE_THROW_STEPS 5

// each particle is held to a part of its unit, within 0.2 of the part's point
// along each axis. it starts up to 1 further off along each, by vars[4].
// particle_follow_part_fading draws vars[4] in over the first 30 steps
void effect_revive_update(Effect *effect)
{
    Vector spread = {1.0F, 1.0F, 1.0F, 1.0F};
    Particle particle;
    Vector offset;
    particle_reset(&particle);
    particle.buffered = 1;
    particle.life = 40;
    // @hack redundant: particle_reset's color and faces_camera set again
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.0F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.kind = EFFECT_REVIVE;
    particle.faces_camera = 0;
    particle.alpha = 0.0F;
    particle.unit = effect->unit;
    // particle_follow_part_fading, EFFECT_REVIVE's step, reads neither
    // follow_fade_in nor follow_fade_out
    particle.follow_fade_in = 16;
    particle.follow_fade_out = 24;
    // @hack spelling: each burst tests the age first. one test could cover all
    // the bursts
    if (effect->age < EFFECT_REVIVE_THROW_STEPS) {
        float height = random_fraction() * 0.2F + 0.3F;
        particle.size.x = 0.1F;
        particle.size.y = height;
        particle.size.z = 0.1F;
        particle.size.w = 1.0F;
        particle.vars[0].x = 0.1F;
        particle.vars[0].y = height;
        particle.vars[0].z = 0.1F;
        particle.vars[0].w = 1.0F;
        particle.vars[1].x = 0.1F;
        particle.vars[1].y = height;
        particle.vars[1].z = 0.1F;
        particle.vars[1].w = 1.0F;
        particle.mesh = 0x9a;
        for (int i = 0; i < 5; i++) {
            // @hack redundant: here and in the next two bursts, zeroing
            // position repeats what particle_reset left
            particle.position.x = particle.position.y = particle.position.z =
                0.0F;
            particle.part = 2;
            particle.velocity_scale = particle.position;
            particle.vars[4] = particle.position;
            offset.x = (random_fraction() - 0.5F) * 0.4F;
            offset.y = (random_fraction() - 0.5F) * 0.4F;
            offset.z = (random_fraction() - 0.5F) * 0.4F;
            // @hack spelling: here and in the next two bursts, offset is
            // added to velocity_scale's zeros, though it can be stored there,
            // as in vars[4]
            particle.velocity_scale.x += offset.x;
            particle.velocity_scale.y += offset.y;
            particle.velocity_scale.z += offset.z;
            offset.x = (random_fraction() - 0.5F) * 2.0F;
            offset.y = (random_fraction() - 0.5F) * 2.0F;
            offset.z = (random_fraction() - 0.5F) * 2.0F;
            particle.vars[4].x = offset.x;
            particle.vars[4].y = offset.y;
            particle.vars[4].z = offset.z;
            vector_scale(&particle.velocity, &offset, -(1.0F / particle.life));
            particle_emit(meshes_sohei_magic_particles, &particle, &spread.x);
        }
    }
    particle.faces_camera = 1;
    if (effect->age < EFFECT_REVIVE_THROW_STEPS) {
        particle.life = effect->life - effect->age;
        int part_count = model_file_info(effect->unit->model->file)->part_count;
        float size = random_fraction() * 0.3F + 0.2F;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 1.0F;
        particle.vars[0].x = size;
        particle.vars[0].y = size;
        particle.vars[0].z = size;
        particle.vars[0].w = 1.0F;
        particle.vars[1].x = size;
        particle.vars[1].y = size;
        particle.vars[1].z = size;
        particle.vars[1].w = 1.0F;
        particle.mesh = rand() % 2 + 0x97;
        for (int i = 0; i < part_count; i++) {
            particle.position.x = particle.position.y = particle.position.z =
                0.0F;
            particle.part = i;
            particle.velocity_scale = particle.position;
            particle.vars[4] = particle.position;
            offset.x = (random_fraction() - 0.5F) * 0.4F;
            offset.y = (random_fraction() - 0.5F) * 0.4F;
            offset.z = (random_fraction() - 0.5F) * 0.4F;
            particle.velocity_scale.x += offset.x;
            particle.velocity_scale.y += offset.y;
            particle.velocity_scale.z += offset.z;
            offset.x = (random_fraction() - 0.5F) * 2.0F;
            offset.y = (random_fraction() - 0.5F) * 2.0F;
            offset.z = (random_fraction() - 0.5F) * 2.0F;
            particle.vars[4].x = offset.x;
            particle.vars[4].y = offset.y;
            particle.vars[4].z = offset.z;
            vector_scale(&particle.velocity, &offset, -(1.0F / particle.life));
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
            particle_emit(meshes_sohei_magic_particles, &particle, &spread.x);
        }
    }
    if (effect->age < EFFECT_REVIVE_THROW_STEPS) {
        particle.life = 20;
        int part_count = model_file_info(effect->unit->model->file)->part_count;
        float size = random_fraction() * 0.025F + 0.035F;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 1.0F;
        particle.vars[0].x = size;
        particle.vars[0].y = size;
        particle.vars[0].z = size;
        particle.vars[0].w = 1.0F;
        particle.vars[1].x = size;
        particle.vars[1].y = size;
        particle.vars[1].z = size;
        particle.vars[1].w = 1.0F;
        particle.mesh = 0x99;
        for (int i = 0; i < part_count; i++) {
            particle.position.x = particle.position.y = particle.position.z =
                0.0F;
            particle.part = i;
            particle.velocity_scale = particle.position;
            particle.vars[4] = particle.position;
            offset.x = (random_fraction() - 0.5F) * 0.4F;
            offset.y = (random_fraction() - 0.5F) * 0.4F;
            offset.z = (random_fraction() - 0.5F) * 0.4F;
            particle.velocity_scale.x += offset.x;
            particle.velocity_scale.y += offset.y;
            particle.velocity_scale.z += offset.z;
            offset.x = (random_fraction() - 0.5F) * 2.0F;
            offset.y = (random_fraction() - 0.5F) * 2.0F;
            offset.z = (random_fraction() - 0.5F) * 2.0F;
            particle.vars[4].x = offset.x;
            particle.vars[4].y = offset.y;
            particle.vars[4].z = offset.z;
            vector_scale(&particle.velocity, &offset, -(1.0F / particle.life));
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
            particle_emit(meshes_sohei_magic_particles, &particle, &spread.x);
        }
    }
}

void effect_impact_update(Effect *effect)
{
    if (effect->variant != EFFECT_IMPACT_GROUND_BURST) {
        return;
    }
    // @bug arithmetic: effect_start sets the age to 0, and effects_update adds
    // 1 only after each update. the first update divides 1 by that 0. the
    // light's colour is infinite for that step
    float brightness = (1.0F / effect->age) * 6.0F;
    Vector color;
    color.x = brightness * 1.5F;
    color.y = brightness * 1.5F;
    color.z = brightness * 1.5F;
    effect_light_set_color(effect->light, color.x, color.y, color.z);
    effect->impact_ground_burst.spin_turns.x += HALF_TURN_RADIANS / 120;
    effect->impact_ground_burst.spin_turns.y -= HALF_TURN_RADIANS / 120;
    effect->impact_ground_burst.unk_40[0].z += 0.05F;
    effect->impact_ground_burst.unk_40[1].z += 0.05F;
}
