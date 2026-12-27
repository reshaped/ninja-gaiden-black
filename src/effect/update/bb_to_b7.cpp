// the updates of EFFECT_HITODAMA, EFFECT_KOTEI, EFFECT_SUMAU,
// EFFECT_UNAGI_BALL, EFFECT_GROUND_IMPACT, EFFECT_CHARGE_FULL,
// EFFECT_CHARGE_RISING, EFFECT_MOTES, EFFECT_HIT_RECOLOR and EFFECT_PART_SPURT

#include <math.h>
#include <stdlib.h>
#include "camera/rig.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/update.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/volume.h"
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
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// both charge effects stop tracking motion when other leaves the original
// motion
#define EFFECT_CHARGE_NO_MOTION 0xffff
// a charge's shake at every fifth step, one of CAMERA_SHAKES
#define EFFECT_CHARGE_SHAKE 26
// the age from which a charge asks for a last rumble, and the rumble's kind
#define EFFECT_CHARGE_RUMBLE_AGE 19
#define EFFECT_CHARGE_RUMBLE_KIND 0xa1
#define EFFECT_CHARGE_RUMBLE_PRIORITY 6

void effect_hitodama_pulse_update(Effect *effect);
void effect_kotei_spin_update(Effect *effect);
void effect_sumau_fire_update(Effect *effect);
void effect_sumau_ball_update(Effect *effect);
void effect_sumau_burst_update(Effect *effect);
void effect_sumau_hit_update(Effect *effect);
void effect_sumau_wave_update(Effect *effect);
void effect_sumau_pulse_update(Effect *effect);
void effect_unagi_ball_flight_update(Effect *effect);
void effect_ground_impact_rise_update(Effect *effect);

static void effect_kotei_state_1_update(Effect *effect)
{
}

void effect_hitodama_update(Effect *effect)
{
    switch (effect->hitodama_words.state) {
    case EFFECT_HITODAMA_PULSE:
        effect_hitodama_pulse_update(effect);
        break;
    case 1:
        break;
    case 2:
        break;
    default:
        effect_release(effect);
        break;
    }
}

// from the unit's EFFECT_HITODAMA_PULSE_MOVE to its EFFECT_HITODAMA_FADE_MOVE,
// the alphas pulse from 1 to 0.5 and back over four steps. they then fall, and
// the effect ends as they would reach 0
void effect_hitodama_pulse_update(Effect *effect)
{
    Unit *unit = effect->unit;
    effect->position.x = unit->position[0];
    effect->position.y = unit->position[1];
    effect->position.z = unit->position[2];
    if (effect->hitodama_words.followed_move != EFFECT_HITODAMA_PULSE_MOVE &&
        unit->move == EFFECT_HITODAMA_PULSE_MOVE) {
        effect->hitodama_words.followed_move = EFFECT_HITODAMA_PULSE_MOVE;
        effect->age = 0;
        for (int i = 0; i < 3; i++) {
            effect->hitodama.mesh_scales[i].x = 0.3F;
            effect->hitodama.mesh_scales[i].y = 0.3F;
            effect->hitodama.mesh_scales[i].z = 0.3F;
            effect->hitodama.mesh_scales[i].w = 1.0F;
        }
    }
    if (effect->hitodama_words.followed_move != EFFECT_HITODAMA_FADE_MOVE &&
        effect->unit->move == EFFECT_HITODAMA_FADE_MOVE) {
        effect->hitodama_words.followed_move = EFFECT_HITODAMA_FADE_MOVE;
        effect->life = 3;
        effect->age = 0;
        effect->hitodama.fade_start_alpha = effect->hitodama.mesh_scales[0].w;
    }
    if (effect->hitodama_words.followed_move == EFFECT_HITODAMA_PULSE_MOVE) {
        float alpha =
            cos((effect->age % 4) * (TURN_RADIANS / 4)) * 0.25F + 0.75F;
        effect->hitodama.mesh_scales[2].w = alpha;
        effect->hitodama.mesh_scales[1].w = alpha;
        effect->hitodama.mesh_scales[0].w = alpha;
    } else if (effect->hitodama_words.followed_move ==
               EFFECT_HITODAMA_FADE_MOVE) {
        float alpha =
            (4 - effect->age) * effect->hitodama.fade_start_alpha * 0.25F;
        effect->hitodama.mesh_scales[2].w = alpha;
        effect->hitodama.mesh_scales[1].w = alpha;
        effect->hitodama.mesh_scales[0].w = alpha;
    }
}

void effect_kotei_update(Effect *effect)
{
    switch (effect->kotei_words.state) {
    case EFFECT_KOTEI_SPIN:
        effect_kotei_spin_update(effect);
        break;
    case 1:
        effect_kotei_state_1_update(effect);
        break;
    }
}

// the early meshes grow for 50 steps. the sound at age 100 starts a 10-step
// fade-in for the late meshes
#define EFFECT_KOTEI_GROW_STEPS 50
#define EFFECT_KOTEI_SOUND_AGE 100
#define EFFECT_KOTEI_SHOW_STEPS 10
// begin fading when other enters this move
#define EFFECT_KOTEI_FADE_MOVE 5
// the steps over which EFFECT_KOTEI's fade falls from 1 to 0
#define EFFECT_KOTEI_FADE_STEPS 10
#define EFFECT_KOTEI_TURN (TURN_RADIANS / 120)

// once EFFECT_KOTEI_FADING, fade reaches 0 at age EFFECT_KOTEI_FADE_STEPS and
// goes on below it, as nothing here ends the effect
void effect_kotei_spin_update(Effect *effect)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.0F, 7.5F, 0.0F);
    effect->fade = 0.0F;
    matrix_load_at(&effect->other->matrices[0], effect->other->position);
    matrix_current_transform_point(&effect->position.x, &offset.x);
    if (effect->kotei_words.phase != EFFECT_KOTEI_FADING &&
        effect->other->move == EFFECT_KOTEI_FADE_MOVE) {
        effect->kotei_words.phase = EFFECT_KOTEI_FADING;
        effect->age = 0;
    }
    if (effect->kotei_words.phase == EFFECT_KOTEI_GROWING) {
        if (effect->age == EFFECT_KOTEI_SOUND_AGE) {
            effect->kotei_words.late_shown = 1;
            effect_sound(EFFECT_KOTEI, EFFECT_KOTEI_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
        if (effect->age < EFFECT_KOTEI_GROW_STEPS) {
            float grow = effect->age * (1.0F / EFFECT_KOTEI_GROW_STEPS);
            effect->kotei.first_alpha =
                (random_fraction() * 0.6F + 0.4F) * grow;
            effect->kotei.second_alpha =
                (random_fraction() * 0.6F + 0.4F) * grow;
            effect->kotei.early_scale.x = effect->kotei.early_scale.y =
                effect->kotei.early_scale.z = grow * grow * 2.5F;
        }
        effect->kotei.turn += EFFECT_KOTEI_TURN;
        effect->kotei.counter_turn -= EFFECT_KOTEI_TURN;
        if (effect->age >= EFFECT_KOTEI_SOUND_AGE) {
            effect->fade = 1.0F;
            int shown = effect->age - EFFECT_KOTEI_SOUND_AGE;
            if (shown < EFFECT_KOTEI_SHOW_STEPS) {
                effect->fade = shown * (1.0F / EFFECT_KOTEI_SHOW_STEPS);
                effect->kotei.late_scale.x = effect->kotei.late_scale.y =
                    effect->fade * 5.0F;
            }
        }
    }
    if (effect->kotei_words.phase == EFFECT_KOTEI_FADING) {
        float fade = 1.0F - effect->age * (1.0F / EFFECT_KOTEI_FADE_STEPS);
        effect->kotei.early_scale.x = effect->kotei.early_scale.y =
            effect->kotei.early_scale.z = fade * 2.5F;
        effect->fade = fade;
        effect->kotei.late_scale.x = effect->kotei.late_scale.y = fade * 5.0F;
        effect->kotei.first_alpha = (random_fraction() * 0.8F + 0.2F) * fade;
        effect->kotei.second_alpha = (random_fraction() * 0.8F + 0.2F) * fade;
    }
}

void effect_sumau_update(Effect *effect)
{
    switch (effect->sumau_words.state) {
    case EFFECT_SUMAU_FIRE:
        effect_sumau_fire_update(effect);
        break;
    case EFFECT_SUMAU_BALL:
        effect_sumau_ball_update(effect);
        break;
    case EFFECT_SUMAU_BURST:
        effect_sumau_burst_update(effect);
        break;
    case EFFECT_SUMAU_HIT:
        effect_sumau_hit_update(effect);
        break;
    case EFFECT_SUMAU_WAVE:
        effect_sumau_wave_update(effect);
        break;
    case EFFECT_SUMAU_PULSE:
        effect_sumau_pulse_update(effect);
        break;
    }
}

// the moves of its item in which a fire throws
#define EFFECT_SUMAU_THROW_MOVE_12 12
#define EFFECT_SUMAU_THROW_MOVE_15 15
// the scene in which a fire's particles live longer and its list holds more
#define EFFECT_SUMAU_LONG_SCENE 0x4b
// the fewest steps that a particle of an untimed fire lives, and the fewest in
// EFFECT_SUMAU_LONG_SCENE
#define EFFECT_SUMAU_PARTICLE_LIFE 25
#define EFFECT_SUMAU_LONG_PARTICLE_LIFE 50
// meshes_0d_particles' last_index_limit, and that in EFFECT_SUMAU_LONG_SCENE
#define EFFECT_SUMAU_LIST_LIMIT 0x80
#define EFFECT_SUMAU_LONG_LIST_LIMIT 0x100
#define EFFECT_SUMAU_SPIN (TURN_RADIANS / 24)

// emit once per step during a throwing move and for 20 steps afterward. aim
// from EFFECT_SUMAU_THROW_PART toward aim_offset. spawn about 1.2 along that
// direction from throw_offset
void effect_sumau_fire_update(Effect *effect)
{
    Vector spread = {0.2F, 0.1F, 0.2F, 0.0F};
    short fallback_life = EFFECT_SUMAU_PARTICLE_LIFE;
    Unit *other = effect->other;
    if ((other->move == EFFECT_SUMAU_THROW_MOVE_12 &&
         other->move_before != EFFECT_SUMAU_THROW_MOVE_12) ||
        (other->move == EFFECT_SUMAU_THROW_MOVE_15 &&
         other->move_before != EFFECT_SUMAU_THROW_MOVE_15)) {
        effect->sumau_fire_words.throwing = 1;
    }
    if ((other->move != EFFECT_SUMAU_THROW_MOVE_12 &&
         other->move_before == EFFECT_SUMAU_THROW_MOVE_12) ||
        (other->move != EFFECT_SUMAU_THROW_MOVE_15 &&
         other->move_before == EFFECT_SUMAU_THROW_MOVE_15)) {
        effect->life = 20;
        effect->age = 0;
        return;
    }
    // effect_release clears throwing, so a released effect returns below
    if (other->family != UNIT_ITEM || other->kind != ITEM_SG_FIRE) {
        effect_release(effect);
    }
    if (effect->sumau_fire_words.throwing != 1) {
        return;
    }
    if (scene_is_playing() && scene_current == EFFECT_SUMAU_LONG_SCENE) {
        fallback_life = EFFECT_SUMAU_LONG_PARTICLE_LIFE;
        meshes_0d_particles->last_index_limit = EFFECT_SUMAU_LONG_LIST_LIMIT;
    } else {
        meshes_0d_particles->last_index_limit = EFFECT_SUMAU_LIST_LIMIT;
    }
    short life;
    if (effect->life > 0) {
        life = effect->life - effect->age;
    } else {
        life = fallback_life;
    }
    Particle particle;
    particle_reset(&particle);
    particle.unit = effect->unit;
    particle.fall = -0.25F;
    particle.faces_camera = 1;
    particle.kind = EFFECT_SUMAU;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.mesh = 0x44;
    // @hack redundant: alpha stored as particle_reset leaves it
    particle.alpha = 1.0F;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->positions[0]);
    matrix_product(
        &matrix,
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_SUMAU_THROW_PART],
        &matrix);
    vector_copy((Vector *)&matrix.m[12],
                &effect->unit->points[EFFECT_SUMAU_THROW_PART]);
    Vector point;
    vector_copy3(&point, &effect->sumau_fire.throw_offset);
    point_transform_inline(&effect->position.x, &point.x, &matrix);
    point.x += (0.5F - random_fraction()) * 0.2F;
    point_transform_inline(&particle.position.x, &point.x, &matrix);
    point_transform_by(&point.x, &matrix, &effect->sumau_fire.aim_offset.x);
    Vector direction;
    vector_subtract(&direction, &point,
                    &effect->unit->points[EFFECT_SUMAU_THROW_PART]);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 0.25F);
    vector_copy3(&particle.velocity, &direction);
    vector_normalize(&direction, &direction);
    vector_scale(&direction, &direction, 1.2F);
    vector_add(&particle.position, &particle.position, &direction);
    particle.velocity_scale.x = 0.97F;
    particle.velocity_scale.y = 0.97F;
    particle.velocity_scale.z = 0.97F;
    particle.velocity_scale.w = 0.97F;
    particle.life = rand() % 5 + life;
    float size = random_fraction() * 0.2F + 0.8F;
    particle.size.x = size;
    particle.size.y = size;
    particle.size.z = size;
    particle.size.w = size;
    particle.angles.z = random_fraction() * TURN_RADIANS;
    particle.spin.z = (random_fraction() - 0.5F) * EFFECT_SUMAU_SPIN;
    particle_emit(meshes_0d_particles, &particle, &spread.x);
}

void effect_sumau_ball_update(Effect *effect)
{
    if (effect->sumau_ball_words.followed_move != EFFECT_SUMAU_END_MOVE &&
        effect->other->move == EFFECT_SUMAU_END_MOVE) {
        int variant = EFFECT_SUMAU_BURST;
        effect_request(EFFECT_SUMAU, effect->other, &variant, 1);
        effect_release(effect);
        return;
    }
    effect->sumau_ball_words.followed_move = effect->other->move;
    switch (effect->sumau_ball_words.followed_move) {
    case EFFECT_SUMAU_SPRAY_MOVE:
        break;
    case EFFECT_SUMAU_END_MOVE: {
        // @bug logic: only an effect started with other in
        // EFFECT_SUMAU_END_MOVE comes here, with a life of -1 as its start left
        // it. fade is then 1 + age, so the scales grow by their full size a
        // step, and the alphas pass 1
        float fade = 1.0F - (1.0F / effect->life) * effect->age;
        float scale = effect->sumau_ball.full_scale * fade;
        effect->sumau_ball.scale.x = scale;
        effect->sumau_ball.scale.y = scale;
        effect->sumau_ball.scale.z = scale;
        scale = effect->sumau_ball.full_second_scale * fade;
        effect->fade = fade;
        effect->sumau_ball.scale.w = fade;
        effect->sumau_ball.second_scale.x = scale;
        effect->sumau_ball.second_scale.y = scale;
        effect->sumau_ball.second_scale.w = fade;
        break;
    }
    default:
        return;
    }
    Particle particle;
    Vector spread;
    Vector at;
    if (effect->sumau_ball_words.followed_move == EFFECT_SUMAU_SPRAY_MOVE &&
        effect->age > 6 && effect->age < 14) {
        Vector offset = {0.0F, 2.0F, 0.6F, 1.0F};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES +
                                               EFFECT_SUMAU_THROW_PART],
                       &matrix_current);
        matrix_current_transform_point(&effect->sumau_ball.spray_point.x,
                                       &offset.x);
        Vector direction;
        vector_subtract(&direction, &effect->sumau_ball.spray_point,
                        &effect->unit->points[EFFECT_SUMAU_THROW_PART]);
        vector_normalize(&direction, &direction);
        particle_reset(&particle);
        // @hack redundant: here and in the spray below, the color, sets_states
        // and unit stores repeat what particle_reset leaves
        particle.color = OPAQUE_WHITE;
        particle.model = effect->model;
        particle.meshes = 0;
        // @bug logic: both sprays use EFFECT_UNAGI_BALL. only EFFECT_SUMAU
        // makes this mesh flicker, so the particles just fade
        particle.kind = EFFECT_UNAGI_BALL;
        particle.trail_count = 0;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.unit = 0;
        particle.fall = -0.03F;
        spread.x = 0.0F;
        spread.y = 0.0F;
        spread.z = 0.0F;
        spread.w = 0.0F;
        vector_copy3(&at, &effect->sumau_ball.spray_point);
        for (int i = 0; i < 3; i++) {
            Vector cone;
            vector_random_cone(&cone, &direction, 1.0F, DEGREES_RADIANS(50.0F));
            vector_add(&particle.position, &cone, &at);
            vector_set_length(&particle.velocity, &cone, 0.02F);
            float size = random_fraction() * 0.3F + 0.4F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = rand() % 10 + 20;
            particle.mesh = SUMAU_FLICKER_MESH;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    if (effect->sumau_ball_words.followed_move == EFFECT_SUMAU_SPRAY_MOVE) {
        particle_reset(&particle);
        particle.color = OPAQUE_WHITE;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_UNAGI_BALL;
        particle.trail_count = 0;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.unit = 0;
        particle.fall = -0.03F;
        spread.x = 0.0F;
        spread.y = 0.0F;
        spread.z = 0.0F;
        spread.w = 0.0F;
        vector_copy3(&at, &effect->other->positions[0]);
        for (int i = 0; i < 3; i++) {
            float spread_turn =
                DEGREES_RADIANS(random_fraction() * 20.0F + 50.0F);
            Vector cone;
            vector_random_cone(&cone,
                               (Vector *)&effect->other->matrices[0].m[8],
                               -1.0F, spread_turn);
            vector_add(&particle.position, &cone, &at);
            vector_set_length(&particle.velocity, &cone, 0.001F);
            float size = random_fraction() * 0.2F;
            size += 0.2F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = rand() % 10 + 20;
            particle.mesh = SUMAU_FLICKER_MESH;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}

#define EFFECT_SUMAU_RISE_SPIN (TURN_RADIANS / 160)

void effect_sumau_burst_update(Effect *effect)
{
    if (effect->age <= effect->sumau_burst_words.first_scale_steps) {
        effect->sumau_burst.first_scale.x += 0.15F;
        effect->sumau_burst.first_scale.y += 0.15F;
        effect->sumau_burst.first_scale.z += 0.15F;
        effect->sumau_burst.first_scale.w =
            1.0F -
            (1.0F / effect->sumau_burst_words.first_scale_steps) * effect->age;
    }
    if (effect->age <= effect->sumau_burst_words.flash_steps) {
        effect->sumau_burst.flash_scale.x += 0.4F;
        effect->sumau_burst.flash_scale.y += 0.4F;
        effect->sumau_burst.flash_scale.z += 0.4F;
        effect->sumau_burst.flash_scale.w =
            1.0F - (1.0F / effect->sumau_burst_words.flash_steps) * effect->age;
    }
    if (effect->age <= effect->sumau_burst_words.second_scale_steps) {
        effect->sumau_burst.second_scale.x += 0.2F;
        effect->sumau_burst.second_scale.y += 0.2F;
        effect->sumau_burst.second_scale.z += 0.2F;
        effect->sumau_burst.second_scale.w =
            1.0F -
            (1.0F / effect->sumau_burst_words.second_scale_steps) * effect->age;
    }
    Particle particle;
    particle_reset(&particle);
    particle.model = effect->model;
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.meshes = 0;
    particle.kind = EFFECT_SUMAU;
    particle.trail_count = 0;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.unit = effect->unit;
    Vector spread;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 0.0F);
    Vector at;
    vector_copy3(&at, &effect->position);
    if (effect->age < effect->sumau_burst_words.rise_end_age &&
        effect->sumau_burst_words.throws_rising != 0) {
        for (int i = 0; i < 2; i++) {
            Vector point;
            // @hack spelling: extra parentheses around the radius product
            float radius = ((rand() * (1.0F / (RAND_MAX + 1))) * 0.2F) + 0.3F;
            vector_random_hemisphere(&point, &axis_y, radius);
            vector_add(&particle.position, &point, &at);
            vector_set_length(&particle.velocity, &point, 0.01F);
            float size = (random_fraction() * 0.5F + 0.8F) * 2.0F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z = random_fraction() * EFFECT_SUMAU_RISE_SPIN;
            // @hack spelling: extra parentheses around the rise
            particle.position.y = (random_fraction() * 0.5F + 0.2F) + at.y;
            // @hack redundant: the second particle.life store replaces the
            // first, so a bare rand() covers the first draw
            particle.life = rand() % 5 + 20;
            particle.fall = -0.06F;
            particle.life = rand() % 5 + 25;
            particle.position.y += random_fraction() * 0.5F;
            particle.mesh = 0x4b;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    if (effect->age < effect->sumau_burst_words.scatter_end_age) {
        for (int i = 0; i < 5; i++) {
            Vector point;
            float radius = (rand() * (1.0F / (RAND_MAX + 1))) * 0.2F + 0.3F;
            vector_random_hemisphere(&point, &axis_y, radius);
            vector_add(&particle.position, &point, &at);
            vector_set_length(&particle.velocity, &point, 0.12F);
            float size = (random_fraction() * 0.3F + 0.8F) * 1.5F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = rand() % 10 + 20;
            particle.fall = 0.4F;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            // @hack spelling: here and in effect_sumau_hit_update, parentheses
            // wrap the TURN_RADIANS product
            particle.spin.z =
                ((random_fraction() - 0.5F) * TURN_RADIANS) * 0.01F;
            particle.mesh = rand() % 7 + 0x51;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    if (effect->age < effect->sumau_burst_words.node_throw_end_age) {
        for (int i = 0; i < 1; i++) {
            Vector point;
            float radius = (rand() * (1.0F / (RAND_MAX + 1))) * 0.2F + 0.3F;
            // unused draws here and in effect_sumau_hit_update only
            // advance rand
            random_fraction();
            vector_random_sphere(&point, radius);
            vector_add(&particle.position, &point, &at);
            random_fraction();
            random_fraction();
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.velocity.w = 1.0F;
            float size = (random_fraction() * 0.5F + 0.8F) * 2.0F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = 33;
            particle.fall = -0.1F;
            particle.mesh = SUMAU_BURST_MESH;
            particle.holds_nodes = 1;
            particle.nodes[0] = node_add(particle.model->file,
                                         &particle.model->nodes, particle.mesh);
            particle.node_count = 1;
            matrix_copy_inline(&particle.node_matrices[0], &matrix_base);
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}

// each particle starts on a sphere about the point of the player's part 2.
// the first loop throws two pairs, of meshes 0x58 and 0x4e. their speeds and
// drags are each a draw times 0. each such draw only moves rand on
void effect_sumau_hit_update(Effect *effect)
{
    Particle particle;
    particle_reset(&particle);
    particle.alpha = 0.0F;
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    spread.w = 0.0F;
    // @hack redundant: color, sets_states and unit here, and spin.z in the
    // pairs' loop, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.kind = EFFECT_SUMAU;
    particle.trail_count = 0;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.unit = 0;
    Vector at;
    vector_copy3(&at, &units[0].points[2]);
    Vector point;
    for (int i = 0; i < 2; i++) {
        float radius = (rand() * (1.0F / (RAND_MAX + 1))) * 0.2F + 0.3F;
        random_fraction();
        vector_random_sphere(&point, radius);
        vector_add(&particle.position, &point, &at);
        radius = random_fraction() * 0.0F;
        float angle = random_fraction() * TURN_RADIANS;
        // @hack type: cast sin(angle) * radius and cos(angle) * radius to float
        // before assignment
        particle.velocity.x = (float)(sin(angle) * radius);
        particle.velocity.y = random_fraction() * 0.0F;
        particle.velocity.z = (float)(cos(angle) * radius);
        float drag = -(random_fraction() * 0.0F);
        particle.velocity_scale.x = drag;
        particle.velocity_scale.y = drag;
        particle.velocity_scale.z = drag;
        particle.velocity_scale.w = 0.0F;
        float size = random_fraction() * 0.5F + 0.8F;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = size;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.life = 45;
        particle.spin.z = 0.0F;
        particle.fall = -0.01F;
        particle.mesh = 0x58;
        particle_emit(meshes_08_particles, &particle, &spread.x);
        particle.life = 15;
        particle.angles.x = TURN_RADIANS / 4;
        particle.mesh = 0x4e;
        particle_emit(meshes_08_particles, &particle, &spread.x);
        particle.angles.x = 0.0F;
    }
    for (int i = 0; i < 5; i++) {
        float radius = (rand() * (1.0F / (RAND_MAX + 1))) * 0.2F + 0.3F;
        random_fraction();
        vector_random_sphere(&point, radius);
        vector_add(&particle.position, &point, &at);
        vector_set_length(&particle.velocity, &point, 0.08F);
        float size = random_fraction() * 0.3F + 0.2F;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = size;
        particle.life = rand() % 10 + 20;
        particle.fall = 0.2F;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z = ((random_fraction() - 0.5F) * TURN_RADIANS) * 0.01F;
        particle.mesh = SUMAU_FLICKER_MESH;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

// item move that starts the glow, followed by glow and swell durations
#define EFFECT_SUMAU_GLOW_MOVE 1
#define EFFECT_SUMAU_GLOW_STEPS 10
#define EFFECT_SUMAU_SWELL_STEPS 30

void effect_sumau_wave_update(Effect *effect)
{
    Unit *other = effect->other;
    if (other->family == UNIT_NO_FAMILY) {
        effect->sumau_wave_words.unk_2 = effect->age;
    }
    if (other->move == EFFECT_SUMAU_GLOW_MOVE &&
        other->move_before != EFFECT_SUMAU_GLOW_MOVE) {
        effect->sumau_wave_words.glowing = 1;
        effect->age = 0;
    }
    if (effect->sumau_wave_words.glowing == 0) {
        return;
    }
    if (effect->age <= EFFECT_SUMAU_GLOW_STEPS && effect->age % 5 == 0) {
        int variant = EFFECT_SUMAU_PULSE;
        effect_start(EFFECT_SUMAU, other, &variant, 1);
    }
    float scale;
    if (effect->age <= EFFECT_SUMAU_GLOW_STEPS) {
        float alpha =
            level_clamp(effect->age * (1.0F / EFFECT_SUMAU_GLOW_STEPS));
        effect->sumau_wave.glow_scale.w = alpha;
        scale = alpha * 1.1F;
    } else {
        float swell = level_clamp((effect->age - EFFECT_SUMAU_GLOW_STEPS) *
                                  (1.0F / EFFECT_SUMAU_SWELL_STEPS));
        scale = swell * 1.1F + 1.5F;
        effect->sumau_wave.glow_scale.w = 1.0F;
    }
    effect->sumau_wave.glow_scale.z = scale;
    effect->sumau_wave.glow_scale.y = scale;
    effect->sumau_wave.glow_scale.x = scale;
}

void effect_sumau_pulse_update(Effect *effect)
{
    // @hack spelling: each arm copies the first scale to the second. one copy
    // after the arms covers both
    if (effect->age <= EFFECT_SUMAU_GLOW_STEPS) {
        float t = level_clamp(effect->age * (1.0F / EFFECT_SUMAU_GLOW_STEPS));
        effect->sumau_pulse.mesh_scales[0].x = t;
        effect->sumau_pulse.mesh_scales[0].z = t;
        effect->sumau_pulse.mesh_scales[0].y = t * 2.0F;
        effect->sumau_pulse.mesh_scales[0].w = t;
        vector_copy(&effect->sumau_pulse.mesh_scales[1],
                    &effect->sumau_pulse.mesh_scales[0]);
    } else {
        float t = level_clamp((effect->age - EFFECT_SUMAU_GLOW_STEPS) *
                              (1.0F / EFFECT_SUMAU_SWELL_STEPS));
        effect->sumau_pulse.mesh_scales[0].x = t + 1.0F;
        effect->sumau_pulse.mesh_scales[0].z = t + 1.0F;
        effect->sumau_pulse.mesh_scales[0].y = t + 2.0F;
        effect->sumau_pulse.mesh_scales[0].w = 1.0F - t;
        vector_copy(&effect->sumau_pulse.mesh_scales[1],
                    &effect->sumau_pulse.mesh_scales[0]);
    }
}

void effect_unagi_ball_update(Effect *effect)
{
    switch (effect->unagi_ball_words.state) {
    case EFFECT_UNAGI_BALL_FLIGHT:
        effect_unagi_ball_flight_update(effect);
        return;
    case EFFECT_UNAGI_BALL_HIT:
        return;
    case 2:
        return;
    default:
        effect_release(effect);
        return;
    }
}

// a growing ball asks for an EFFECT_UNAGI_BALL_HIT in each step that a contact
// pair of its item comes into use
void effect_unagi_ball_flight_update(Effect *effect)
{
    if (effect->unagi_ball_words.item_move != EFFECT_UNAGI_BALL_BURST_MOVE &&
        effect->other->move == EFFECT_UNAGI_BALL_BURST_MOVE) {
        effect->age = 0;
        effect->life = 12;
        effect->unagi_ball_words.item_move = EFFECT_UNAGI_BALL_BURST_MOVE;
    }
    switch (effect->unagi_ball_words.item_move) {
    case EFFECT_UNAGI_BALL_GROW_MOVE: {
        effect->unagi_ball.ball_scale.x += 0.13F;
        effect->unagi_ball.ball_scale.x = effect->unagi_ball.ball_scale.x > 1.8F
                                              ? 1.8F
                                              : effect->unagi_ball.ball_scale.x;
        effect->unagi_ball.ball_scale.x = effect->unagi_ball.ball_scale.x < 0.0F
                                              ? 0.0F
                                              : effect->unagi_ball.ball_scale.x;
        effect->unagi_ball.ball_scale.z = effect->unagi_ball.ball_scale.x;
        effect->unagi_ball.ball_scale.y = effect->unagi_ball.ball_scale.x;
        effect->unagi_ball.throw_scale.x += 0.24F;
        effect->unagi_ball.throw_scale.y += 0.24F;
        effect->unagi_ball.grown_ball_scale = effect->unagi_ball.ball_scale.x;
        effect->unagi_ball.grown_throw_scale = effect->unagi_ball.throw_scale.x;
        Unit *other = effect->other;
        for (int i = 0; i < CONTACT_PAIRS; i++) {
            if (other->contacts[0].pairs[i].used &&
                !other->contacts[1].pairs[i].used) {
                int variant = EFFECT_UNAGI_BALL_HIT;
                effect_request(EFFECT_UNAGI_BALL, other, &variant, 1);
                break;
            }
        }
        break;
    }
    case EFFECT_UNAGI_BALL_BURST_MOVE: {
        // @bug logic: starting during EFFECT_UNAGI_BALL_BURST_MOVE skips the
        // change to life 12. with life still -1, fade becomes 1 + age. both
        // scales grow indefinitely and alpha exceeds 1
        float fade = 1.0F - (1.0F / effect->life) * effect->age;
        float grow = effect->unagi_ball.ball_scale.x + 0.32F;
        effect->unagi_ball.ball_scale.x = grow;
        effect->unagi_ball.ball_scale.y = grow;
        effect->unagi_ball.ball_scale.z = grow;
        float scale = effect->unagi_ball.grown_throw_scale * fade;
        effect->fade = fade;
        effect->unagi_ball.ball_scale.w = fade;
        effect->unagi_ball.throw_scale.x = scale;
        effect->unagi_ball.throw_scale.y = scale;
        effect->unagi_ball.throw_scale.w = fade;
        return;
    }
    }
    Particle particle;
    Vector spread;
    Vector at;
    if (effect->age < 10) {
        Vector offset = {0.0F, 0.0F, 0.0F, 1.0F};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES +
                                               EFFECT_UNAGI_BALL_THROW_PART],
                       &matrix_current);
        matrix_current_transform_point(&effect->unagi_ball.throw_point.x,
                                       &offset.x);
        particle_reset(&particle);
        particle.fall = -0.03F;
        // @hack redundant: here and in the circle's throws below, the color,
        // sets_states and unit stores repeat what particle_reset leaves
        particle.color = OPAQUE_WHITE;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_UNAGI_BALL;
        particle.trail_count = 0;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.unit = 0;
        spread.x = 0.0F;
        spread.y = 0.0F;
        spread.z = 0.0F;
        spread.w = 0.0F;
        vector_copy3(&at, &effect->unagi_ball.throw_point);
        for (int i = 0; i < 3; i++) {
            Vector cone;
            vector_random_cone(&cone,
                               (Vector *)&effect->other->matrices[0].m[8], 1.0F,
                               DEGREES_RADIANS(50.0F));
            vector_add(&particle.position, &cone, &at);
            vector_set_length(&particle.velocity, &cone, 0.02F);
            float size = random_fraction() * 0.2F;
            size += 0.2F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = rand() % 10 + 20;
            particle.mesh = 0x2c;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
    if (effect->unagi_ball_words.item_move == EFFECT_UNAGI_BALL_GROW_MOVE) {
        particle_reset(&particle);
        particle.color = OPAQUE_WHITE;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_UNAGI_BALL;
        particle.trail_count = 0;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.unit = 0;
        particle.fall = -0.03F;
        spread.x = 0.0F;
        spread.y = 0.0F;
        spread.z = 0.0F;
        spread.w = 0.0F;
        vector_copy3(&at, &effect->other->positions[0]);
        for (int i = 0; i < 3; i++) {
            // this draw only moves rand on. an EFFECT_SUMAU_BALL draws its
            // cone's spread here
            random_fraction();
            Vector circle;
            vector_random_circle(&circle,
                                 (Vector *)&effect->other->matrices[0].m[8],
                                 effect->unagi_ball.ball_scale.x * 0.7F);
            vector_add(&particle.position, &circle, &at);
            vector_set_length(&particle.velocity, &circle, 0.001F);
            float size = random_fraction() * 0.2F;
            size += 0.2F;
            particle.size.x = size;
            particle.size.y = size;
            particle.size.z = size;
            particle.size.w = size;
            particle.life = rand() % 10 + 20;
            particle.mesh = 0x2c;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}

void effect_ground_impact_update(Effect *effect)
{
    // @hack redundant: volumes_kind_at, whose answer nothing reads
    volumes_kind_at(&effect->position.x, 0, 0, 0, 0);
    if (effect->ground_impact_words.variant == EFFECT_GROUND_IMPACT_RISE) {
        effect_ground_impact_rise_update(effect);
    }
}

// the last of the meshes EFFECT_GROUND_IMPACT steps through
#define EFFECT_GROUND_IMPACT_LAST_FRAME 0x2b

void effect_ground_impact_rise_update(Effect *effect)
{
    if (effect->age == 1) {
        Particle particle;
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.kind = EFFECT_FUSE_SPARKS;
        effect_beam_burst_emit_pair(&particle, effect->unit);
    }
    if (effect->age % effect->ground_impact_words.steps_per_mesh == 0) {
        if (++effect->frame > EFFECT_GROUND_IMPACT_LAST_FRAME) {
            effect->frame = EFFECT_GROUND_IMPACT_LAST_FRAME;
        }
    }
    float share = 1.0F / effect->life;
    effect->ground_impact.mesh_scale.x += share * 0.35F;
    effect->ground_impact.mesh_scale.y += share * 0.3F;
    if (effect->age > 10) {
        float rise = random_fraction() * 0.01F;
        float sixth = effect->age * (1.0F / 6.0F);
        effect->ground_impact.mesh_point.y += sixth * 0.001F + rise;
    }
}

// the shake of an EFFECT_CHARGE_FULL's burst, one of CAMERA_SHAKES
#define EFFECT_CHARGE_FULL_BURST_SHAKE 23
#define EFFECT_CHARGE_FULL_BURST_RUMBLE_KIND 0x31

#define EFFECT_CHARGE_BURST_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_RYU, 0x36)

// other is a CHAR_RYU, and unit the item it carries. variant is the motion
// other had as the effect began. once other leaves it, the next step's request
// ends every EFFECT_CHARGE_FULL on other, this one among them
void effect_charge_full_update(Effect *effect)
{
    if (effect->variant != EFFECT_CHARGE_NO_MOTION) {
        if (effect->other->motion != effect->variant) {
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            effect->age = 0;
            effect->life = EFFECT_CHARGE_OVERLAY_FADE;
            effect->variant = EFFECT_CHARGE_NO_MOTION;
            return;
        }
    } else if (effect->life - 1 >= effect->age) {
        effect_request(EFFECT_CHARGE_FULL, effect->other, 0, 0);
    }
    if (effect->age > 0 && effect->age % 5 == 0) {
        int pattern = EFFECT_STREAKS_CHARGE_FULL;
        camera_rig_shake_at(camera_system.current, EFFECT_CHARGE_SHAKE,
                            effect->unit->position);
        // @hack spelling: both charge updates use separate requests to switch
        // the streaks on and off
        if (effect->charge_words.pattern_on != 0) {
            effect_request(EFFECT_STREAKS, effect->unit, &pattern, 0);
        } else {
            effect_request(EFFECT_STREAKS, effect->unit, &pattern, 1);
        }
        effect->charge_words.pattern_on ^= 1;
        if (effect->charge_words.burst_pending != 0) {
            int light_preset = EFFECT_LIGHT_PRESET_ORANGE;
            effect_request(EFFECT_POINT_LIGHT, effect->other, &light_preset, 1);
            int impact_variant = EFFECT_IMPACT_FAINT_RISE;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_FULL_CROSSED;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_FULL_TILTED;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_FULL_FLAT;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_LONG_FLASH_DISTORTED;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_FACING_FLASH;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            effect_sound(0, EFFECT_CHARGE_BURST_SOUND,
                         &effect->other->points[0], 0, 0);
            effect_sound(0, EFFECT_CHARGE_SOUND, &effect->other->points[0], 0,
                         0);
            camera_rig_shake_at(camera_system.current,
                                EFFECT_CHARGE_FULL_BURST_SHAKE,
                                effect->unit->position);
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            effect->charge_words.burst_pending = 0;
            rumble_request_set(
                player_pads[0], EFFECT_CHARGE_FULL_BURST_RUMBLE_KIND,
                EFFECT_CHARGE_RUMBLE_PRIORITY, RUMBLE_NO_OWNER, 0);
            impact_variant = EFFECT_IMPACT_HOLD_EFFECTS;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
        }
    }
    if (effect->charge_words.rumble_pending != 0 &&
        effect->age >= EFFECT_CHARGE_RUMBLE_AGE) {
        rumble_request_set(player_pads[0], EFFECT_CHARGE_RUMBLE_KIND,
                           EFFECT_CHARGE_RUMBLE_PRIORITY, RUMBLE_NO_OWNER, 0);
        effect->charge_words.rumble_pending = 0;
    }
}

// the shake of an EFFECT_CHARGE_RISING's burst, one of CAMERA_SHAKES
#define EFFECT_CHARGE_RISING_BURST_SHAKE 21
#define EFFECT_CHARGE_RISING_BURST_RUMBLE_KIND 0x8b

void effect_charge_rising_update(Effect *effect)
{
    if (effect->variant != EFFECT_CHARGE_NO_MOTION) {
        if (effect->other->motion != effect->variant) {
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            effect->age = 0;
            effect->life = EFFECT_CHARGE_OVERLAY_FADE;
            effect->variant = EFFECT_CHARGE_NO_MOTION;
            return;
        }
    } else if (effect->life - 1 >= effect->age) {
        // @bug logic: this stops full charge effects on other. the rising
        // charge runs for the rest of its fade, so it can still shake the
        // camera and trigger a burst
        effect_request(EFFECT_CHARGE_FULL, effect->other, 0, 0);
    }
    if (effect->age > 0 && effect->age % 5 == 0) {
        int pattern = EFFECT_STREAKS_CHARGE_RISING;
        camera_rig_shake_at(camera_system.current, EFFECT_CHARGE_SHAKE,
                            effect->unit->position);
        if (effect->charge_words.pattern_on != 0) {
            effect_request(EFFECT_STREAKS, effect->unit, &pattern, 0);
        } else {
            effect_request(EFFECT_STREAKS, effect->unit, &pattern, 1);
        }
        effect->charge_words.pattern_on ^= 1;
        if (effect->charge_words.burst_pending != 0) {
            int impact_variant = EFFECT_IMPACT_FAINT_RISE;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_CHARGE_CROSSED;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            impact_variant = EFFECT_IMPACT_CHARGE_TILTED;
            effect_request(EFFECT_IMPACT, effect->other, &impact_variant, 1);
            effect_request(EFFECT_SHADE_FLASH, effect->other, 0, 1);
            effect_sound(0, EFFECT_CHARGE_BURST_SOUND,
                         &effect->other->points[0], 0, 0);
            effect_sound(0, EFFECT_CHARGE_SOUND, &effect->other->points[0], 0,
                         0);
            camera_rig_shake_at(camera_system.current,
                                EFFECT_CHARGE_RISING_BURST_SHAKE,
                                effect->unit->position);
            int light_preset = EFFECT_LIGHT_PRESET_BLUE;
            effect_request(EFFECT_POINT_LIGHT, effect->other, &light_preset, 1);
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            effect->charge_words.burst_pending = 0;
            rumble_request_set(
                player_pads[0], EFFECT_CHARGE_RISING_BURST_RUMBLE_KIND,
                EFFECT_CHARGE_RUMBLE_PRIORITY, RUMBLE_NO_OWNER, 0);
        }
    }
    if (effect->charge_words.rumble_pending != 0 &&
        effect->age >= EFFECT_CHARGE_RUMBLE_AGE) {
        rumble_request_set(player_pads[0], EFFECT_CHARGE_RUMBLE_KIND,
                           EFFECT_CHARGE_RUMBLE_PRIORITY, RUMBLE_NO_OWNER, 0);
        effect->charge_words.rumble_pending = 0;
    }
}

#define EFFECT_MOTES_SPIN (TURN_RADIANS / 3600)

void effect_motes_update(Effect *effect)
{
    float speed;
    float base_size;
    unsigned short every;
    unsigned short life;
    vector_copy3(&effect->position, &effect->unit->positions[0]);
    switch (effect->motes_words.state) {
    case EFFECT_MOTES_SPARSE:
        speed = 0.002F;
        base_size = 0.2F;
        every = 16;
        life = 120;
        break;
    default:
        speed = 0.0025F;
        base_size = 0.25F;
        every = 12;
        life = 160;
        break;
    }
    if (rand() % every != 0) {
        return;
    }
    if (effect->life >= 0) {
        return;
    }
    Vector drift;
    Vector spread;
    Particle particle;
    particle_reset(&particle);
    meshes_08_particles->step = particle_step;
    particle.fall = -0.004F;
    particle.buffered = 1;
    particle.life = life;
    // @hack redundant: color, sets_states and size.w stored as particle_reset
    // leaves them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.kind = EFFECT_MOTES;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.fades_near = 0;
    particle.alpha = 0.0F;
    particle.mesh = rand() % 2 + 0x81;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_copy3(&particle.position, &effect->unit->positions[0]);
    particle.position.x += random_fraction() * 0.2F - 0.1F;
    particle.position.y += random_fraction() * 0.2F - 0.1F;
    particle.position.z += random_fraction() * 0.2F - 0.1F;
    drift.x = (random_fraction() - 0.5F) * 0.04F;
    drift.y = 0.0F;
    drift.z = (random_fraction() - 0.5F) * 0.04F;
    vector_set_length(&drift, &drift, speed);
    particle.velocity.x = drift.x;
    particle.velocity.y = drift.y;
    particle.velocity.z = drift.z;
    particle.velocity.w = speed;
    float size = random_fraction() * 0.1F + base_size;
    particle.size.x = size;
    particle.size.y = size;
    particle.size.z = size;
    particle.size.w = 0.0F;
    particle.angles.z = random_fraction() * TURN_RADIANS;
    particle.spin.z = EFFECT_MOTES_SPIN;
    particle_emit(meshes_08_particles, &particle, &spread.x);
}

void effect_hit_recolor_update(Effect *effect)
{
    if (effect->age == effect->hit_recolor_words.fade_there_steps) {
        if (!effect->unit) {
            effect_release(effect);
        } else if (effect->unit->family == UNIT_NO_FAMILY) {
            effect_release(effect);
        }
    }
}

void effect_part_spurt_update(Effect *effect)
{
    if (effect->part_spurt_words.state != 0) {
        return;
    }
    unsigned short level = effect->unit->kind == CHAR_S_ARM ? 3 : 1;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES +
                                           effect->part_spurt_words.part],
                   &matrix_current);
    floats3_copy(&effect->part_spurt.part_point.x, &matrix_current.m[12]);
    effect_part_spurt_emit(&effect->part_spurt.part_point, effect->unit,
                           &effect->part_spurt.throw_velocity, level, 0);
}
