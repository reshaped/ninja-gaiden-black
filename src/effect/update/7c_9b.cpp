// the updates of EFFECT_MARUB and EFFECT_ARUMA, but for
// EFFECT_ARUMA_SHORT_GLOW, whose update is in 9b_to_33.cpp

#include <stdlib.h>
#include "character/query.h"
#include "effect/effect.h"
#include "effect/trail.h"
#include "effect/update.h"
#include "math/angle.h"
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
#include "render/color.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "ui/pulse.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/update/7c_9b/values.inc"

void effect_aruma_ball_update(Effect *effect);
void effect_aruma_laser_update(Effect *effect);
void effect_aruma_ball_burst_update(Effect *effect);
void effect_aruma_laser_burst_update(Effect *effect);
void effect_aruma_mario_update(Effect *effect);
void effect_aruma_mario_hold_update(Effect *effect);
void effect_aruma_long_glow_update(Effect *effect);

#define EFFECT_ARUMA_PULSE_PEAK 0.8F

// increments per step for the ball burst fields unk_80 and unk_88. the draw
// ignores both
float effect_marub_ball_burst_grow_rate =
    EFFECT_MARUB_BALL_BURST_GROW_RATE_INITIAL;

// decrement per step for unk_84 as the ball burst ends. the draw ignores this
// field
float effect_marub_ball_burst_shrink_rate =
    EFFECT_MARUB_BALL_BURST_SHRINK_RATE_INITIAL;

int effect_marub_beam_animated;

#define EFFECT_MARUB_BALL_FADE_STEPS 10

void effect_marub_ball_update(Effect *effect)
{
    bool ending = effect->unit->move == 4 || effect->unit->move == 5;
    if (ending) {
        effect_release(effect);
        return;
    }
    unsigned short age = effect->age;
    if (age < EFFECT_MARUB_BALL_FADE_STEPS) {
        effect->fade = age * (1.0F / EFFECT_MARUB_BALL_FADE_STEPS);
    } else if (age > effect->life - EFFECT_MARUB_BALL_FADE_STEPS) {
        effect->fade =
            1.0F - (age - effect->life + EFFECT_MARUB_BALL_FADE_STEPS) *
                       (1.0F / EFFECT_MARUB_BALL_FADE_STEPS);
    } else {
        effect->fade = 1.0F;
    }
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    effect->marub_ball.copy_turn += HALF_TURN_RADIANS / 80.0F;
    effect->marub_ball.other_copy_turn -= HALF_TURN_RADIANS / 96.0F;
    Particle particle;
    particle_reset(&particle);
    particle.position.x = effect->position.x;
    particle.position.y = effect->position.y;
    particle.position.z = effect->position.z;
    particle.life = 45;
    particle.node_count = EFFECT_MARUB_HELD;
    particle.unit = effect->unit;
    particle.model = effect->model;
    particle.kind = EFFECT_MARUB;
    effect_marub_emit_still(&particle);
}

void effect_marub_ball_burst_update(Effect *effect)
{
    int life = effect->life;
    unsigned short age = effect->age;
    if (age > life - 5) {
        effect->marub_ball_burst.spread_alpha = 1.0F - (age - life + 5) * 0.2F;
    } else {
        effect->marub_ball_burst.spread_alpha = 1.0F;
    }
    if (age > life - 20) {
        int steps_in = age - life + 20;
        effect->marub_ball_burst.unk_74 = 1.0F - steps_in * 0.05F;
        effect->marub_ball_burst.unk_84 =
            4.0F - steps_in * effect_marub_ball_burst_shrink_rate;
        effect->marub_ball_burst.unk_90 = 1.0F - steps_in * 0.1F;
        if (effect->marub_ball_burst.unk_84 < 0.0F) {
            effect->marub_ball_burst.unk_84 = 0.0F;
            effect->marub_ball_burst.unk_90 = 0.0F;
        }
    } else {
        effect->marub_ball_burst.unk_74 = 1.0F;
        effect->marub_ball_burst.unk_84 = 4.0F;
        effect->marub_ball_burst.unk_90 = 1.0F;
    }
    if (age < 20) {
        effect->marub_ball_burst.pair_alpha = 1.0F - age * 0.05F;
    } else {
        effect->marub_ball_burst.pair_alpha = 0.0F;
    }
    if (age > life - 21) {
        effect->marub_ball_burst.facing_column_width =
            effect->marub_ball_burst.column_alpha =
                1.0F - (age - life + 21) * (1.0F / 15.0F);
        if (effect->marub_ball_burst.column_alpha < 0.0F) {
            effect->marub_ball_burst.facing_column_width =
                effect->marub_ball_burst.column_alpha = 0.0F;
        }
    } else {
        effect->marub_ball_burst.facing_column_width =
            effect->marub_ball_burst.column_alpha = 1.0F;
    }
    if (age > life - 20) {
        effect->marub_ball_burst.flat_mesh_alpha =
            1.0F - (age - life + 20) * 0.2F;
        if (effect->marub_ball_burst.flat_mesh_alpha < 0.0F) {
            effect->marub_ball_burst.flat_mesh_alpha = 0.0F;
        }
    } else {
        effect->marub_ball_burst.flat_mesh_alpha = 1.0F;
    }
    if (age < 5) {
        effect->marub_ball_burst.spread_scale.z =
            effect->marub_ball_burst.spread_scale.x =
                (effect->marub_ball_burst.spread_scale.w * 0.2F) * age;
    }
    if (age < 20) {
        effect->marub_ball_burst.pair_scale.z =
            effect->marub_ball_burst.pair_scale.y =
                effect->marub_ball_burst.pair_scale.x =
                    ((effect->marub_ball_burst.spread_scale.w * 0.1F) * age) *
                    2.2F;
    }
    if (age > 10) {
        if (age - 10 < 10) {
            effect->marub_ball_burst.unk_4 =
                (effect->marub_ball_burst.facing_column_width * 0.1F) *
                (age - 10);
        } else {
            effect->marub_ball_burst.unk_4 =
                effect->marub_ball_burst.facing_column_width;
        }
    } else {
        effect->marub_ball_burst.unk_4 = 0.0F;
    }
    if (age > 8) {
        effect->marub_ball_burst.unk_88 = effect->marub_ball_burst.unk_80 =
            (age - 8) * effect_marub_ball_burst_grow_rate + 1.0F;
    }
    // @bug logic: vector_add leaves w unchanged. the fourth column never
    // rotates despite the angular increment set at startup
    vector_add(&effect->marub_ball_burst.column_turns,
               &effect->marub_ball_burst.column_turns,
               &effect->marub_ball_burst.column_turn_steps);
}

void effect_marub_beam_update(Effect *effect)
{
    short meshes[6] = {0x5f, 0x60, 0x61, 0x62, 0x63, 0x64};
    // @bug logic: all beams share this flag. when beams use different models,
    // only the first model's texture animations advance and enter the queue
    if (!effect_marub_beam_animated) {
        for (size_t i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: a missing mesh node leaves node null. this reads
            // animations without checking
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_marub_beam_animated = 1;
    }
    Vector axis_x;
    Vector axis_y;
    Vector offset;
    point_transform_inline(&axis_x.x, &::axis_x.x, &effect->unit->matrices[0]);
    vector_normalize(&axis_x, &axis_x);
    point_transform_inline(&axis_y.x, &::axis_y.x, &effect->unit->matrices[0]);
    vector_normalize(&axis_y, &axis_y);
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    if (effect->variant == EFFECT_MARUB_BEAM_Y) {
        vector_scale(&offset, &axis_y, 0.5F);
        vector_add(&effect->marub_beam.ends[0], &effect->position, &offset);
        vector_scale(&offset, &axis_y, 8.0F);
        // @hack spelling: this sum puts the offset first, while the other sums
        // put it second
        vector_add(&effect->marub_beam.ends[1], &offset,
                   &effect->marub_beam.ends[0]);
    } else {
        vector_scale(&offset, &axis_x, 4.0F);
        vector_add(&effect->marub_beam.ends[0], &effect->position, &offset);
        vector_scale(&offset, &axis_x, -4.0F);
        vector_add(&effect->marub_beam.ends[1], &effect->position, &offset);
    }
    effect->marub_beam.beam_turn += effect->marub_beam.beam_turn_step;
    effect->marub_beam.end_copy_turns[0] +=
        effect->marub_beam.end_copy_turn_steps[0];
    effect->marub_beam.end_copy_turns[1] +=
        effect->marub_beam.end_copy_turn_steps[1];
}

#define EFFECT_MARUB_FLASH_SHORT_FADE_STEPS 5
#define EFFECT_MARUB_FLASH_LONG_FADE_STEPS 15

void effect_marub_flash_update(Effect *effect)
{
    float age = effect->age;
    float alpha = 1.0F - age * (1.0F / EFFECT_MARUB_FLASH_SHORT_FADE_STEPS);
    if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    float size = age * 0.35F + 1.0F;
    vector_set(&effect->marub_flash.widening_scale, size, 1.0F, size, alpha);
    age = effect->age;
    alpha = 1.0F - age * (1.0F / EFFECT_MARUB_FLASH_LONG_FADE_STEPS);
    vector_set(&effect->marub_flash.facing_copy_scale, 4.0F, 4.0F, 4.0F, alpha);
    size = age * 0.6F + 4.0F;
    effect->marub_flash.widening_facing_copy_scale.x = size;
    effect->marub_flash.widening_facing_copy_scale.z = size;
    effect->marub_flash.widening_facing_copy_scale.w = alpha;
    if (effect->age == 1) {
        Particle particle;
        particle_reset(&particle);
        particle.position.x = effect->marub_flash.burst_point.x;
        particle.position.y = effect->marub_flash.burst_point.y;
        particle.position.z = effect->marub_flash.burst_point.z;
        particle.unit = effect->unit;
        particle.node_count = EFFECT_MARUB_GROWING;
        particle.kind = EFFECT_MARUB;
        particle.model = effect->unit->model;
        particle.life = 8;
        effect_marub_emit_ahead(&particle);
    }
}

#define EFFECT_MARUB_SHRINKING_BURST_FADE_STEPS 20

// the effect ends with mesh alpha still at 0.25
void effect_marub_shrinking_burst_update(Effect *effect)
{
    float age = effect->age;
    float alpha = 1.0F - age * (1.0F / EFFECT_MARUB_SHRINKING_BURST_FADE_STEPS);
    if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    float size = 3.0F - age * 0.1F;
    effect->marub_shrinking_burst.mesh_scale.x = size;
    effect->marub_shrinking_burst.mesh_scale.y = size;
    effect->marub_shrinking_burst.mesh_scale.z = size;
    effect->marub_shrinking_burst.mesh_scale.w = alpha;
}

#define EFFECT_MARUB_PART_DRIFT_FADE_IN_STEPS 10

// throw two particles a step, each to follow a random part of the unit
void effect_marub_part_drift_update(Effect *effect)
{
    Particle particle;
    particle_reset(&particle);
    particle.life = 40;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[5]);
    particle.fall = -1e-05F;
    particle.model = effect->unit->model;
    particle.meshes = 0;
    particle.kind = EFFECT_MARUB;
    // @hack redundant: sets_states stored as particle_reset left it
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.unit = effect->unit;
    particle.follow_fade_in = EFFECT_MARUB_PART_DRIFT_FADE_IN_STEPS;
    particle.follow_fade_out = 30;
    int parts = model_part_count(effect->unit->model);
    float size = random_fraction() * 0.3F + 1.0F;
    floats4_set(&particle.vars[0].x, size, size, size, 1.0F);
    size *= 2.0F;
    floats4_set(&particle.vars[1].x, size, size, size, 1.0F);
    particle.mesh = 0x6a;
    Vector spread;
    floats4_set(&spread.x, 1.0F, 1.0F, 1.0F, 1.0F);
    for (int i = 0; i < 2; i++) {
        int part = rand() % parts;
        // @hack redundant: position zeroed again on each pass
        particle.position.x = particle.position.y = particle.position.z = 0.0F;
        particle.velocity_scale = particle.position;
        // @hack redundant: zero, copied into velocity_scale again below
        Vector zero = particle.position;
        Vector drift;
        drift.x = (random_fraction() - 0.5F) * 0.04F;
        drift.y = 0.0F;
        drift.z = (random_fraction() - 0.5F) * 0.04F;
        vector_normalize(&drift, &drift);
        vector_scale(&drift, &drift, 0.0025F);
        // @hack redundant: both arms make the same copy
        if (part < 2) {
            vector_copy3(&particle.velocity, &drift);
        } else {
            vector_copy3(&particle.velocity, &drift);
        }
        particle.part = part;
        vector_copy3(&particle.velocity_scale, &zero);
        particle.velocity_scale.x = random_fraction() * 0.2F - 0.1F;
        particle.velocity_scale.y = random_fraction() * 0.2F - 0.1F;
        particle.velocity_scale.z = random_fraction() * 0.2F - 0.1F;
        particle_emit(follow_part_particles, &particle, &spread.x);
    }
}

void effect_aruma_update(Effect *effect)
{
    switch (effect->variant) {
    case EFFECT_ARUMA_BALL:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL:
        effect_aruma_ball_update(effect);
        break;
    case EFFECT_ARUMA_LASER:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER:
        effect_aruma_laser_update(effect);
        break;
    case EFFECT_ARUMA_MARIO:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO:
        effect_aruma_mario_update(effect);
        break;
    case EFFECT_ARUMA_MARIO_HOLD:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO_HOLD:
        effect_aruma_mario_hold_update(effect);
        break;
    case EFFECT_ARUMA_LONG_GLOW:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LONG_GLOW:
        effect_aruma_long_glow_update(effect);
        break;
    case EFFECT_ARUMA_SHORT_GLOW:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_SHORT_GLOW:
        effect_aruma_short_glow_update(effect);
        break;
    case EFFECT_ARUMA_BALL_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST:
        effect_aruma_ball_burst_update(effect);
        break;
    case EFFECT_ARUMA_LASER_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST:
        effect_aruma_laser_burst_update(effect);
        break;
    }
}

#define EFFECT_ARUMA_BALL_LAUNCH_ARUMA_SOUND                                   \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUMA, 0x1a) |               \
     SOUND_CUT_BY_HIT)
#define EFFECT_ARUMA_BALL_LAUNCH_ARUB_SOUND                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUB, 0x1a) |                \
     SOUND_CUT_BY_HIT)
#define EFFECT_ARUMA_BALL_LAUNCH_S_ARU_SOUND                                   \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_ARU, 0x26) |               \
     SOUND_CUT_BY_HIT)
#define EFFECT_ARUMA_BURST_ARUMA_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUMA, 0x2a)
#define EFFECT_ARUMA_BURST_ARUB_SOUND                                          \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUB, 0x2a)
#define EFFECT_ARUMA_BURST_S_ARU_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_ARU, 0x2c)

// the unit is an item, launched as it enters move 1. it bursts in move 2
void effect_aruma_ball_update(Effect *effect)
{
    // @hack spelling: after the first copy, the reads use effect->unit
    // rather than unit
    Unit *unit = effect->unit;
    if (unit_begins_move(unit, 1)) {
        vector_copy3((Vector *)effect->aruma_ball.launch_point,
                     &unit->positions[0]);
        effect->aruma_ball_words.launch_age = effect->age;
        unsigned short kind = effect->other->kind;
        if (kind == CHAR_ARUMA) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BALL_LAUNCH_ARUMA_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else if (kind == CHAR_ARUB) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BALL_LAUNCH_ARUB_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BALL_LAUNCH_S_ARU_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
    }
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    effect->aruma_ball.pulse_alpha =
        pulse(effect->age, 255, 100, 2) * (EFFECT_ARUMA_PULSE_PEAK / 255.0F);
    if (effect->unit->move == 2) {
        // @hack spelling: each case starts the burst separately
        int burst_variant;
        switch (effect->variant) {
        case EFFECT_ARUMA_BALL:
            burst_variant = EFFECT_ARUMA_BALL_BURST;
            effect_start(EFFECT_ARUMA, effect->unit, &burst_variant, 0);
            break;
        case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL:
            burst_variant = EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST;
            effect_start(EFFECT_ARUMA, effect->unit, &burst_variant, 0);
            break;
        }
        unsigned short kind = effect->other->kind;
        if (kind == CHAR_ARUMA) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_ARUMA_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else if (kind == CHAR_ARUB) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_ARUB_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_S_ARU_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
        effect_release(effect);
    }
}

// the unit is an item, which bursts in move 2
void effect_aruma_laser_update(Effect *effect)
{
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    effect->aruma_laser.pulse_alpha =
        pulse(effect->age, 255, 100, 2) * (EFFECT_ARUMA_PULSE_PEAK / 255.0F);
    if (effect->unit->move == 2) {
        // @hack redundant: the trail is let go before unit_trail_end below,
        // which could end it alone
        unit_trail_set(EFFECT_BAND_TRAIL, effect->unit, TRAIL_SET_LET_GO, 0);
        unit_trail_end(effect->unit, TRAIL_BANDS);
        // @hack spelling: each case starts the burst separately
        int burst_variant;
        switch (effect->variant) {
        case EFFECT_ARUMA_LASER:
            burst_variant = EFFECT_ARUMA_LASER_BURST;
            effect_start(EFFECT_ARUMA, effect->unit, &burst_variant, 0);
            break;
        case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER:
            burst_variant = EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST;
            effect_start(EFFECT_ARUMA, effect->unit, &burst_variant, 0);
            break;
        }
        unsigned short kind = effect->other->kind;
        if (kind == CHAR_ARUMA) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_ARUMA_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else if (kind == CHAR_ARUB) {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_ARUB_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else {
            effect_sound(EFFECT_ARUMA, EFFECT_ARUMA_BURST_S_ARU_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
        effect_release(effect);
    }
}

void effect_aruma_ball_burst_update(Effect *effect)
{
    effect_aruma_emit_burst(effect->unit, effect->other, effect->variant);
}

// @hack link: this repeats effect_aruma_ball_burst_update, so one function
// could serve both. the copy keeps the two cases of effect_aruma_update apart
void effect_aruma_laser_burst_update(Effect *effect)
{
    effect_aruma_emit_burst(effect->unit, effect->other, effect->variant);
}

// the still and animated meshes widen from move 5 on. leaving that move starts
// a fade that can push both alphas below zero
void effect_aruma_mario_update(Effect *effect)
{
    unsigned short age = effect->age;
    if (age < 20) {
        if (age < 10) {
            effect->aruma_mario.facing_scale.x = age * 0.08F;
        } else {
            effect->aruma_mario.facing_scale.w = 1.0F - (age - 10) * 0.1F;
        }
    }
    if (age < 5) {
        effect->aruma_mario.still_mesh_scale.w = age * 0.2F;
    }
    if (age > 10) {
        int past = age - 10;
        if (past < 10) {
            effect->aruma_mario.animated_scale.w = past * 0.1F;
        }
    }
    if (effect->unit->move == 5) {
        effect->aruma_mario_words.fade_out_age = age;
    }
    if (effect->aruma_mario_words.fade_out_age) {
        float faded = (age - effect->aruma_mario_words.fade_out_age) * 0.1F;
        effect->aruma_mario.still_mesh_scale.w = 1.0F - faded;
        effect->aruma_mario.animated_scale.w = 1.0F - faded;
        effect->aruma_mario.still_mesh_scale.x += 0.05F;
        effect->aruma_mario.still_mesh_scale.z += 0.05F;
        effect->aruma_mario.animated_scale.x += 0.05F;
        effect->aruma_mario.animated_scale.z += 0.05F;
    }
}

#define EFFECT_ARUMA_FADE_OUT_STEPS 10

static inline void effect_aruma_fade_out_start(Effect *effect)
{
    effect->life = EFFECT_ARUMA_FADE_OUT_STEPS;
    effect->age = 0;
    effect->aruma_mario_hold_words.fading_out = 1;
}

// follow player part 2 until motion 0x20d4 reaches the fade step or other
// leaves motions 0x190, 0x191 and 0x193. then fade in place
void effect_aruma_mario_hold_update(Effect *effect)
{
    if (effect->aruma_mario_hold_words.fading_out == 0) {
        vector_copy3(&effect->position, &units[0].points[2]);
        // @hack spelling: the two branches repeat the test with different step
        // thresholds
        if (effect->variant != EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO_HOLD) {
            if ((units[0].motion == 0x20d4 && unit_move_steps_at(0) == 190) ||
                (effect->other->motion != 0x190 &&
                 effect->other->motion != 0x191 &&
                 effect->other->motion != 0x193)) {
                effect_aruma_fade_out_start(effect);
            }
        } else {
            if ((units[0].motion == 0x20d4 && unit_move_steps_at(0) == 60) ||
                (effect->other->motion != 0x190 &&
                 effect->other->motion != 0x191 &&
                 effect->other->motion != 0x193)) {
                effect_aruma_fade_out_start(effect);
            }
        }
        if (effect->age < 30) {
            effect->aruma_mario_hold.first_pair_scale.w += 0.05F;
            effect->aruma_mario_hold.second_pair_scale.w += 0.05F;
            if (effect->age >= 10) {
                effect->aruma_mario_hold.facing_pair_scale.w += 0.05F;
            }
            LEVEL_CLAMP(effect->aruma_mario_hold.first_pair_scale.w);
            LEVEL_CLAMP(effect->aruma_mario_hold.second_pair_scale.w);
            LEVEL_CLAMP(effect->aruma_mario_hold.facing_pair_scale.w);
        }
    }
    if (effect->aruma_mario_hold_words.fading_out != 0) {
        effect->aruma_mario_hold.first_pair_scale.w -= 0.1F;
        effect->aruma_mario_hold.second_pair_scale.w -= 0.1F;
        effect->aruma_mario_hold.facing_pair_scale.w -= 0.2F;
        LEVEL_CLAMP(effect->aruma_mario_hold.first_pair_scale.w);
        LEVEL_CLAMP(effect->aruma_mario_hold.second_pair_scale.w);
        LEVEL_CLAMP(effect->aruma_mario_hold.facing_pair_scale.w);
        effect->aruma_mario_hold.first_pair_scale.x += 0.5F;
        effect->aruma_mario_hold.first_pair_scale.y += 0.5F;
        effect->aruma_mario_hold.first_pair_scale.z += 0.5F;
        effect->aruma_mario_hold.second_pair_scale.x += 0.5F;
        effect->aruma_mario_hold.second_pair_scale.y += 0.5F;
        effect->aruma_mario_hold.second_pair_scale.z += 0.5F;
    }
}

// the glow fades out from fade_out_age, or from the step other leaves motions
// 0x1ae and 0x1af
void effect_aruma_long_glow_update(Effect *effect)
{
    // glow offsets from part 0. CHAR_S_ARU uses the second
    Vector offsets[2] = {{0.0F, 0.35F, 0.3F, 1.0F}, {0.0F, 0.75F, 0.3F, 1.0F}};
    // @hack spelling: build the same matrix in both branches with different
    // offsets
    if (effect->variant != EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LONG_GLOW) {
        matrix_stack_push();
        matrix_load_at(effect->unit->matrices, &effect->unit->points[0].x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 effect->unit->matrices[UNIT_OWN_MATRICES].m);
        point_transform_inline(&effect->position.x, &offsets[0].x,
                               &matrix_current);
    } else {
        matrix_stack_push();
        matrix_load_at(effect->unit->matrices, &effect->unit->points[0].x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 effect->unit->matrices[UNIT_OWN_MATRICES].m);
        point_transform_inline(&effect->position.x, &offsets[1].x,
                               &matrix_current);
    }
    matrix_pop(1);
    Unit *other = effect->other;
    // @hack redundant: a test of other's kind, whose two arms are the same
    if (other->kind != CHAR_ARUMA && other->kind != CHAR_ARUB) {
        if (effect->aruma_glow_words.cut_short == 0 && other->motion != 0x1ae &&
            other->motion != 0x1af) {
            effect->aruma_glow_words.fade_out_age = effect->age;
            effect->aruma_glow_words.cut_short = 1;
        }
    } else {
        if (effect->aruma_glow_words.cut_short == 0 && other->motion != 0x1ae &&
            other->motion != 0x1af) {
            effect->aruma_glow_words.fade_out_age = effect->age;
            effect->aruma_glow_words.cut_short = 1;
        }
    }
    if (effect->aruma_glow_words.cut_short != 1) {
        unsigned short age = effect->age;
        unsigned short opaque_at = effect->aruma_glow_words.opaque_age;
        if (age < opaque_at) {
            effect->aruma_glow.glow_alpha = (1.0F / opaque_at) * age;
        } else if (age < effect->aruma_glow_words.fade_out_age) {
            effect->aruma_glow.glow_alpha = 1.0F;
            effect->aruma_glow.glow_scale.x = effect->aruma_glow.glow_scale.z =
                (1.0F / (effect->aruma_glow_words.fade_out_age - opaque_at)) *
                    (age - opaque_at) * 0.7F +
                0.5F;
        } else {
            effect->aruma_glow.glow_alpha =
                1.0F - (1.0F / (effect->life -
                                effect->aruma_glow_words.fade_out_age)) *
                           (age - effect->aruma_glow_words.fade_out_age);
        }
    } else {
        effect->aruma_glow.glow_alpha =
            1.0F -
            (1.0F / (effect->life - effect->aruma_glow_words.fade_out_age)) *
                (effect->age - effect->aruma_glow_words.fade_out_age);
    }
}
