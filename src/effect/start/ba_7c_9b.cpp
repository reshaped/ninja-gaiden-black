// the starts of EFFECT_DEFLECT, EFFECT_MARUB and EFFECT_ARUMA

#ifdef NGB_ARM64
#include <stdio.h>
#endif
#include <stdlib.h>
#include "camera/view.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/state.h"
#include "item/unit.h"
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
#include "sound/play.h"
#ifdef NGB_ARM64
#include "system/task.h"
#endif
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_deflect_aruma_start(Effect *effect, Unit *unit, Unit *target);
void effect_deflect_s_aru_start(Effect *effect, Unit *unit, Unit *target);
void effect_deflect_marub_start(Effect *effect, Unit *unit, Unit *target);
void effect_deflect_whip_start(Effect *effect, Unit *unit, Unit *target);

#define EFFECT_DEFLECT_DOKU_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_DOKU, 0x1c)
#define EFFECT_DEFLECT_ARUMA_SOUND                                             \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUMA, 0xd)
#define EFFECT_DEFLECT_ARUB_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARUB, 0xd)
#define EFFECT_DEFLECT_S_ARU_SOUND                                             \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_ARU, 0xd)
#define EFFECT_DEFLECT_MARUB_SOUND                                             \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0x23)
#define EFFECT_DEFLECT_WHIP_SOUND                                              \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_WHIP, 0x21) |                \
     SOUND_CUT_BY_HIT)

// releases the effect unless unit is a character with a model and a kind the
// switch names, and target is an item. on a CHAR_DOKU the effect faces against
// the velocity the item had two steps before, and stands 1 that way from the
// first point of unit
void effect_deflect_start(Effect *effect, Unit *unit, Unit *target)
{
    if (!unit || unit->family != UNIT_CHARACTER || !unit->model || !target ||
        target->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    effect->unit = unit;
    effect->model = unit->model;
    effect->bound = 1;
    effect->animates = 0;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (unit->kind) {
    case CHAR_DOKU: {
        Vector ahead;
        vector_set(&ahead, 0.0F, 0.0F, 1.0F, 1.0F);
        effect->life = 60;
        // @hack redundant: away already has length 1. setting that length for
        // facing and normalizing again for z both repeat the work
        Vector away;
        vector_set_length(&away, &target->velocities[2], -1.0F);
        vector_set_length(&effect->deflect.facing, &away, 1.0F);
        Vector z;
        vector_normalize(&z, &effect->deflect.facing);
        Vector x;
        vector_cross(&x, &axis_y, &z);
        vector_normalize(&x, &x);
        Vector y;
        vector_cross(&y, &z, &x);
        vector_normalize(&y, &y);
        __declspec(align(16)) Matrix turn;
        matrix_base_get(&turn);
        turn._11 = x.x;
        turn._12 = x.y;
        turn._13 = x.z;
        turn._21 = y.x;
        turn._22 = y.y;
        turn._23 = y.z;
        turn._31 = z.x;
        turn._32 = z.y;
        turn._33 = z.z;
        matrix_angle_radians_xyz(&effect->angles[0], &turn);
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_move(&unit->points[0].x);
        matrix_current_transform_point(&effect->position.x, &ahead.x);
        effect->deflect.roll = random_fraction() * TURN_RADIANS;
        effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_DOKU_SOUND,
                     &effect->position, target - units, 0);
        break;
    }
    case CHAR_ARUMA:
    case CHAR_ARUB:
        effect_deflect_aruma_start(effect, unit, target);
        break;
    case CHAR_S_ARU:
    case CHAR_S_A_F:
        effect_deflect_s_aru_start(effect, unit, target);
        break;
    case CHAR_MARUB:
        effect_deflect_marub_start(effect, unit, target);
        break;
    case CHAR_WHIP:
        effect_deflect_whip_start(effect, unit, target);
        break;
    default:
        effect_release(effect);
        break;
    }
}

// face along the item's negative z axis, one unit from the character's
// points[1]. effect_deflect_aruma_draw uses slots 1 to 3 for meshes 0x46
// to 0x48. a failed allocation leaves its slot null
void effect_deflect_aruma_start(Effect *effect, Unit *unit, Unit *target)
{
    Matrix *matrix = unit->matrices;
    Vector forward;
    short meshes[4];
    Vector aim;
    Vector flat;
    vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
    meshes[0] = 0x45;
    meshes[1] = 0x46;
    meshes[2] = 0x47;
    meshes[3] = 0x48;
    effect->animates = 0;
    effect->life = 15;
    // @hack redundant: effect_deflect_start already checked for an item
    if (target && target->family == UNIT_ITEM) {
        // @hack redundant: the load at points[1] overwrites this matrix
        // before anything reads it
        matrix_load_at(&target->matrices[0], target->position);
        vector_set_length(&aim, (const Vector *)&target->matrices[0].m[8],
                          -1.0F);
    } else {
        vector_normalize(&aim, (const Vector *)&matrix->m[8]);
    }
    vector_copy3(&effect->deflect.facing, &aim);
    // keep the tilt and recompute yaw from the horizontal direction
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->deflect.facing, matrix);
    vector_set(&flat, effect->deflect.facing.x, 0.0F, effect->deflect.facing.z,
               0.0F);
    if (vector_dot_inline((const Vector *)&matrix->m[0], &flat) >= 0.0F) {
        effect->angles[1] =
            vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    } else {
        effect->angles[1] =
            -vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    }
    matrix_load_at(matrix, &unit->points[1].x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_transform_point(&matrix_current, &effect->position.x, &forward.x);
    effect->angles[2] = random_fraction() * TURN_RADIANS;
    for (unsigned int i = 0; i < 4; i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
    if (effect->unit->kind == CHAR_ARUB) {
        effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_ARUB_SOUND,
                     &effect->position, effect->unit - units, 0);
    } else {
        effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_ARUMA_SOUND,
                     &effect->position, effect->unit - units, 0);
    }
}

// effect_deflect_aruma_start for a CHAR_S_ARU or a CHAR_S_A_F. on a CHAR_S_A_F
// the effect moves to its carrier and draws from that one's model. it still
// stands and turns by the CHAR_S_A_F
void effect_deflect_s_aru_start(Effect *effect, Unit *unit, Unit *target)
{
    Matrix *matrix = unit->matrices;
    Vector forward;
    short meshes[4] = {0x49, 0x4a, 0x4b, 0x4c};
    Vector aim;
    Vector flat;
    vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
    if (effect->unit->kind == CHAR_S_A_F) {
        // @bug memory: the carrier goes untested. with none, this reads
        // units[UNIT_NONE], past the last unit. a carrier with no model leaves
        // model null, and the nodes below are added through it
#ifdef NGB_ARM64
        if (effect->unit->carrier >= UNITS) {
            fprintf(stderr, "task %d effect %d on unit %d without a carrier\n",
                    task_current, effect->kind, (int)(effect->unit - units));
            abort();
        }
#endif
        effect->model = units[effect->unit->carrier].model;
        effect->unit = &units[effect->unit->carrier];
    }
    effect->animates = 0;
    effect->life = 15;
    // @hack redundant: effect_deflect_start already checked for an item
    if (target && target->family == UNIT_ITEM) {
        // @hack redundant: target's matrix loaded, which the load at unit's
        // point below replaces unread
        matrix_load_at(&target->matrices[0], target->position);
        vector_set_length(&aim, (const Vector *)&target->matrices[0].m[8],
                          -1.0F);
    } else {
        vector_normalize(&aim, (const Vector *)&matrix->m[8]);
    }
    vector_copy3(&effect->deflect.facing, &aim);
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->deflect.facing, matrix);
    vector_set(&flat, effect->deflect.facing.x, 0.0F, effect->deflect.facing.z,
               0.0F);
    if (vector_dot_inline((const Vector *)&matrix->m[0], &flat) >= 0.0F) {
        effect->angles[1] =
            vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    } else {
        effect->angles[1] =
            -vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    }
    matrix_load_at(matrix, &unit->points[1].x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_transform_point(&matrix_current, &effect->position.x, &forward.x);
    effect->angles[2] = random_fraction() * TURN_RADIANS;
    for (unsigned int i = 0; i < 4; i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
    effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_S_ARU_SOUND, &effect->position,
                 effect->unit - units, 0);
}

// effect_deflect_aruma_start for a CHAR_MARUB, but 1.5 from its point
void effect_deflect_marub_start(Effect *effect, Unit *unit, Unit *target)
{
    Matrix *matrix = unit->matrices;
    Vector forward;
    short meshes[4];
    Vector aim;
    Vector flat;
    vector_set(&forward, 0.0F, 0.0F, 1.5F, 1.0F);
    meshes[0] = 0x7f;
    meshes[1] = 0x80;
    meshes[2] = 0x81;
    meshes[3] = 0x82;
    effect->animates = 0;
    effect->life = 15;
    // @hack redundant: effect_deflect_start already checked for an item
    if (target && target->family == UNIT_ITEM) {
        // @hack redundant: target's matrix loaded, which the load at unit's
        // point below replaces unread
        matrix_load_at(&target->matrices[0], target->position);
        vector_set_length(&aim, (const Vector *)&target->matrices[0].m[8],
                          -1.0F);
    } else {
        vector_normalize(&aim, (const Vector *)&matrix->m[8]);
    }
    vector_copy3(&effect->deflect.facing, &aim);
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->deflect.facing, matrix);
    vector_set(&flat, effect->deflect.facing.x, 0.0F, effect->deflect.facing.z,
               0.0F);
    if (vector_dot_inline((const Vector *)&matrix->m[0], &flat) >= 0.0F) {
        effect->angles[1] =
            vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    } else {
        effect->angles[1] =
            -vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    }
    matrix_load_at(matrix, &unit->points[1].x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_transform_point(&matrix_current, &effect->position.x, &forward.x);
    effect->angles[2] = random_fraction() * TURN_RADIANS;
    for (unsigned int i = 0; i < 4; i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
    effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_MARUB_SOUND, &effect->position,
                 effect->unit - units, 0);
}

// effect_deflect_aruma_start for a CHAR_WHIP, but from its third point. it also
// throws ten particles of kind EFFECT_PARRY the way the effect faces
void effect_deflect_whip_start(Effect *effect, Unit *unit, Unit *target)
{
    Matrix *matrix = unit->matrices;
    Vector forward;
    short meshes[4];
    Vector aim;
    Vector flat;
    vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
    meshes[0] = 0x2f;
    meshes[1] = 0x30;
    meshes[2] = 0x31;
    meshes[3] = 0x32;
    effect->animates = 0;
    effect->life = 15;
    // @hack redundant: effect_deflect_start already checked for an item
    if (target && target->family == UNIT_ITEM) {
        // @hack redundant: target's matrix loaded, which the load at unit's
        // point below replaces unread
        matrix_load_at(&target->matrices[0], target->position);
        vector_set_length(&aim, (const Vector *)&target->matrices[0].m[8],
                          -1.0F);
    } else {
        vector_normalize(&aim, (const Vector *)&matrix->m[8]);
    }
    vector_copy3(&effect->deflect.facing, &aim);
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->deflect.facing, matrix);
    vector_set(&flat, effect->deflect.facing.x, 0.0F, effect->deflect.facing.z,
               0.0F);
    if (vector_dot_inline((const Vector *)&matrix->m[0], &flat) >= 0.0F) {
        effect->angles[1] =
            vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    } else {
        effect->angles[1] =
            -vector_angle_radians((const Vector *)&matrix->m[8], &flat);
    }
    matrix_load_at(matrix, &unit->points[2].x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_transform_point(&matrix_current, &effect->position.x, &forward.x);
    effect->angles[2] = random_fraction() * TURN_RADIANS;
    for (unsigned int i = 0; i < 4; i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
    effect_sound(EFFECT_DEFLECT, EFFECT_DEFLECT_WHIP_SOUND, &effect->position,
                 effect->unit - units, 0);
    {
        Particle particle;
        particle_reset(&particle);
        vector_copy3(&particle.position, &effect->position);
        matrix_push(&effect->unit->matrices[0]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        Vector along;
        matrix_transform_direction(&matrix_current, &along.x, &axis_z.x);
        matrix_stack_pop();
        vector_scale(&along, &along, 0.2F);
        particle.velocity.x = along.x;
        particle.velocity.y = along.y;
        particle.velocity.z = along.z;
        Vector spread;
        vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
        particle.life = 15;
        particle.color = color_pack(effect_colors[1]);
        particle.fall = 1.2F;
        particle.kind = EFFECT_PARRY;
        particle.trail_count = 5;
        particle.effect_unit = unit;
        for (int i = 0; i < particle.trail_count; i++) {
            vector_copy3(&particle.trail[i], &particle.position);
        }
        for (int i = 0; i < 10; i++) {
            particle_emit(trail_particles, &particle, &spread.x);
        }
    }
}

#define EFFECT_MARUB_BALL_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0xb)
#define EFFECT_MARUB_BALL_LASTING_SOUND                                        \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0xd)
#define EFFECT_MARUB_BALL_BURST_SOUND                                          \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0xc)
#define EFFECT_MARUB_BEAM_SOUND                                                \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0x1f) |               \
     SOUND_CUT_BY_HIT)
#define EFFECT_MARUB_PILLAR_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0x21)

#define EFFECT_MARUB_BALL_BURST_RUMBLE_KIND 0xee
#define EFFECT_MARUB_BALL_BURST_RUMBLE_PRIORITY 5

// PILLAR accepts any unit and needs a visible CHAR_MARUB. the first match
// becomes other. all other variants need an item and use its first owner as
// other. they index item_states without checking the family. BALL_BURST also
// takes that owner as its unit.
//
// a missing owner or a failed search for CHAR_MARUB releases the effect. failed
// node allocations leave null slots
void effect_marub_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    int index;
    if (*variant == EFFECT_MARUB_PILLAR) {
        index = -1;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_MARUB && units[i].shown) {
                index = i;
                break;
            }
        }
        if (index < 0) {
            effect_release(effect);
            return;
        }
    } else {
        index = item_states[units[(unsigned char)(unit - units)].record]
                    .first_owner;
        if (index >= UNITS) {
            effect_release(effect);
            return;
        }
    }
    effect->start_data = (void *)variant; // nothing reads it
    effect->animates = 0;
    effect->variant = *variant;
    effect->other = &units[index];
    switch (effect->variant) {
    case EFFECT_MARUB_BALL: {
        short meshes[3] = {0x4e, 0x4f, 0x50};
        effect->model = units[index].model;
        effect->life = 80;
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        // @hack redundant: velocity, which EFFECT_MARUB_BALL never reads
        vector_subtract(&effect->velocity, &units[0].positions[0],
                        &effect->position);
        vector_set_length(&effect->velocity, &effect->velocity, 0.2F);
        effect->marub_ball.copy_turn = 0.0F;
        effect->marub_ball.other_copy_turn = 0.0F;
        effect->marub_ball.pad_8[0] = 0.0F;
        effect->marub_ball.pad_8[1] = 0.0F;
        effect_sound(EFFECT_MARUB, EFFECT_MARUB_BALL_SOUND, &effect->position,
                     unit - units, 0);
        effect_sound(EFFECT_FIRE_NINPO, EFFECT_MARUB_BALL_LASTING_SOUND,
                     &effect->position, effect->unit - units, 0);
        for (unsigned int i = 0; i < 3; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[i]);
        }
        break;
    }
    case EFFECT_MARUB_BALL_BURST:
        effect->model = units[index].model;
        effect->unit = &units[index];
        effect->life = 50;
        vector_copy3(&effect->position, &unit->positions[0]);
        // each call writes four consecutive floats starting at the named field
        floats4_set(&effect->marub_ball_burst.spread_alpha, 1.0F, 1.0F, 1.0F,
                    1.0F);
        floats4_set(&effect->marub_ball_burst.unk_0, 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->marub_ball_burst.spread_scale, 1.6F, 1.6F, 1.6F,
                   1.6F);
        vector_scale(&effect->marub_ball_burst.pair_scale,
                     &effect->marub_ball_burst.spread_scale, 2.2F);
        effect->marub_ball_burst.pair_turn = random_fraction() * TURN_RADIANS;
        effect->marub_ball_burst.other_pair_turn =
            random_fraction() * TURN_RADIANS;
        vector_set(&effect->marub_ball_burst.column_turns, 0.0F, 0.0F,
                   TURN_RADIANS / 4, TURN_RADIANS / 4);
        effect->marub_ball_burst.column_turn_steps.x =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 24);
        effect->marub_ball_burst.column_turn_steps.y =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 32);
        effect->marub_ball_burst.column_turn_steps.z =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
        effect->marub_ball_burst.column_turn_steps.w =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 48);
        for (int i = 0; i < 4; i++) {
            effect->marub_ball_burst.column_widths[i] =
                random_fraction() * 0.2F + 1.0F;
        }
        channels_stop(EFFECT_MARUB_BALL_LASTING_SOUND);
        effect_sound(EFFECT_MARUB, EFFECT_MARUB_BALL_BURST_SOUND,
                     &effect->position, unit - units, 0);
        rumble_request_set(player_pads[0], EFFECT_MARUB_BALL_BURST_RUMBLE_KIND,
                           EFFECT_MARUB_BALL_BURST_RUMBLE_PRIORITY,
                           unit - units, unit->position);
        break;
    case EFFECT_MARUB_BEAM_Y:
    case EFFECT_MARUB_BEAM_X:
        effect->model = units[index].model;
        effect->life = -1;
        // two different meshes of the draw's 0x5f to 0x63
        effect->frame = rand() % 5;
        effect->second_frame = rand() % 5;
        while (effect->second_frame == effect->frame) {
            effect->second_frame = rand() % 5;
        }
        vector_set(&effect->marub_beam.beam_scale, 1.0F, 1.6F, 1.0F, 1.0F);
        effect->marub_beam.beam_turn = random_fraction() * (TURN_RADIANS / 4);
        effect->marub_beam.end_copy_turns[0] =
            random_fraction() * (TURN_RADIANS / 4);
        effect->marub_beam.end_copy_turns[1] =
            random_fraction() * (TURN_RADIANS / 4);
        effect->marub_beam.pad_2c = 0.0F;
        effect->marub_beam.beam_turn_step =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 80);
        effect->marub_beam.end_copy_turn_steps[0] =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
        effect->marub_beam.end_copy_turn_steps[1] =
            (random_fraction() - 0.5F) * -(TURN_RADIANS / 40);
        effect->marub_beam.unk_3c =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
        effect_sound(EFFECT_MARUB, EFFECT_MARUB_BEAM_SOUND, &unit->positions[0],
                     unit - units, 0);
        break;
    case EFFECT_MARUB_FLASH: {
        effect->model = effect->unit->model;
        effect->life = 15;
        vector_copy3(&effect->marub_flash.burst_point,
                     &effect->unit->points[2]);
        Vector toward;
        vector_subtract(&toward, &camera.position, &camera.target);
        vector_set_length(&toward, &toward, 1.4F);
        vector_add(&effect->marub_flash.near_point,
                   &effect->marub_flash.burst_point, &toward);
        vector_set(&effect->marub_flash.widening_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->marub_flash.facing_copy_scale, 1.0F, 1.0F, 1.0F,
                   1.0F);
        vector_set(&effect->marub_flash.widening_facing_copy_scale, 1.0F, 0.3F,
                   1.0F, 1.0F);
        effect->nodes[0] = model_node_add(effect->model, 0x65);
        break;
    }
    case EFFECT_MARUB_SHRINKING_BURST:
        effect->model = effect->unit->model;
        effect->life = 15;
        vector_copy3(&effect->marub_shrinking_burst.burst_point,
                     &effect->unit->positions[0]);
        vector_set(&effect->marub_shrinking_burst.mesh_scale, 3.0F, 3.0F, 3.0F,
                   1.0F);
        effect_marub_emit_burst(0, effect->unit->position);
        break;
    case EFFECT_MARUB_PILLAR: {
        short meshes[2] = {0x69, 0x59};
        effect->model = effect->other->model;
        effect->life = 60;
        vector_copy3(&effect->position, &unit->positions[0]);
        effect->marub_pillar.pillar_size = 1.2F;
        for (unsigned int i = 0; i < 2; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[i]);
        }
        effect_sound(EFFECT_MARUB, EFFECT_MARUB_PILLAR_SOUND, &effect->position,
                     unit - units, 0);
        break;
    }
    case EFFECT_MARUB_PART_DRIFT:
        effect->model = effect->unit->model;
        // @hack redundant: animates cleared again
        effect->animates = 0;
        effect->life = 90;
        break;
    case EFFECT_MARUB_BURST:
        effect->model = effect->unit->model;
        effect->life = 1;
        effect_marub_emit_burst(0, effect->unit->position);
        break;
    }
}

// at this distance from the carrier, the facing and animated Mario meshes reach
// unit height
#define EFFECT_ARUMA_SCALE_DISTANCE 5.6F

// other supplies the model. glows use the unit itself. EFFECT_ARUMA_MARIO_HOLD
// uses the attacking item's carrier or owner and transfers the effect to that
// character. other variants use the original item's carrier or owner.
//
// a missing character or model releases the effect. EFFECT_ARUMA_S_ARU variants
// also require CHAR_S_ARU. failed node allocations leave null slots
void effect_aruma_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    unsigned short kind;
    unsigned short set;
    Unit *carrier;
    if (!variant) {
        effect_release(effect);
        return;
    }
    effect->start_data = (void *)variant; // nothing reads it
    effect->animates = 0;
    unsigned short chosen = *variant;
    effect->variant = chosen;
    if (chosen < EFFECT_ARUMA_S_ARU) {
        if (unit->family == UNIT_CHARACTER) {
            // @bug logic: EFFECT_ARUMA_MARIO_HOLD needs the kind of the
            // character whose item strikes unit. with unit's own, it is
            // released unless the two are of one kind
            kind = unit->kind;
        } else {
            carrier = item_unit_carrier_or_owner(unit);
            if (!carrier) {
                effect_release(effect);
                return;
            }
            kind = carrier->kind;
        }
        set = 0;
    } else {
        kind = CHAR_S_ARU;
        set = 1;
    }
    switch (chosen) {
    case EFFECT_ARUMA_LONG_GLOW:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LONG_GLOW:
        if (unit->kind != kind || !unit->model) {
            break;
        }
        effect->other = unit;
        effect->model = unit->model;
        effect->life = 140;
        effect->aruma_glow_words.opaque_age = 60;
        effect->aruma_glow_words.fade_out_age = 130;
        effect->aruma_glow_words.start_motion = unit->motion;
        effect->aruma_glow_words.cut_short = 0;
        effect->aruma_glow.fixed_scale = 0.5F;
        effect->aruma_glow.unk_4 = 0.5F;
        effect->aruma_glow.unk_8 = 0.5F;
        effect->aruma_glow.glow_alpha = 0.0F;
        vector_set(&effect->aruma_glow.glow_scale, 0.5F, 0.5F, 0.5F, 0.0F);
        if (kind == CHAR_S_ARU) {
            Vector offset;
            vector_set(&offset, 0.0F, 0.75F, 0.3F, 1.0F);
            matrix_load_at(&effect->unit->matrices[0],
                           &effect->unit->points[0].x);
            matrix_rotate_by(effect->unit->matrices[UNIT_OWN_MATRICES].m);
            matrix_current_transform_point(&effect->position.x, &offset.x);
        }
        return;
    case EFFECT_ARUMA_BALL:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL: {
        carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->kind != kind || !carrier->model) {
            break;
        }
        effect->other = carrier;
        effect->model = carrier->model;
        effect->life = -1;
        floats3_copy(&effect->position.x, effect->unit->position);
        vector_set(&effect->aruma_ball.pad_0, 0.0F, 0.0F, 0.0F, 0.0F);
        effect->aruma_ball.stretch_alpha = 1.0F;
        effect->aruma_ball.turn = random_fraction() * TURN_RADIANS;
        short meshes[2][6] = {
            {0x4b, 0x4c, 0x4d, 0x83, 0x84, 0x85},
            {0x4f, 0x50, 0x51, 0x87, 0x88, 0x89},
        };
        for (int i = 0; i < 6; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[set][i]);
        }
        return;
    }
    case EFFECT_ARUMA_LASER:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER: {
        carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->kind != kind || !carrier->model) {
            break;
        }
        effect->other = carrier;
        effect->model = carrier->model;
        effect->life = -1;
        floats3_copy(&effect->position.x, effect->unit->position);
        vector_set(&effect->aruma_laser.pad_0[0], 0.0F, 0.0F, 0.0F, 0.0F);
        effect->aruma_laser.turn = random_fraction() * TURN_RADIANS;
        trail_start(unit, TRAIL_BANDS, 1, 0);
        unit_trail_set(EFFECT_BAND_TRAIL, unit, TRAIL_SET_HOLD, 0);
        short meshes[2][4] = {
            {0x4e, 0x4f, 0x51, 0x52},
            {0x52, 0x53, 0x55, 0x56},
        };
        for (int i = 0; i < 4; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[set][i]);
        }
        return;
    }
    case EFFECT_ARUMA_MARIO:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO: {
        carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->kind != kind || !carrier->model) {
            break;
        }
        effect->other = carrier;
        effect->unit = unit;
        effect->model = carrier->model;
        effect->life = -1;
        floats3_copy(&effect->position.x, carrier->position);
        float length =
            (vector_distance(&carrier->positions[0], &unit->positions[0]) *
             (1.0F / EFFECT_ARUMA_SCALE_DISTANCE));
        vector_set(&effect->aruma_mario.facing_scale, 0.0F, length, 1.0F, 1.0F);
        vector_set(&effect->aruma_mario.still_mesh_scale, 1.0F, 1.0F, 1.0F,
                   0.0F);
        vector_set(&effect->aruma_mario.animated_scale, 1.0F, length, 1.0F,
                   0.0F);
        effect->aruma_mario_words.fade_out_age = 0;
        return;
    }
    case EFFECT_ARUMA_MARIO_HOLD:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO_HOLD:
        // @hack redundant: effect_start never passes a null unit
        if (!unit) {
            break;
        }
        for (int i = 0; i < CONTACT_STRIKES; i++) {
            ContactStrike *strike = &unit->contacts[0].strikes[i];
            if (strike->used) {
                Unit *striker = &units[strike->striker];
                if (striker->family == UNIT_ITEM &&
                    (striker->kind == ITEM_AR_MARIO ||
                     striker->kind == ITEM_SA_MARIO ||
                     striker->kind == ITEM_AB_MARIO)) {
                    carrier = item_unit_carrier_or_owner(striker);
                    if (!carrier || carrier->kind != kind || !carrier->model) {
                        break;
                    }
                    effect->unit = carrier;
                    effect->other = carrier;
                    effect->model = carrier->model;
                    effect->life = -1;
                    effect->aruma_mario_hold_words.fading_out = 0;
                    vector_set(&effect->aruma_mario_hold.first_pair_scale, 1.0F,
                               1.0F, 1.0F, 0.0F);
                    vector_set(&effect->aruma_mario_hold.second_pair_scale,
                               1.0F, 1.0F, 1.0F, 0.0F);
                    vector_set(&effect->aruma_mario_hold.facing_pair_scale,
                               1.0F, 1.0F, 1.0F, 0.0F);
                    return;
                }
            }
        }
        break;
    case EFFECT_ARUMA_SHORT_GLOW:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_SHORT_GLOW:
        if (unit->kind != kind || !unit->model) {
            break;
        }
        effect->other = unit;
        effect->model = unit->model;
        effect->life = 75;
        effect->aruma_glow_words.opaque_age = 10;
        effect->aruma_glow_words.fade_out_age = 65;
        effect->aruma_glow.fixed_scale = 0.5F;
        effect->aruma_glow.unk_4 = 0.5F;
        effect->aruma_glow.unk_8 = 0.5F;
        effect->aruma_glow.glow_alpha = 0.0F;
        vector_set(&effect->aruma_glow.glow_scale, 0.5F, 0.5F, 0.5F, 0.0F);
        return;
    case EFFECT_ARUMA_BALL_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST:
        carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->kind != kind || !carrier->model) {
            break;
        }
        effect->other = carrier;
        effect->model = carrier->model;
        effect->life = 9;
        // nothing reads this velocity
        floats3_copy(&effect->vectors[0].x, unit->velocity_before);
        return;
    case EFFECT_ARUMA_LASER_BURST:
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST:
        carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->kind != kind || !carrier->model) {
            break;
        }
        effect->other = carrier;
        effect->model = carrier->model;
        effect->life = 6;
        // nothing reads this velocity
        floats3_copy(&effect->vectors[0].x, unit->velocity_before);
        return;
    default:
        return;
    }
    effect_release(effect);
}
