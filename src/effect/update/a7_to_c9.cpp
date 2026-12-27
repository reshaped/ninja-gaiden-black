// the updates of EFFECT_WEAPON_SPARKS, EFFECT_PULSING_SPURT, EFFECT_SWAT,
// EFFECT_ARMY, EFFECT_UFO, EFFECT_TANK, EFFECT_HELI and EFFECT_TRUCK_SHOT

#include <math.h>
#include <stdlib.h>
#include "actor/actor.h"
#include "camera/view.h"
#include "character/defeat.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the item moves that EFFECT_ARMY, EFFECT_SWAT and EFFECT_TRUCK_SHOT act on
#define EMIT_MOVE 1
#define BURST_MOVE 2

// divide chain or front jet travel by EFFECT_TANK_FULL_MOVE to get strength.
// suppress emission below EFFECT_TANK_WEAK
#define EFFECT_TANK_FULL_MOVE 0.13F
#define EFFECT_TANK_WEAK 0.04F

void effect_swat_flight_update(Effect *effect);
void effect_swat_flash_update(Effect *effect);
void effect_swat_spurt_update(Effect *effect);
void effect_swat_stick_update(Effect *effect);
void effect_swat_ball_update(Effect *effect);
void effect_army_gun_smoke_update(Effect *effect);
void effect_tank_chain_jets_update(Effect *effect);
void effect_tank_front_jets_update(Effect *effect);
void effect_tank_rear_jets_update(Effect *effect);
void effect_tank_shell_update(Effect *effect);
void effect_truck_shot_flight_update(Effect *effect);
void effect_truck_shot_burst_update(Effect *effect);

// point local z away from the camera and move the unit one unit along z
//
// @hack link: __forceinline keeps all three calls inline in
// effect_tank_shell_update
static __forceinline void effect_tank_unit_face_away(Effect *effect)
{
    Vector toward;
    Vector ahead;
    float turn;
    float tilt;
    vector_set(&ahead, 0.0F, 0.0F, 1.0F, 1.0F);
    vector_subtract(&toward, &effect->unit->positions[0], &camera.position);
    vector_normalize(&toward, &toward);
    vector_turn_and_tilt(&ahead, &toward, &tilt, &turn);
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_copy_inline(&effect->unit->matrices[0], &matrix_current);
    vector_add(&effect->unit->positions[0], &effect->unit->positions[0],
               &toward);
}

static inline void effect_tank_unit_take(Effect *effect)
{
    actor_take(effect->unit, 0x8030, 0, 0, 0);
}

// other is the character the start was given. the effect's unit is the item
// other carries in slot 0 of its info
void effect_weapon_sparks_update(Effect *effect)
{
    Vector spread;
    Vector cone;
    Vector color;
    PointLight light;
    Particle particle;
    Vector forward = {0.01F, 0.0F, 0.3F, 1.0F};
    Vector backward = {-0.04F, 0.0F, -0.05F, 1.0F};
    // the pulse falls to 200 / 255 of effect->color and back over 6 steps
    vector_scale(&color, &effect->color,
                 float_round(ABS(effect->age % 6 - 3) * (55.0F / 3) + 200.0F) *
                     (1.0F / 255.0F));
    effect_light_set_color(effect->light, color.x, color.y, color.z);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                   &matrix_current);
    unsigned short kind = effect->unit->kind;
    if (kind == ITEM_NCHAK || kind == ITEM_FLAIL || kind == ITEM_E_NCHAK ||
        kind == ITEM_E_FLAIL || kind == ITEM_E_FLAIL2) {
        matrix_current_transform_point(&effect->position.x, &backward.x);
    } else {
        matrix_current_transform_point(&effect->position.x, &forward.x);
    }
    vector_scale(&color, &effect->color, random_fraction());
    // @hack spelling: attenuation, range, priority and group are stored before
    // position and color, out of field order
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.15F;
    light.attenuation[2] = 0.05F;
    light.range = 2.0F;
    light.priority = 1;
    light.group = 1;
    light.position[0] = effect->position.x;
    light.position[1] = effect->position.y;
    light.position[2] = effect->position.z;
    light.color[0] = color.x;
    light.color[1] = color.y;
    light.color[2] = color.z;
    // @bug logic: effect_light_set overwrites the pulse set by
    // effect_light_set_color. only the random colour shows
    effect_light_set(effect->light, &light);
    particle_reset(&particle);
    vector_copy3(&particle.position, &effect->position);
    particle.kind = EFFECT_WEAPON_SPARKS;
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    particle.life = 20;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = 1.2F;
    particle.trail_count = 4;
    // @hack redundant: bounce stored as particle_reset leaves it
    particle.bounce = 0.0F;
    particle.model = weapon_spark_strips->model;
    particle.meshes = weapon_spark_strips->meshes;
    for (int i = 0; i < particle.trail_count; i++) {
        vector_copy3(&particle.trail[i], &particle.position);
    }
    for (int i = 0; i < 2; i++) {
        vector_random_cone(&cone, &axis_y, 1.0F, TURN_RADIANS / 8);
        vector_scale(&particle.velocity, &cone, 0.1F);
        particle_emit(weapon_spark_strips, &particle, &spread.x);
    }
}

void effect_pulsing_spurt_update(Effect *effect)
{
    if (effect->pulsing_spurt_words.state != 0) {
        return;
    }
    Vector near_offset = {0.0F, 0.383F, 0.02F, 1.0F};
    Vector far_offset = {0.0F, 0.683F, 0.32F, 1.0F};
    if (effect->age % 20 == 0) {
        effect->pulsing_spurt_words.throwing ^= 1;
    }
    if (!effect->pulsing_spurt_words.throwing) {
        return;
    }
    float turn = (rand() / (RAND_MAX + 1.0F) - 0.5F) * HALF_TURN_RADIANS;
    matrix_load_at(&effect->unit->matrices[0], &effect->unit->positions[0].x);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 2],
                   &matrix_current);
    matrix_rotate_y_radians(turn);
    Vector near;
    point_transform_inline(&near.x, &near_offset.x, &matrix_current);
    Vector far;
    point_transform_inline(&far.x, &far_offset.x, &matrix_current);
    Vector velocity;
    vector_subtract(&velocity, &far, &near);
    vector_normalize(&velocity, &velocity);
    vector_scale(&velocity, &velocity, 0.175F);
    Vector facing;
    vector_subtract(&facing, &camera.position, &camera.target);
    effect_blood_emit_facing(&velocity, &facing, &units[0], &far);
}

void effect_swat_update(Effect *effect)
{
    switch (effect->swat_words.state) {
    case EFFECT_SWAT_FLIGHT:
        effect_swat_flight_update(effect);
        break;
    case EFFECT_SWAT_FLASH:
        effect_swat_flash_update(effect);
        break;
    case EFFECT_SWAT_SPURT:
        effect_swat_spurt_update(effect);
        break;
    case EFFECT_SWAT_STICK:
        effect_swat_stick_update(effect);
        break;
    case EFFECT_SWAT_BALL:
        effect_swat_ball_update(effect);
        break;
    }
}

// the effect's unit is an item. other is the first ITEM_GRENADE or ITEM_M_GRE
// in the slots of that item's carrier or owner
void effect_swat_flight_update(Effect *effect)
{
    Vector origin = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector forward = {0.0F, 0.0F, 0.1F, 0.0F};
    if (effect->unit->move != EMIT_MOVE) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->other;
    particle.kind = EFFECT_SWAT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x4d;
    particle.trail_count = 0;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.life = 30;
    particle.fall = -0.001F;
    float size = random_fraction() * 0.5F + 0.8F;
    vector_set(&particle.size, size, size, size, size);
    Vector spread = {0.0F, 0.0F, 0.5F, 1.0F};
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    Vector position;
    Vector point;
    matrix_transform_point(&matrix_current, &position.x, &origin.x);
    matrix_transform_point(&matrix_current, &point.x, &forward.x);
    matrix_pop(1);
    Vector direction;
    vector_subtract(&direction, &point, &position);
    vector_normalize(&direction, &direction);
    vector_copy3(&particle.position, &position);
    {
        Vector velocity;
        vector_scale(&velocity, &direction, 0.01F);
        vector_copy3(&particle.velocity, &velocity);
    }
    particle.spin.z = random_fraction() * (TURN_RADIANS / 40);
    particle_emit(meshes_08_particles, &particle, &spread.x);
}

void effect_swat_flash_update(Effect *effect)
{
    if (effect->age >= 1 && effect->age <= 15) {
        // nothing starts this tint for the flash. the alpha shows only while
        // something else has the tint on
        screen_tints[1].alpha = 0x80 - (effect->age - 1) * 9;
    }
}

// the particle's y runs along its velocity. its z turns as far as it can
// toward the camera, as seen from the effect's position
void effect_swat_spurt_update(Effect *effect)
{
    Vector start = {0.0F, 0.345F, 0.0F, 0.0F};
    Vector forward = {0.0F, 0.345F, 0.3F, 0.0F};
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(effect->unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color here, and sets_states, faces_camera and collides
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->unit;
    particle.kind = EFFECT_SWAT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = list->meshes;
    particle.mesh = particle.meshes->first;
    particle.trail_count = 2;
    particle.sets_states = 0;
    particle.faces_camera = 0;
    particle.fades_near = 0;
    particle.alpha = 0.0F;
    particle.life = list->meshes->life;
    particle.fall = 0.4F;
    particle.collides = 0;
    float size = random_fraction() * 0.3F + 0.5F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread = {0.0F, 0.0F, 0.5F, 1.0F};
    matrix_stack_push();
    matrix_load_at(&units[0].matrices[0], units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES + 0],
                   &matrix_current);
    Vector position;
    Vector point;
    matrix_transform_point(&matrix_current, &position.x, &start.x);
    matrix_transform_point(&matrix_current, &point.x, &forward.x);
    matrix_pop(1);
    Vector direction;
    vector_subtract(&direction, &point, &position);
    vector_normalize(&direction, &direction);
    vector_copy3(&particle.position, &position);
    for (int i = 0; i < 1; i++) {
        Vector velocity;
        vector_scale(&velocity, &direction, 0.1F);
        vector_copy3(&particle.velocity, &velocity);
        __declspec(align(16)) Matrix frame;
        {
            Vector ahead;
            vector_normalize(&ahead, &particle.velocity);
            Vector toward;
            vector_subtract(&toward, &camera.position, &effect->position);
            Vector side;
            vector_cross_inline(&side, &ahead, &toward);
            vector_normalize(&side, &side);
            Vector up;
            vector_cross_inline(&up, &side, &ahead);
            vector_normalize(&up, &up);
            matrix_base_get(&frame);
            frame._11 = side.x;
            frame._12 = side.y;
            frame._13 = side.z;
            frame._21 = ahead.x;
            frame._22 = ahead.y;
            frame._23 = ahead.z;
            frame._31 = up.x;
            frame._32 = up.y;
            frame._33 = up.z;
        }
        matrix_angles_float_root(&frame, &particle.angles.x);
        particle_emit(list, &particle, &spread.x);
    }
}

// unit_undefeated is 0 for an item, so the effect ends once the stick's alpha
// falls below 0.1
void effect_swat_stick_update(Effect *effect)
{
    if (effect->unit->alpha < 0.1F && !unit_undefeated(effect->unit)) {
        effect_release(effect);
    }
}

#define EFFECT_SWAT_RUMBLE_KIND 0xef
#define EFFECT_SWAT_RUMBLE_PRIORITY 5

#define EFFECT_SWAT_BURST_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_SWA, 0xb)

// unit is the ball, and other its carrier or owner
void effect_swat_ball_update(Effect *effect)
{
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (effect->unit->contacts[0].pairs[i].used &&
            effect->unit->contacts[0].pairs[i].other == 0) {
            effect->swat_words.touched_player = 1;
            break;
        }
    }
    if (effect->unit->move == EFFECT_SWAT_BALL_THROWN_MOVE &&
        effect->swat_words.phase != EFFECT_SWAT_BALL_THROWN_MOVE) {
        effect->swat_words.phase = EFFECT_SWAT_BALL_THROWN_MOVE;
        vector_copy3(&effect->swat.thrown_scale, &effect->swat.started_scale);
    }
    // keep the effect at the burst point
    if (effect->unit->move == EFFECT_SWAT_BALL_BURST_MOVE &&
        effect->swat_words.phase != EFFECT_SWAT_BALL_BURST_MOVE) {
        effect->swat_words.phase = EFFECT_SWAT_BALL_BURST_MOVE;
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        effect_sound(EFFECT_SWAT, EFFECT_SWAT_BURST_SOUND, &effect->position,
                     effect->other - units, 0);
        rumble_request_set(player_pads[0], EFFECT_SWAT_RUMBLE_KIND,
                           EFFECT_SWAT_RUMBLE_PRIORITY, effect->other - units,
                           &effect->position.x);
        effect->swat_words.spark_count = 0;
        effect->swat_words.burst_steps = 0;
    }
    switch (effect->swat_words.phase) {
    case EFFECT_SWAT_BALL_STARTED: {
        Vector ahead = {0.0F, 0.0F, 0.2F};
        point_transform_inline(&ahead.x, &ahead.x, &effect->unit->matrices[0]);
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        vector_add(&effect->position, &effect->position, &ahead);
        effect->swat.every_phase_scale.x += 0.025F;
        effect->swat.every_phase_scale.y += 0.025F;
        effect->swat.started_scale.x += 0.025F;
        effect->swat.started_scale.y += 0.025F;
        effect->swat.every_phase_scale.w = random_fraction() + 0.6F;
        effect->swat.started_scale.w += 0.1F;
        LEVEL_CLAMP(effect->swat.every_phase_scale.w);
        LEVEL_CLAMP(effect->swat.started_scale.w);
        effect->swat.mesh_3_turn -= TURN_RADIANS / 60;
        effect->swat.mesh_6_turn += TURN_RADIANS / 60;
        LEVEL_CLAMP_TO(effect->swat.every_phase_scale.x, 0.5F);
        LEVEL_CLAMP_TO(effect->swat.every_phase_scale.y, 0.5F);
        LEVEL_CLAMP_TO(effect->swat.started_scale.x, 0.5F);
        LEVEL_CLAMP_TO(effect->swat.started_scale.y, 0.5F);
        break;
    }
    case EFFECT_SWAT_BALL_BURST_MOVE:
        effect->swat.every_phase_scale.x += 0.06F;
        effect->swat.every_phase_scale.y += 0.06F;
        effect->swat.thrown_scale.x += 0.075F;
        effect->swat.thrown_scale.y += 0.075F;
        effect->swat.every_phase_scale.w -= 0.0167F;
        effect->swat.thrown_scale.w -= 0.025F;
        LEVEL_CLAMP(effect->swat.every_phase_scale.w);
        LEVEL_CLAMP(effect->swat.thrown_scale.w);
        effect->swat.mesh_6_turn += TURN_RADIANS / 60;
        effect->swat.mesh_0_turn += TURN_RADIANS / 30;
        effect->swat_words.burst_steps++;
        if (effect->swat_words.burst_steps % 6 == 1 &&
            effect->swat_words.spark_count < EFFECT_SWAT_BALL_SPARKS) {
            int tilt = angle_from_degrees_by_reciprocal(
                random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
            float degrees = random_fraction() * TURN_DEGREES;
            int turn = angle_from_degrees_by_reciprocal(degrees);
            float length = (random_fraction() + 1.0F) * 0.4F;
            float across = cos(angle_radians(tilt)) * length;
            effect->swat.sparks[effect->swat_words.spark_count].y =
                sin(angle_radians(tilt)) * length;
            effect->swat.sparks[effect->swat_words.spark_count].x =
                cos(angle_radians(turn)) * across;
            effect->swat.sparks[effect->swat_words.spark_count].z =
                sin(angle_radians(turn)) * across;
            effect->swat.sparks[effect->swat_words.spark_count].w = 1.0F;
            effect->swat_words.spark_count++;
        }
        for (int i = 0; i < effect->swat_words.spark_count; i++) {
            effect->swat.sparks[i].w -= 0.03F;
            LEVEL_CLAMP(effect->swat.sparks[i].w);
        }
        if (effect->swat_words.touched_player == 1) {
            if (effect->swat_words.burst_steps % 4 == 1 &&
                effect->swat_words.burst_steps < 20) {
                effect_swat_emit_burst(effect->unit, effect->other);
            }
        } else {
            if (effect->swat_words.burst_steps % 4 == 1 &&
                effect->swat_words.burst_steps < 8) {
                effect_swat_emit_burst(effect->unit, effect->other);
            }
            effect->swat.every_phase_scale.w -= 0.0088F;
            effect->swat.thrown_scale.w -= 0.0125F;
        }
        if (effect->swat.every_phase_scale.w < 0.01F) {
            effect_release(effect);
        }
        break;
    case EFFECT_SWAT_BALL_THROWN_MOVE:
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        effect->swat.every_phase_scale.w = random_fraction() + 0.3F;
        LEVEL_CLAMP(effect->swat.every_phase_scale.w);
        effect->swat.mesh_6_turn += TURN_RADIANS / 60;
        effect->swat.mesh_0_turn += TURN_RADIANS / 30;
        effect->swat.every_phase_scale.x = 1.15F;
        effect->swat.every_phase_scale.y = 1.15F;
        effect->swat.started_scale.x = 1.15F;
        effect->swat.started_scale.y = 1.15F;
        break;
    }
}

#define EFFECT_ARMY_BURST_STEPS 10
#define EFFECT_ARMY_SHRINK_STEPS 15
#define EFFECT_ARMY_ROCKET_LOAD_LIMIT 0.93F

#define EFFECT_ARMY_BURST_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAND_G, 0)
#define EFFECT_ARMY_ROCKET_SOUND                                               \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_AMY_ROC, 4) | SOUND_CUT_BY_HIT)
#define EFFECT_ARMY_ROCKET_END_SOUND                                           \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_AMY_ROC, 0)

// grenades and bursts store the item in unit and its carrier or owner in other.
// during rocket flight, other holds the rocket and unit holds the launcher
// carried by its carrier or owner
void effect_army_update(Effect *effect)
{
    switch (effect->army_words.state) {
    case EFFECT_ARMY_GRENADE: {
        Unit *other = effect->other;
        if (!other || other->family == UNIT_NO_FAMILY || !other->model) {
            effect_release(effect);
            return;
        }
        Unit *unit = effect->unit;
        if (unit->move != BURST_MOVE) {
            return;
        }
        if (effect->army_words.burst_steps == 0) {
            // @bug logic: waiting for BURST_MOVE consumes lifetime. reaching
            // that move after age 52 leaves too little time for the last burst
            effect->life = 60;
            vector_copy3(&effect->position, &unit->positions[0]);
            effect_sound(EFFECT_ARMY, EFFECT_ARMY_BURST_SOUND,
                         &effect->position, effect->other - units, 0);
        }
        if (effect->army_words.burst_steps < EFFECT_ARMY_BURST_STEPS &&
            effect->army_words.burst_steps % 2 == 0) {
            Vector above;
            Vector below;
            vector_copy3(&above, &effect->unit->positions[0]);
            vector_copy3(&below, &effect->unit->positions[0]);
            above.y += 0.1F;
            below.y -= 1.2F;
            Vector point;
            if (probe_segment(0, &above.x, &below.x, &point, 0, 0, 0)) {
                effect->army_words.ground_found = 1;
                vector_copy3(&effect->position, &point);
            } else {
                vector_copy3(&point, &effect->position);
                effect->army_words.ground_found = 0;
            }
            point.y += effect->army_words.burst_steps * 0.16F - 0.15F;
            effect_army_emit_burst(effect->unit, effect->other, &point.x);
        }
        effect->army_words.burst_steps++;
        break;
    }
    case EFFECT_ARMY_ROCKET_FLIGHT: {
        Unit *other = effect->other;
        if (!other || other->family == UNIT_NO_FAMILY || !other->model) {
            effect_release(effect);
            return;
        }
        unsigned short move = other->move;
        if (move == 5 || move == BURST_MOVE) {
            unsigned short state = EFFECT_ARMY_ROCKET_BURST;
            effect_start(EFFECT_ARMY, other, &state, 1);
            effect_sound(EFFECT_ARMY, EFFECT_ARMY_ROCKET_END_SOUND,
                         &effect->other->positions[0], effect->other - units,
                         0);
            effect_release(effect);
            return;
        }
        if (move == 6 || move == 0x13) {
            effect->age = 0;
            return;
        }
        matrix_load_at(&other->matrices[0], other->position);
        matrix_multiply(&effect->other->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_transform_point(
            &effect->position.x, &effect->army_rocket_flight.nozzle_offset.x);
        __declspec(align(16)) Matrix frame;
        matrix_current_get(&frame);
        matrix_angle_radians_xyz(effect->angles, &frame);
        if (effect->age < EFFECT_ARMY_SHRINK_STEPS) {
            float size =
                (1.0F - effect->age * (1.0F / EFFECT_ARMY_SHRINK_STEPS)) *
                    0.25F +
                0.5F;
            effect->army_rocket_flight.facing_scale.x =
                effect->army_rocket_flight.facing_scale.y =
                    effect->army_rocket_flight.tail_scale.z = size;
            effect->army_rocket_flight.facing_scale.w = 1.0F;
        } else {
            effect->army_rocket_flight.facing_scale.w =
                (random_fraction() * 0.5F) + 0.5F;
        }
        if (mesh_draw_count_before * (1.0F / MESH_DRAWS) >
                EFFECT_ARMY_ROCKET_LOAD_LIMIT ||
            part_draw_count_before * (1.0F / PART_DRAWS) >
                EFFECT_ARMY_ROCKET_LOAD_LIMIT) {
            particle_lists_remove_unit(effect->unit);
        }
        Particle particle;
        particle_reset(&particle);
        // @hack spelling: particle.model is stored between position.x and
        // position.y rather than after them
        particle.position.x = effect->position.x;
        particle.model = effect->model;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        vector_normalize(&particle.vars[0], (const Vector *)&frame._31);
        vector_normalize(&particle.vars[1], (const Vector *)&frame._11);
        vector_normalize(&particle.vars[2], (const Vector *)&frame._21);
        vector_scale(&particle.velocity, &particle.vars[0], -0.08F);
        effect_army_emit_along_vars(&particle, effect->other);
        if (effect->age == 1) {
            effect_sound(EFFECT_ARMY, EFFECT_ARMY_ROCKET_SOUND,
                         &effect->position, effect->other - units, 0);
        }
        break;
    }
    case EFFECT_ARMY_ROCKET_BURST: {
        Unit *other = effect->other;
        if (!other || other->family == UNIT_NO_FAMILY || !other->model) {
            effect_release(effect);
            return;
        }
        if (effect->army_words.burst_steps < EFFECT_ARMY_BURST_STEPS) {
            if (effect->army_words.burst_steps == 0) {
                Unit *unit = effect->unit;
                vector_copy3(&effect->position, &unit->positions[0]);
                effect_sound(EFFECT_ARMY, EFFECT_ARMY_BURST_SOUND,
                             &effect->position, unit - units, 0);
                particle_lists_remove_unit(effect->unit);
            }
            if (effect->army_words.burst_steps % 2 == 0) {
                Vector above;
                Vector below;
                vector_copy3(&above, &effect->unit->positions[0]);
                vector_copy3(&below, &effect->unit->positions[0]);
                above.y += 0.1F;
                below.y -= 0.2F;
                Vector point;
                if (probe_segment(0, &above.x, &below.x, &point, 0, 0, 0)) {
                    effect->army_words.ground_found = 1;
                    vector_copy3(&effect->position, &point);
                } else {
                    effect->army_words.ground_found = 0;
                    vector_copy3(&point, &effect->position);
                }
                point.y += effect->army_words.burst_steps * 0.16F - 0.45F;
                effect_army_emit_burst(effect->unit, effect->other, &point.x);
            }
        }
        effect->army_words.burst_steps++;
        break;
    }
    case EFFECT_ARMY_MUZZLE_FLASH:
        effect_muzzle_flash_update(effect);
        break;
    case EFFECT_ARMY_GUN_SMOKE:
        effect_army_gun_smoke_update(effect);
        break;
    }
}

#define EFFECT_ARMY_GUN_PUFFS_LAST_MESH 20

void effect_army_gun_smoke_update(Effect *effect)
{
    for (int i = 0; i < EFFECT_ARMY_GUN_SMOKE_PUFFS; i++) {
        // @hack link: every pass of the loop tests the age. one test before the
        // loop covers all passes, but the repeated test holds in place the call
        // effect_army_update makes to this function
        if (effect->age > 0 && effect->age % 2 == 0) {
            effect->army_gun_puffs_words.puff_meshes[i]++;
            if (effect->army_gun_puffs_words.puff_meshes[i] >
                EFFECT_ARMY_GUN_PUFFS_LAST_MESH) {
                effect->army_gun_puffs_words.puff_meshes[i] =
                    EFFECT_ARMY_GUN_PUFFS_LAST_MESH;
            }
        }
    }
}

// other is the original unit. for an item, unit is its carrier or owner. for a
// character both pointers refer to the character
void effect_ufo_update(Effect *effect)
{
    switch (effect->ufo_words.state) {
    case EFFECT_UFO_BEAM: {
        if (effect->age < EFFECT_UFO_STRIP_POINTS_MOST) {
            effect->ufo_words.strip_points = effect->age;
        } else {
            effect->ufo_words.strip_points = EFFECT_UFO_STRIP_POINTS_MOST;
        }
        for (int i = EFFECT_UFO_STRIP_POINTS_MOST; i > 0; i--) {
            vector_copy3(&effect->ufo.heads[i], &effect->ufo.heads[i - 1]);
        }
        ModelNode *node = model_node_find_inline(effect->model, 6);
        // @hack spelling: both arms transform the point. one transform after
        // the test covers both
        if (node) {
            matrix_load(node->matrix);
            matrix_transform_point(&matrix_current, &effect->position.x,
                                   &effect->ufo.muzzle_offset.x);
        } else {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_product(&matrix_current,
                           &effect->unit->matrices[UNIT_OWN_MATRICES + 6],
                           &matrix_current);
            matrix_transform_point(&matrix_current, &effect->position.x,
                                   &effect->ufo.muzzle_offset.x);
        }
        Vector way;
        vector_copy3(&way, (const Vector *)&effect->other->matrices[0]._31);
        vector_set_length(&way, &way, EFFECT_UFO_BEAM_LENGTH);
        vector_add(&effect->ufo.heads[1], &way, &effect->position);
        vector_subtract(&way, &effect->ufo.heads[1], &effect->ufo.heads[2]);
        vector_add(&effect->ufo.heads[0], &effect->ufo.heads[1], &way);
        effect->ufo.muzzle_scale.w = random_fraction() * 0.9F + 0.1F;
        effect->ufo.end_scale.w = random_fraction() * 0.3F + 0.7F;
        break;
    }
    case EFFECT_UFO_BEAM_HIT: {
        effect->ufo_beam_hit.alpha = random_fraction() * 0.9F + 0.1F;
        if (effect->ufo_beam_hit_words.emit_steps < effect->age) {
            return;
        }
        Particle particle;
        particle_reset(&particle);
        particle.alpha = 0.0F;
        particle.model = effect->model;
        // @hack redundant: color here, and trail_count, sets_states and unit
        // below, stored as particle_reset leaves them
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = EFFECT_UFO;
        particle.trail_count = 1;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.unit = 0;
        particle.fall = -0.01F;
        Vector spread;
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
        Vector at;
        vector_copy3(&at, &units[0].points[2]);
        float radius = RANDOM_FRACTION() * 0.2F + 0.3F;
        // this call only advances rand's sequence
        random_fraction();
        Vector point;
        vector_random_sphere(&point, radius);
        vector_add(&particle.position, &point, &at);
        // the particle starts still
        float speed = random_fraction() * 0.0F;
        float angle = random_fraction() * TURN_RADIANS;
        particle.velocity.x = (sin(angle) * speed);
        particle.velocity.y = random_fraction() * 0.0F;
        particle.velocity.z = (cos(angle) * speed);
        particle.life = 33;
        float drag = -(random_fraction() * 0.0F);
        particle.velocity_scale.x = drag;
        particle.velocity_scale.y = drag;
        particle.velocity_scale.z = drag;
        particle.velocity_scale.w = 0.0F;
        float size = random_fraction() * 0.5F;
        size += 0.5F;
        vector_set(&particle.size, size, size, size, size);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.mesh = 8;
        particle_emit(meshes_08_particles, &particle, &spread.x);
        effect_ufo_emit_single(&particle.position, effect->unit, effect->model);
        if (effect->age < 10) {
            effect_ufo_emit_scatter(&particle.position, effect->unit,
                                    effect->model);
        }
        break;
    }
    case EFFECT_UFO_TURNING_PAIR: {
        if (!effect->unit->part_nodes[0]->shown) {
            effect_release(effect);
            return;
        }
        matrix_load_at(&effect->other->matrices[0], effect->other->position);
        matrix_product(&matrix_current,
                       &effect->other->matrices[UNIT_OWN_MATRICES + 0],
                       &matrix_current);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->ufo_turning_pair.offset.x);
        float angle = effect->age * effect->ufo_turning_pair.turn_step +
                      effect->ufo_turning_pair.start_turn;
        effect->ufo_turning_pair.turn = angle;
        effect->ufo_turning_pair.turn_sine = sin(angle);
        effect->ufo_turning_pair.turn_cosine = cos(angle);
        break;
    }
    }
}

void effect_tank_update(Effect *effect)
{
    // @hack spelling: the cases do not follow the states' order,
    // though they can
    switch (effect->tank_words.state) {
    case EFFECT_TANK_CHAIN_JETS:
        effect_tank_chain_jets_update(effect);
        break;
    case EFFECT_TANK_FRONT_JETS:
        effect_tank_front_jets_update(effect);
        break;
    case EFFECT_TANK_REAR_JETS:
    case EFFECT_TANK_THIN_REAR_JETS:
        effect_tank_rear_jets_update(effect);
        break;
    case EFFECT_TANK_MUZZLE_FLASH:
        effect_muzzle_flash_update(effect);
        break;
    case EFFECT_TANK_SHELL:
        effect_tank_shell_update(effect);
        break;
    }
}

// jet 0 fires on the left of the chain, jet 1 on the right. each throws one
// particle past an end and four from random points along its side
void effect_tank_chain_jets_update(Effect *effect)
{
    Vector spread = {0.2F, 0.1F, 0.0F, 0.0F};
    unsigned short count = 1;
    float speed = 0.2F;
    unsigned short row_count = 4;
    ParticleList *list = slow_banded_particles;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.variant = effect->tank_words.state;
    particle.kind = EFFECT_TANK;
    // @hack redundant: a fall each throw below stores again
    particle.fall = -0.25F;
    particle.model = effect->unit->model;
    particle.unit = effect->unit;
    list->wind = 0.0F;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    particle.meshes = 0;
    particle.mesh = 14;
#ifdef NGB_ARM64
    // the xbox values are unknown. choose a chain that stands still
    float moved[2] = {0.0F, 0.0F};
#else
    float moved[2];
#endif
    // @bug uninitialized: if unit_chain_moved returns 0, both jets use stale
    // stack values for strength and firing end
    //
    // @bug logic: left movement goes into moved[1] and right movement into
    // moved[0]. each jet responds to the opposite side
    unit_chain_moved(effect->unit, &moved[1], &moved[0]);
    for (int i = 0; i < 2; i++) {
        float strength = float_abs(moved[i]) * (1.0F / EFFECT_TANK_FULL_MOVE);
        // @bug logic: speed carries over from jet 0. jet 1's speed is 0.2
        // times the product of both strengths
        speed = strength * speed;
        // @bug logic: count, and row_count below, stay 0 once set. after a
        // weak jet 0, jet 1 throws nothing, however strong
        if (strength < EFFECT_TANK_WEAK) {
            count = 0;
        }
        Vector from;
        Vector to;
        vector_set_xyz(&from, CHAIN_SIDE_X, -0.9892F, -3.4041F);
        vector_set_xyz(&to, CHAIN_SIDE_X, -1.09F, -2.5704F);
        if (moved[i] >= 0.0F) {
            from.z = 3.4041F;
            to.z = 2.5704F;
        }
        if (i == 1) {
            from.x = -CHAIN_SIDE_X;
            to.x = -CHAIN_SIDE_X;
        }
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                       &matrix_current);
        matrix_transform_point(&matrix_current, &from.x, &from.x);
        matrix_transform_point(&matrix_current, &to.x, &to.x);
        Vector direction;
        vector_subtract(&direction, &from, &to);
        vector_normalize(&direction, &direction);
        vector_copy3(&particle.position, &to);
        for (int j = 0; j < count; j++) {
            particle.fall = random_fraction() * 0.4F + 0.3F;
            vector_scale(&particle.velocity, &direction,
                         (random_fraction() * 0.2F + 0.8F) * speed);
            // @bug memory: here and in the row below, only lives of 20 and
            // 30 are multiples of 10. for the rest particle_step_slow_banded
            // reads past its ten velocity factors in the last steps
            particle.life = rand() % 15 + 20;
            float size = (random_fraction() * 0.5F + 2.0F) * 2.0F;
            vector_set(&particle.size, size, size, size, size);
            particle_emit(list, &particle, &spread.x);
        }
        particle.fall = -0.01F;
        Vector outward;
        vector_set(&outward, 0.4F, 0.1F, 0.0F, 0.0F);
        from.y = -1.09F;
        to.y = -1.09F;
        to.z = -2.5704F;
        from.x = CHAIN_SIDE_X;
        to.x = CHAIN_SIDE_X;
        from.z = 2.5704F;
        if (i == 1) {
            from.x = -CHAIN_SIDE_X;
            to.x = -CHAIN_SIDE_X;
            outward.x = -0.4F;
        }
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                       &matrix_current);
        matrix_transform_point(&matrix_current, &from.x, &from.x);
        matrix_transform_point(&matrix_current, &to.x, &to.x);
        // @bug logic: treating outward as a point includes translation. the row
        // blows away from the world origin toward the unit, regardless of
        // facing
        matrix_transform_point(&matrix_current, &outward.x, &outward.x);
        vector_subtract(&direction, &from, &to);
        vector_copy3(&from, &to);
        vector_set_length(&outward, &outward, 0.5F);
        if (strength < EFFECT_TANK_WEAK) {
            row_count = 0;
        }
        Vector along;
        for (int k = 0; k < row_count; k++) {
            vector_scale(&along, &direction, random_fraction());
            vector_add(&to, &along, &from);
            vector_copy3(&particle.position, &to);
            vector_scale(&particle.velocity, &outward,
                         (random_fraction() * 0.2F + 0.8F) * speed);
            particle.life = rand() % 15 + 20;
            float size = (random_fraction() * 0.5F + 2.0F) * 2.0F;
            vector_set(&particle.size, size, size, size, size);
            particle_emit(list, &particle, &spread.x);
            // @hack redundant: to moved on, though each pass sets it anew
            // before its use
            vector_add(&to, &direction, &to);
        }
    }
}

#define EFFECT_TANK_RAMP_STEPS 10
// fixed travel for both front jets, independent of chain movement
#define EFFECT_TANK_FRONT_JETS_MOVE 0.15F
// slow_banded_particles' last_index_limit, and the limit while the front jets
// throw
#define EFFECT_TANK_LIST_LIMIT 0x80
#define EFFECT_TANK_FRONT_JETS_LIST_LIMIT 0x100

// both jets fire from the front alone and throw no rows
void effect_tank_front_jets_update(Effect *effect)
{
    Vector direction;
    Vector spread = {0.2F, 0.1F, 0.0F, 0.0F};
    unsigned short count = 1;
    ParticleList *list = slow_banded_particles;
    if (!list) {
        return;
    }
    list->last_index_limit = EFFECT_TANK_FRONT_JETS_LIST_LIMIT;
    list->wind = 0.0F;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_TANK;
    particle.variant = EFFECT_TANK_FRONT_JETS;
    particle.model = effect->unit->model;
    particle.unit = effect->unit;
    particle.meshes = 0;
    particle.mesh = 14;
    // @hack spelling: moved holds two equal moves in an array. a single float
    // carries the same value
    float moved[2];
    if (effect->age < EFFECT_TANK_RAMP_STEPS) {
        float level =
            level_clamp(effect->age * (1.0F / EFFECT_TANK_RAMP_STEPS));
        moved[1] = moved[0] = level * EFFECT_TANK_FRONT_JETS_MOVE;
    } else if (effect->age > effect->life - EFFECT_TANK_RAMP_STEPS) {
        // @hack type: (short) on the steps narrows a value that is already int
        float level = level_clamp(
            1.0F -
            (short)(effect->age - (effect->life - EFFECT_TANK_RAMP_STEPS)) *
                (1.0F / EFFECT_TANK_RAMP_STEPS));
        moved[1] = moved[0] = level * EFFECT_TANK_FRONT_JETS_MOVE;
    } else {
        moved[1] = moved[0] = EFFECT_TANK_FRONT_JETS_MOVE;
    }
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                   &matrix_current);
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    particle.fall = 0.12F;
    vector_set(&particle.velocity_scale, 0.98F, 0.98F, 0.98F, 1.0F);
    for (int i = 0; i < 2; i++) {
        float strength =
            FLOAT_QUOTIENT(float_abs(moved[i]), EFFECT_TANK_FULL_MOVE);
        float speed = strength * 0.2F;
        if (strength < EFFECT_TANK_WEAK) {
            count = 0;
        }
        Vector from;
        Vector to;
        vector_set_xyz(&from, CHAIN_SIDE_X, -0.7892F, -3.4041F);
        vector_set_xyz(&to, CHAIN_SIDE_X, -1.09F, -2.5704F);
        if (moved[i] >= 0.0F) {
            from.z = 3.4041F;
            to.z = 2.5704F;
        }
        if (i == 1) {
            from.x = -CHAIN_SIDE_X;
            to.x = -CHAIN_SIDE_X;
        }
        matrix_load(&saved);
        matrix_transform_point(&matrix_current, &from.x, &from.x);
        matrix_transform_point(&matrix_current, &to.x, &to.x);
        vector_subtract(&direction, &from, &to);
        vector_normalize(&direction, &direction);
        vector_copy3(&particle.position, &from);
        for (int j = 0; j < count; j++) {
            // @hack spelling: random_fraction written out, not called
            float turn = (rand() / (RAND_MAX + 1.0F) - 0.5F) * TURN_RADIANS;
            float spin = (random_fraction() - 0.5F) * (TURN_RADIANS / 100);
            vector_set(&particle.angles, 0.0F, 0.0F, turn, 0.0F);
            vector_set(&particle.spin, 0.0F, 0.0F, spin, 0.0F);
            vector_scale(&particle.velocity, &direction,
                         (random_fraction() * 0.2F + 1.0F) * speed);
            // @bug memory: for every life but 80 and 90
            // particle_step_slow_banded reads past its ten velocity factors
            particle.life = rand() % 20 + 75;
            float size = (random_fraction() * 0.3F + 0.8F) * 2.0F;
            vector_set(&particle.size, size, size, size, size);
            particle_emit(list, &particle, &spread.x);
        }
    }
    list->last_index_limit = EFFECT_TANK_LIST_LIMIT;
}

// the particles start on a circle centred on second, perpendicular to the
// part's z. their velocity points from second toward first
void effect_tank_rear_jets_update(Effect *effect)
{
    Vector spread = {0.3F, 0.1F, 0.0F, 0.0F};
    float speed = 0.15F;
    float size_low = 0.5F;
    float size_range = 0.3F;
    float radius = 0.25F;
    ParticleList *list = slow_banded_particles;
    if (!list || !effect->unit->second_model) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.color = 0xffff0000;
    particle.kind = EFFECT_TANK;
    particle.variant = effect->tank_words.state;
    // @hack redundant: a fall each throw below stores again
    particle.fall = -0.25F;
    particle.model = effect->unit->second_model;
    particle.meshes = 0;
    particle.mesh = rand() % 4 + 13;
    particle.unit = effect->unit;
    list->wind = 0.0F;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    particle.faces_camera = 1;
    if (effect->tank_words.state == EFFECT_TANK_THIN_REAR_JETS) {
        speed = effect->tank_words.jet_speed * 0.02F;
        size_low = 0.4F;
        size_range = 0.1F;
        radius = 0.1F;
    }
    for (int i = 0; i < 2; i++) {
        Vector first;
        Vector second;
        vector_set_xyz(&first, 1.5F, 0.7F, -4.5F);
        vector_set_xyz(&second, 1.5F, 0.5F, -3.8F);
        if (i == 1) {
            first.x = -1.5F;
            second.x = -1.5F;
        }
        float angle = random_fraction() * TURN_RADIANS;
        Vector offset = {sin(angle) * radius, cos(angle) * radius, 0.0F, 0.0F};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                       &matrix_current);
        matrix_transform_point(&matrix_current, &first.x, &first.x);
        matrix_transform_point(&matrix_current, &second.x, &second.x);
        matrix_transform_direction(&matrix_current, &offset.x, &offset.x);
        Vector direction;
        vector_subtract(&direction, &first, &second);
        vector_normalize(&direction, &direction);
        vector_add(&particle.position, &second, &offset);
        particle.fall = random_fraction() * 0.4F + 0.3F;
        vector_scale(&particle.velocity, &direction,
                     (random_fraction() * 0.2F + 0.8F) * speed);
        // @bug memory: for every life but 20 and 30
        // particle_step_slow_banded reads past its ten velocity factors
        particle.life = rand() % 15 + 20;
        float size = random_fraction() * size_range + size_low;
        vector_set(&particle.size, size, size, size, size);
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle_emit(list, &particle, &spread.x);
    }
}

// the move of its item that ends an EFFECT_TANK_SHELL
#define EFFECT_TANK_SHELL_END_MOVE 2

// unit is the shell. other is its carrier or owner. contact in either preceding
// step triggers the burst actor at shell expiry. a surface within 60 degrees of
// level raises the burst by 0.5 first
void effect_tank_shell_update(Effect *effect)
{
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (effect->unit->move == EFFECT_TANK_SHELL_END_MOVE &&
        effect->tank_words.state != EFFECT_TANK_SHELL_END_MOVE) {
        Vector up;
        vector_set(&up, 0.0F, 1.0F, 0.0F, 1.0F);
        // @hack spelling: paired saves the previous contact result before
        // testing the earlier step
        int paired = 0;
        int found = 0;
        for (int i = 0; i < CONTACT_PAIRS; i++) {
            if (effect->unit->contacts[1].pairs[i].used) {
                paired = 1;
            }
            if (effect->unit->contacts[2].pairs[i].used || paired == 1) {
                effect_tank_unit_face_away(effect);
                effect_tank_unit_take(effect);
                effect_release(effect);
                return;
            }
        }
        for (int p = 0; p < CONTACT_POINTS; p++) {
            for (int s = 0; s < 2; s++) {
                if (effect->unit->contacts[s + 1].points[p].used) {
                    Vector *place =
                        &effect->unit->contacts[s + 1].points[p].point;
                    Vector *facing =
                        &effect->unit->contacts[s + 1].points[p].normal;
                    found = 1;
                    if (vector_dot_inline(facing, &up) >= 0.5F) {
                        vector_copy3(&effect->unit->positions[0], place);
                        effect_tank_unit_face_away(effect);
                        effect->unit->position[1] += 0.5F;
                        effect_tank_unit_take(effect);
                        goto release;
                    }
                }
            }
            if (found == 1) {
                effect_tank_unit_face_away(effect);
                effect_tank_unit_take(effect);
                break;
            }
        }
    release:
        effect_release(effect);
        return;
    }
    // @bug logic: copying the shell move into state redirects subsequent
    // updates to another handler or none at all unless the move is 1
    effect->tank_words.state = effect->unit->move;
    if (!effect->other || effect->other->family == UNIT_NO_FAMILY) {
        return;
    }
    if (effect->age <= 20) {
        Vector ahead;
        vector_set(&ahead, 0.0F, 0.0F, 4.8F, 1.0F);
        ModelNode *node = model_node_find(effect->other->model, 1);
        if (!node) {
            return;
        }
        matrix_load_at(node->matrix, effect->other->position);
        Vector point;
        matrix_current_transform_point(&point.x, &ahead.x);
        float fade = 1.0F - effect->age * 0.05F;
        PointLight light;
        light.color[0] = fade * 4.0F;
        light.color[1] = fade * 2.0F;
        light.color[2] = fade * 0.5F;
        light.position[0] = point.x;
        light.position[1] = point.y;
        light.position[2] = point.z;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.3F;
        light.attenuation[2] = 0.1F;
        light.range = 32.0F;
        light.priority = 0;
        light.group = 1;
        if (effect->light == EFFECT_NO_LIGHT) {
            // @bug logic: the lease lasts 11 steps. updates through age 20
            // can overwrite another effect's light once
            // effect_lights_count_down ends the lease
            effect->light = effect_light_take(&light, 11);
        } else {
            effect_light_set(effect->light, &light);
        }
    } else {
        // @bug logic: every step past age 20 gives the light back.
        // effect->light still names it. the next step or effect_release can
        // free another effect's light
        effect_light_release(effect->light);
    }
}

#define EFFECT_HELI_LOAD_LIMIT 0.9F
#define EFFECT_HELI_CPU_LIMIT 90.0F
#define EFFECT_HELI_GPU_LIMIT 85.0F
#define EFFECT_HELI_SHRINK_STEPS 15
#define EFFECT_HELI_MOST 7
#define EFFECT_HELI_HIGH_LOAD 93.0F
#define EFFECT_HELI_TOP_LOAD 97.0F

// the scene through which a downwash neither follows its unit nor emits
#define EFFECT_HELI_PAUSE_SCENE 0x3b

#define EFFECT_HELI_ROUND_BURST_SOUND                                          \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 8)

// in a rocket's flight, other holds the rocket and unit its carrier or owner.
// the limit on rounds counts only those that have burst, as one in flight has
// no time limit
void effect_heli_update(Effect *effect)
{
    __declspec(align(16)) Matrix matrix;
    switch (effect->heli_words.state) {
    case EFFECT_HELI_DOWNWASH:
        if (scene_is_playing() && scene_current == EFFECT_HELI_PAUSE_SCENE) {
            break;
        }
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        if (effect->heli_words.emits_now != 0) {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
            // @hack redundant: matrix set to the part's, which nothing reads
            matrix_current_get(&matrix);
            effect_emit(EFFECT_DOWNWASH, effect->unit, 0);
            effect->heli_words.emits_now = 0;
        } else {
            effect->heli_words.emits_now = 1;
        }
        break;
    case EFFECT_HELI_MUZZLE_FLASH:
        effect_muzzle_flash_update(effect);
        break;
    case EFFECT_HELI_ROCKET_FLIGHT: {
        Unit *other = effect->other;
        unsigned short move = other->move;
        if (move == 5 || move == 3 || move == 2) {
            if (move == 2 || move == 3) {
                unsigned short state = EFFECT_HELI_ROCKET_BURST;
                effect_start(EFFECT_HELI, other, &state, 0);
            }
            effect_release(effect);
            break;
        }
        matrix_load_at(&other->matrices[0], other->position);
        matrix_multiply(&effect->other->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_transform_point(
            &effect->position.x, &effect->heli_rocket_flight.nozzle_offset.x);
        matrix_current_get(&matrix);
        matrix_angle_radians_xyz(effect->angles, &matrix);
        if (effect->age < EFFECT_HELI_SHRINK_STEPS) {
            effect->heli_rocket_flight.facing_scale.x =
                effect->heli_rocket_flight.facing_scale.y =
                    effect->heli_rocket_flight.tail_scale.z =
                        (1.0F -
                         effect->age * (1.0F / EFFECT_HELI_SHRINK_STEPS)) *
                            5.0F +
                        2.0F;
            effect->heli_rocket_flight.facing_scale.w = 1.0F;
        } else {
            float alpha = random_fraction() * 0.5F;
            alpha += 0.5F;
            effect->heli_rocket_flight.facing_scale.w = alpha;
        }
        if (mesh_draw_count_before * (1.0F / MESH_DRAWS) <
                EFFECT_HELI_LOAD_LIMIT &&
            part_draw_count_before * (1.0F / PART_DRAWS) <
                EFFECT_HELI_LOAD_LIMIT &&
            system_state.cpu_load < EFFECT_HELI_CPU_LIMIT &&
            system_state.gpu_load < EFFECT_HELI_GPU_LIMIT) {
            Particle particle;
            particle_reset(&particle);
            particle.model = effect->model;
            vector_copy3(&particle.position, &effect->position);
            vector_normalize(&particle.vars[0], (const Vector *)&matrix._31);
            vector_normalize(&particle.vars[1], (const Vector *)&matrix._11);
            vector_normalize(&particle.vars[2], (const Vector *)&matrix._21);
            vector_scale(&particle.velocity, &particle.vars[0], -0.15F);
            effect_heli_emit(&particle, effect->other);
        }
        break;
    }
    case EFFECT_HELI_ROUND:
        if (effect->life < 0) {
            unsigned short move = effect->unit->move;
            if (move == 2 || move == 3) {
                int most;
                if (system_state.cpu_load < EFFECT_HELI_HIGH_LOAD &&
                    system_state.gpu_load < EFFECT_HELI_HIGH_LOAD) {
                    most = EFFECT_HELI_MOST;
                } else if (system_state.cpu_load < EFFECT_HELI_TOP_LOAD &&
                           system_state.gpu_load < EFFECT_HELI_TOP_LOAD) {
                    most = EFFECT_HELI_MOST - 1;
                } else {
                    most = EFFECT_HELI_MOST - 2;
                }
                if (most <
                    effects_count_timed(EFFECT_HELI, EFFECT_HELI_ROUND)) {
                    Effect *soonest = effect_find_soonest_ending(
                        EFFECT_HELI, EFFECT_HELI_ROUND);
                    if (soonest) {
                        actors_release_unit(soonest->unit);
                        if (soonest != effect) {
                            effect_release(soonest);
                        }
                    }
                }
                effect_sound(EFFECT_HELI, EFFECT_HELI_ROUND_BURST_SOUND,
                             &effect->unit->positions[0], effect->unit - units,
                             0);
                actor_start(effect->unit, 0x8010, 0);
                effect->age = 0;
                effect->life = 40;
            }
        }
        break;
    case EFFECT_HELI_REAR_JETS:
        if (effect->age % 4 == 0) {
            effect_emit(EFFECT_REAR_JETS, effect->unit, 0);
        }
        break;
    case EFFECT_HELI_FRONT_JETS:
        if (effect->age % 4 == 0) {
            effect_emit(EFFECT_FRONT_JETS, effect->unit, 0);
        }
        break;
    }
}

void effect_truck_shot_update(Effect *effect)
{
    switch (effect->truck_shot_words.state) {
    case EFFECT_TRUCK_SHOT_MUZZLE_FLASH:
        effect_muzzle_flash_update(effect);
        break;
    case EFFECT_TRUCK_SHOT_FLIGHT:
        effect_truck_shot_flight_update(effect);
        break;
    case EFFECT_TRUCK_SHOT_BURST:
        effect_truck_shot_burst_update(effect);
        break;
    }
}

#define EFFECT_TRUCK_SHOT_TANK_FLIGHT_SOUND                                    \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0x17)
#define EFFECT_TRUCK_SHOT_FLIGHT_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 1)

void effect_truck_shot_flight_update(Effect *effect)
{
    Vector origin = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector forward = {0.0F, 0.0F, 0.1F, 0.0F};
    if (effect->age == 3) {
        if (effect->unit->kind == ITEM_BULLT_13) {
            effect_sound(EFFECT_SWAT, EFFECT_TRUCK_SHOT_TANK_FLIGHT_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        } else {
            effect_sound(EFFECT_SWAT, EFFECT_TRUCK_SHOT_FLIGHT_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
    }
    if (effect->unit->move == BURST_MOVE) {
        unsigned short state = EFFECT_TRUCK_SHOT_BURST;
        effect_start(EFFECT_TRUCK_SHOT, effect->unit, &state, 0);
        effect_release(effect);
        return;
    }
    if (effect->unit->move != EMIT_MOVE) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color and sets_states set as particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.unit = effect->unit;
    particle.kind = EFFECT_TRUCK_SHOT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.mesh = 0x4d;
    particle.trail_count = 2;
    particle.sets_states = 0;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.life = 30;
    particle.fall = -0.001F;
    float size = random_fraction() * 0.5F + 0.8F;
    vector_set(&particle.size, size, size, size, size);
    Vector spread = {0.0F, 0.0F, 0.5F, 1.0F};
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    Vector position;
    Vector point;
    matrix_transform_point(&matrix_current, &position.x, &origin.x);
    matrix_transform_point(&matrix_current, &point.x, &forward.x);
    matrix_pop(1);
    Vector direction;
    vector_subtract(&direction, &point, &position);
    vector_normalize(&direction, &direction);
    vector_copy3(&particle.position, &position);
    {
        Vector velocity;
        vector_scale(&velocity, &direction, 0.01F);
        vector_copy3(&particle.velocity, &velocity);
    }
    particle.spin.z = random_fraction() * (TURN_RADIANS / 40);
    particle_emit(meshes_08_particles, &particle, &spread.x);
}

#define EFFECT_TRUCK_SHOT_BURST_STEPS 12

#define EFFECT_TRUCK_SHOT_TANK_BURST_SOUND                                     \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0x18)
#define EFFECT_TRUCK_SHOT_BURST_SOUND                                          \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 2)

void effect_truck_shot_burst_update(Effect *effect)
{
    if (!effect->other) {
        effect_release(effect);
    } else if (!effect->other->model) {
        effect_release(effect);
    } else {
        if (effect->unit->move != BURST_MOVE) {
            return;
        }
        if (effect->truck_shot_words.burst_step == 0) {
            vector_copy3(&effect->position, &effect->unit->positions[0]);
            effect->life = 120;
            if (effect->unit->kind == ITEM_BULLT_13) {
                effect_sound(EFFECT_TRUCK_SHOT,
                             EFFECT_TRUCK_SHOT_TANK_BURST_SOUND,
                             &effect->position, effect->other - units, 0);
            } else {
                effect_sound(EFFECT_TRUCK_SHOT, EFFECT_TRUCK_SHOT_BURST_SOUND,
                             &effect->position, effect->other - units, 0);
            }
        }
        if (effect->truck_shot_words.burst_step <
            EFFECT_TRUCK_SHOT_BURST_STEPS) {
            Unit *unit = effect->unit;
            Vector above;
            Vector below;
            vector_copy3(&above, &unit->positions[0]);
            vector_copy3(&below, &unit->positions[0]);
            above.y += 0.1F;
            below.y -= 1.2F;
            Vector point;
            if (probe_segment(0, &above.x, &below.x, &point, 0, 0, 0)) {
                effect->truck_shot_words.ground_found = 1;
                vector_copy3(&effect->position, &point);
            } else {
                vector_copy3(&point, &effect->position);
                effect->truck_shot_words.ground_found = 0;
            }
            point.y += effect->truck_shot_words.burst_step * 0.16F - 0.15F;
            effect_truck_shot_emit_burst(effect->unit, effect->other, &point.x);
        }
        effect->truck_shot_words.burst_step++;
    }
}
