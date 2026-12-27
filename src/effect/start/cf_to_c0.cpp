// the starts of EFFECT_S_DOK, EFFECT_DOKU, EFFECT_DA_STAMP, EFFECT_DAINA_HIT,
// EFFECT_DAINA_PLAYER, kind 0xd1, EFFECT_WEAPON_OVERLAY, EFFECT_KATANA_SWELL,
// EFFECT_ZANBA, EFFECT_BOKU, EFFECT_YOTO, EFFECT_KOKU and EFFECT_FU_SYURI

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/query.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

// launch homing effects for S_DOK, Doku and Yoto within 20 degrees of y, then
// align the y axis with the launch direction
#define THROW_TILT_LEAST 1.2217305F // 70 degrees, in radians
#define THROW_TILT_SPREAD 0.6981318F // 40 degrees, in radians

void effect_boku_burst_start(Effect *effect, Unit *unit);
void effect_fu_syuri_sparks_start(Effect *effect);

// EFFECT_S_DOK_SOUNDING, EFFECT_S_DOK_HOMING and EFFECT_S_DOK_FLASH move to the
// first ITEM_SD_SW, and keep unit as other. the last two start at a point of
// the sword's part 0
void effect_s_dok_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    unsigned short state = *variant;
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY || !effect->unit->model) {
        effect_release(effect);
        return;
    }
    effect->s_dok_words.state = state;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    if (effect->s_dok_words.state == EFFECT_S_DOK_FLASH ||
        effect->s_dok_words.state == EFFECT_S_DOK_HOMING) {
        effect->unit = 0;
        int i;
        Unit *sword;
        for (i = 0, sword = units; i < UNITS; i++, sword++) {
            if (sword->family == UNIT_ITEM && sword->kind == ITEM_SD_SW) {
                effect->unit = sword;
                break;
            }
        }
        if (!effect->unit || !effect->unit->model) {
            effect_release(effect);
            return;
        }
        effect->other = unit;
        effect->model = effect->unit->model;
    }
    // @hack spelling: the switch lists its cases out of order
    switch (effect->s_dok_words.state) {
    case EFFECT_S_DOK_FIRE: {
        effect->life = 75;
        // this sets unk_0 and the alpha that follows it
        floats4_set(effect->s_dok_fire.unk_0, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->other = 0;
        int i;
        Unit *fire;
        for (i = 0, fire = units; i < UNITS; i++, fire++) {
            if (fire->family == UNIT_ITEM && fire->kind == ITEM_SD_FIRE) {
                effect->other = fire;
                break;
            }
        }
        if (effect->other) {
            return;
        }
        break;
    }
    case EFFECT_S_DOK_SWORD:
        // @hack redundant: frame, unread while animates is clear
        effect->frame = 7;
        return;
    case EFFECT_S_DOK_TRAIL: {
        unsigned char carrier = effect->unit->carrier;
        if (carrier == UNIT_NONE) {
            int i;
            Unit *character;
            for (i = 0, character = units; i < UNITS; i++, character++) {
                if (character->family == UNIT_CHARACTER &&
                    character->kind == CHAR_S_DOK) {
                    effect->other = character;
                    break;
                }
            }
            if (i < UNITS) {
                return;
            }
        } else {
            effect->other = &units[carrier];
            // @hack redundant: trail_on cleared, as effect_reset left it
            effect->s_dok_trail_words.trail_on = 0;
            return;
        }
        break;
    }
    case EFFECT_S_DOK_SOUNDING: {
        effect->unit = 0;
        effect->other = unit;
        int i;
        Unit *sword;
        for (i = 0, sword = units; i < UNITS; i++, sword++) {
            if (sword->family == UNIT_ITEM && sword->kind == ITEM_SD_SW) {
                effect->unit = sword;
                break;
            }
        }
        if (!effect->unit) {
            break;
        }
        // @hack redundant: the life set to -1 again, as before the switch
        effect->life = -1;
        // @hack redundant: sword_motion, which nothing reads
        effect->s_dok_sword_sound_words.sword_motion = effect->unit->motion;
        effect->s_dok_sword_sound_words.other_motion = unit->motion;
        effect_sound(EFFECT_S_DOK, EFFECT_S_DOK_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_S_DOK_FLASH: {
        Vector offset;
        vector_set(&offset, 0.0F, -1.2F, -0.1F, 0.0F);
        effect->life = 13;
        // @hack redundant: here and for EFFECT_S_DOK_HOMING, the position
        // copied from the unit, which the transform below replaces
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES]);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        // @hack redundant: ahead, the point 1 along the current matrix's z,
        // which nothing reads
        Vector ahead;
        matrix_current_transform_point(&ahead.x, &axis_z.x);
        vector_set(&effect->s_dok_flash.mesh_scale, 0.8F, 0.8F, 0.8F, 1.0F);
        effect->nodes[0] = model_node_add(effect->model, 8);
        effect_request(EFFECT_SHADE_FLASH, 0, 0, 1);
        return;
    }
    case EFFECT_S_DOK_HOMING: {
        Vector offset;
        vector_set(&offset, 0.0F, -0.8F, -0.1F, 0.0F);
        effect->life = 12;
        effect->s_dok_homing.mesh_scale.x = 0.2F;
        effect->s_dok_homing.mesh_scale.y = 0.2F;
        effect->s_dok_homing.mesh_scale.z = 0.2F;
        effect->s_dok_homing.mesh_scale.w = 1.0F;
        effect->s_dok_homing_words.trail_mesh = 10;
        effect->s_dok_homing.trail_width = 0.06F;
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES]);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        Vector out;
        floats3_subtract(&out.x, &effect->position.x, effect->unit->position);
        // turn the throw's y axis from the sword toward the effect
        float turn = random_fraction() * TURN_RADIANS;
        float tilt = random_fraction() * THROW_TILT_SPREAD + THROW_TILT_LEAST;
        float tilt_cos = cos(tilt);
        float turn_cos = cos(turn);
        float turn_sin = sin(turn);
        effect->velocity.x = turn_cos * tilt_cos;
        effect->velocity.y = sin(tilt);
        effect->velocity.z = turn_sin * tilt_cos;
        Vector direction;
        vector_normalize(&direction, &out);
        Vector axis;
        vector_cross(&axis, &axis_y, &direction);
        vector_normalize(&axis, &axis);
        __declspec(align(16)) Matrix turned;
        matrix_base_get(&turned);
        matrix_rotate_axis_angle_in(&turned, &axis.x,
                                    vector_angle_units(&axis_y, &direction));
        point_transform(&effect->velocity.x, &effect->velocity.x, &turned);
        vector_set_length(&effect->velocity, &effect->velocity, 0.5F);
        trail_start(effect->unit, TRAIL_EFFECT_BANDS, 1, effect);
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_HOLD, effect);
        return;
    }
    }
    effect_release(effect);
}

#define EFFECT_DOKU_BURST_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_DOKU, 0x1b)
#define EFFECT_DOKU_SWORD_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_DOKU, 0x2a)

// EFFECT_DOKU_SOUNDING, EFFECT_DOKU_HOMING and EFFECT_DOKU_FLASH move to the
// first ITEM_DO_SW, and keep unit as other. the last two start at a point of
// the sword's part 0
void effect_doku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    unsigned short state = *variant;
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY || !effect->unit->model) {
        effect_release(effect);
        return;
    }
    effect->doku_words.state = state;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    if (effect->doku_words.state == EFFECT_DOKU_FLASH ||
        effect->doku_words.state == EFFECT_DOKU_HOMING) {
        effect->unit = 0;
        int i;
        Unit *sword;
        for (i = 0, sword = units; i < UNITS; i++, sword++) {
            if (sword->family == UNIT_ITEM && sword->kind == ITEM_DO_SW) {
                effect->unit = sword;
                break;
            }
        }
        if (!effect->unit || !effect->unit->model) {
            effect_release(effect);
            return;
        }
        effect->other = unit;
        effect->model = effect->unit->model;
    }
    // @hack spelling: the switch lists EFFECT_DOKU_FLASH before
    // EFFECT_DOKU_HOMING, against numeric order
    switch (effect->doku_words.state) {
    case EFFECT_DOKU_FIRE: {
        effect->life = 90;
        // this sets unk_0 and the alpha that follows it
        floats4_set(effect->doku_fire.unk_0, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->other = 0;
        int i;
        Unit *fire;
        for (i = 0, fire = units; i < UNITS; i++, fire++) {
            if (fire->family == UNIT_ITEM && fire->kind == ITEM_DO_FIRE) {
                effect->other = fire;
                break;
            }
        }
        if (effect->other) {
            return;
        }
        break;
    }
    case EFFECT_DOKU_BURST:
        effect->life = 60;
        vector_set(&effect->doku_burst.mesh_scales[0], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->doku_burst.mesh_scales[1], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->doku_burst.mesh_scales[2], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->doku_burst.mesh_scales[3], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->doku_burst.mesh_scales[4], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->doku_burst.mesh_scales[5], 1.0F, 1.0F, 1.0F, 1.0F);
        if (effect->unit->kind == CHAR_DOKU) {
            effect_sound(EFFECT_DOKU, EFFECT_DOKU_BURST_SOUND,
                         &effect->position, unit - units, 0);
        }
        return;
    case EFFECT_DOKU_PUFFS:
        return;
    case EFFECT_DOKU_SOUNDING: {
        effect->unit = 0;
        effect->other = unit;
        int i;
        Unit *sword;
        for (i = 0, sword = units; i < UNITS; i++, sword++) {
            if (sword->family == UNIT_ITEM && sword->kind == ITEM_DO_SW) {
                effect->unit = sword;
                break;
            }
        }
        if (!effect->unit) {
            break;
        }
        // @hack redundant: the life set to -1 again, as before the switch
        effect->life = -1;
        // @hack redundant: the motions, which nothing reads. the first update
        // ends the effect
        effect->words[1] = effect->unit->motion;
        effect->words[2] = unit->motion;
        effect_sound(EFFECT_DOKU, EFFECT_DOKU_SWORD_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_DOKU_FLASH: {
        Vector offset;
        vector_set(&offset, 0.0F, -0.8F, -0.1F, 0.0F);
        effect->life = 13;
        // @hack redundant: here and for EFFECT_DOKU_HOMING, the position copied
        // from the unit, which the transform below replaces
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES]);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        // @hack redundant: ahead, the point 1 along the current matrix's z,
        // which nothing reads
        Vector ahead;
        matrix_current_transform_point(&ahead.x, &axis_z.x);
        vector_set(&effect->doku_flash.mesh_scale, 0.8F, 0.8F, 0.8F, 1.0F);
        effect->nodes[0] = model_node_add(effect->model, 5);
        effect_request(EFFECT_SHADE_FLASH, 0, 0, 1);
        return;
    }
    case EFFECT_DOKU_HOMING: {
        Vector offset;
        vector_set(&offset, 0.0F, -0.6F, -0.1F, 0.0F);
        effect->life = 12;
        effect->doku_homing.mesh_scale.x = 0.2F;
        effect->doku_homing.mesh_scale.y = 0.2F;
        effect->doku_homing.mesh_scale.z = 0.2F;
        effect->doku_homing.mesh_scale.w = 1.0F;
        effect->doku_homing_words.trail_mesh = 7;
        effect->doku_homing.trail_width = 0.06F;
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES]);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        Vector out;
        floats3_subtract(&out.x, &effect->position.x, effect->unit->position);
        // turn the throw's y axis from the sword toward the effect
        float turn = random_fraction() * TURN_RADIANS;
        float tilt = random_fraction() * THROW_TILT_SPREAD + THROW_TILT_LEAST;
        float tilt_cos = cos(tilt);
        float turn_cos = cos(turn);
        float turn_sin = sin(turn);
        effect->velocity.x = turn_cos * tilt_cos;
        effect->velocity.y = sin(tilt);
        effect->velocity.z = turn_sin * tilt_cos;
        Vector direction;
        vector_normalize(&direction, &out);
        Vector axis;
        vector_cross(&axis, &axis_y, &direction);
        vector_normalize(&axis, &axis);
        __declspec(align(16)) Matrix turned;
        matrix_base_get(&turned);
        matrix_rotate_axis_angle_in(&turned, &axis.x,
                                    vector_angle_units(&axis_y, &direction));
        point_transform(&effect->velocity.x, &effect->velocity.x, &turned);
        vector_set_length(&effect->velocity, &effect->velocity, 0.5F);
        trail_start(effect->unit, TRAIL_EFFECT_BANDS, 1, effect);
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_HOLD, effect);
        return;
    }
    }
    effect_release(effect);
}

void effect_da_stamp_start(Effect *effect)
{
    effect->other = 0;
    int i;
    Unit *stamp;
    for (i = 0, stamp = units; i < UNITS; i++, stamp++) {
        if (stamp->family == UNIT_ITEM && stamp->kind == ITEM_DA_STAMP) {
            effect->other = stamp;
            break;
        }
    }
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->da_stamp.first_scale, 0.5F, 1.0F, 0.5F, 1.0F);
    vector_set(&effect->da_stamp.second_scale, 0.75F, 1.0F, 0.75F, 1.0F);
    vector_set(&effect->da_stamp.tall_scale, 0.5F, 0.25F, 0.5F, 1.0F);
    vector_set(&effect->da_stamp.unk_50, 0.0F, 0.1F, 0.0F, 1.0F);
    // @hack redundant: fade_age cleared, as effect_reset left it
    effect->da_stamp_words.fade_age = 0;
}

void effect_daina_hit_start(Effect *effect, Unit *unit, Unit *owner)
{
    if (unit->family != UNIT_CHARACTER && unit->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_ITEM) {
        unit = item_unit_carrier_or_owner(unit);
    }
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_DAINA) {
        effect_release(effect);
        return;
    }
    effect->other = unit;
    effect->unit = owner;
    effect->model = unit->model;
    effect->animates = 0;
    // @hack redundant: at_end is unused while animation is off
    effect->at_end = EFFECT_LOOP_AT_END;
    effect->life = 45;
    effect->daina_hit_words.burst_end_age = 12;
    effect->daina_hit_words.scatter_end_age = 12;
    effect->daina_hit_words.shapes_start_age = 12;
    // @hack redundant: this kind ignores the position calculated 0.3 units from
    // the owner toward the camera
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, owner->position);
    vector_set_length(&toward, &toward, 0.3F);
    floats3_add(&effect->position.x, effect->unit->position, &toward.x);
}

void effect_daina_player_start(Effect *effect, Unit *unit)
{
    if (unit->family != UNIT_CHARACTER && unit->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_ITEM) {
        unit = item_unit_carrier_or_owner(unit);
    }
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_DAINA) {
        effect_release(effect);
        return;
    }
    effect->unit = &units[0];
    effect->other = unit;
    effect->model = unit->model;
    effect->animates = 0;
    // @hack redundant: at_end is unused while animation is off
    effect->at_end = EFFECT_LOOP_AT_END;
    effect->life = 70;
    // @hack redundant: this kind ignores the position calculated 0.3 units from
    // the player toward the camera
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, units[0].position);
    vector_set_length(&toward, &toward, 0.3F);
    floats3_add(&effect->position.x, effect->unit->position, &toward.x);
}

void effect_d1_start(Effect *effect, Unit *unit)
{
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = -1;
    for (int i = 0; i < EFFECT_D1_MESHES; i++) {
        effect->kind_d1.meshes[i].offset = 0.2F;
        effect->kind_d1.meshes[i].height = random_fraction() * 0.4F + 0.8F;
        effect->kind_d1.meshes[i].turn = random_fraction() * TURN_RADIANS;
        effect->kind_d1.meshes[i].alpha = 1.0F;
        effect->kind_d1_words.steps_left[i] = rand() % 20 + 20;
    }
}

void effect_weapon_overlay_start(Effect *effect, Unit *unit)
{
    effect->unit = unit_carried_item(unit, 0);
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    effect->other = unit;
    effect->model = effect->unit->model;
    effect->variant = unit->motion;
    // @hack redundant: at_end is unused while animation is off
    effect->at_end = EFFECT_HOLD_AT_END;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->weapon_overlay.scale, 1.0F, 1.0F, 1.0F, 1.0F);
}

#define EFFECT_KATANA_SWELL_KATANA_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_KATANA, 0x1b)
#define EFFECT_KATANA_SWELL_SKATA_SOUND                                        \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_KATANA, 0x1c)

void effect_katana_swell_start(Effect *effect, Unit *unit)
{
    effect->unit = unit_carried_item(unit, 0);
    if (!effect->unit || effect->unit->family != UNIT_ITEM ||
        (effect->unit->kind != ITEM_KATANA &&
         effect->unit->kind != ITEM_SKATA && effect->unit->kind != ITEM_SABER &&
         effect->unit->kind != ITEM_SSABE &&
         effect->unit->kind != ITEM_E_KATA &&
         effect->unit->kind != ITEM_E_SKATA &&
         effect->unit->kind != ITEM_E_SABER &&
         effect->unit->kind != ITEM_E_SSABE)) {
        effect_release(effect);
        return;
    }
    effect->other = unit;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = 65;
    // @hack redundant: this kind ignores variant
    effect->variant = 1;
    floats3_copy(&effect->position.x, unit->position);
    effect->katana_swell_words.start_motion = unit->motion;
    vector_set(&effect->katana_swell.facing_scale, 2.0F, 0.0F, 2.0F, 0.0F);
    vector_set(&effect->katana_swell.unk_50, 2.0F, 2.0F, 2.0F, 0.0F);
    vector_set(&effect->katana_swell.spin_scale, 1.0F, 1.0F, 1.0F, 0.0F);
    // @hack redundant: the spins and their steps cleared, and then each set
    floats4_set(&effect->katana_swell.first_spin, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->katana_swell.first_spin = random_fraction() * TURN_RADIANS;
    effect->katana_swell.first_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    effect->katana_swell.second_spin = random_fraction() * TURN_RADIANS;
    effect->katana_swell.second_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    // @hack redundant: the rest normal of a character that carries unit, from
    // which effect_katana_swell_draw only works out a vector that nothing
    // reads
    unit_ground_normals_get(0, &effect->katana_swell.carrier_normal.x,
                            unit->carrier);
    unsigned short kind = effect->unit->kind;
    if (kind == ITEM_KATANA || kind == ITEM_SABER || kind == ITEM_E_KATA ||
        kind == ITEM_E_SABER) {
        effect_sound(EFFECT_SPARK, EFFECT_KATANA_SWELL_KATANA_SOUND,
                     &units[0].positions[0], unit - units, 0);
    } else {
        effect_sound(EFFECT_SPARK, EFFECT_KATANA_SWELL_SKATA_SOUND,
                     &units[0].positions[0], unit - units, 0);
    }
}

#define EFFECT_ZANBA_ONCE_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0xf)
#define EFFECT_ZANBA_THREE_TIMES_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0x10)

void effect_zanba_start(Effect *effect, Unit *unit)
{
    float turns[EFFECT_ZANBA_PASSES] = {0.0F, -(TURN_RADIANS / 16),
                                        TURN_RADIANS / 16};
    effect->unit = unit_carried_item(unit, 0);
    if (!effect->unit || effect->unit->family != UNIT_ITEM ||
        (effect->unit->kind != ITEM_ZANBA &&
         effect->unit->kind != ITEM_E_ZANBA &&
         effect->unit->kind != ITEM_E_ZANBA2 &&
         effect->unit->kind != ITEM_E_ZANBA3)) {
        effect_release(effect);
        return;
    }
    effect->other = unit;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = 26;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&effect->zanba.scale, 1.0F, 1.0F, 0.5F, 0.0F);
    unit_offset_point(&effect->position.x, effect->other);
    effect->zanba_words.carrier_motion = effect->other->motion;
    // @hack redundant: rest_normal, which nothing reads
    unit_ground_normals_get(0, &effect->zanba.rest_normal.x, 0);
    for (int i = 0; i < EFFECT_ZANBA_PASSES; i++) {
        floats3_copy(&effect->zanba.pass_points[i].x, &effect->position.x);
        matrix_load_at(&effect->other->matrices[0],
                       &effect->zanba.pass_points[i].x);
        matrix_rotate_y_radians(turns[i]);
        __declspec(align(16)) Matrix turned;
        matrix_current_get(&turned);
        vector_normalize(&effect->zanba.pass_directions[i],
                         (Vector *)&turned.m[MATRIX_ROW_Z]);
    }
    switch (effect->zanba_words.carrier_motion) {
    case EFFECT_ZANBA_MOTION_ONCE:
        effect_sound(EFFECT_ZANBA, EFFECT_ZANBA_ONCE_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        break;
    case EFFECT_ZANBA_MOTION_THREE_TIMES:
        effect_sound(EFFECT_ZANBA, EFFECT_ZANBA_THREE_TIMES_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        break;
    }
}

#define EFFECT_BOKU_START_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0x13)

void effect_boku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    unsigned short state = *variant;
    if (!unit) {
        effect_release(effect);
        return;
    }
    effect->boku_words.state = state;
    switch (state) {
    case EFFECT_BOKU_BURST: {
        effect->other = unit;
        Unit *item = unit_carried_item(unit, 0);
        effect->unit = item;
        if (!item || item->family != UNIT_ITEM ||
            (item->kind != ITEM_BOKU && item->kind != ITEM_BOKUX &&
             item->kind != ITEM_E_BOKU && item->kind != ITEM_E_BOKUX)) {
            effect_release(effect);
            return;
        }
        effect_boku_burst_start(effect, item);
        effect_sound(EFFECT_BOKU, EFFECT_BOKU_START_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_BOKU_LOW_HEALTH:
        effect->animates = 0;
        effect->bound = 1;
        // @hack redundant: unk_14c, which nothing reads
        effect->unk_14c = 1;
        effect->unit = unit;
        if (unit->family != UNIT_ITEM ||
            (unit->kind != ITEM_BOKU && unit->kind != ITEM_BOKUX &&
             unit->kind != ITEM_E_BOKU && unit->kind != ITEM_E_BOKUX)) {
            effect_release(effect);
            return;
        }
        effect->other = &units[unit->carrier];
        // @bug memory: without a carrier, other points past units, to
        // &units[UNIT_NONE]. the null test misses it, and effect_boku_update
        // reads its record
        if (!effect->other) {
            effect_release(effect);
            return;
        }
        effect->life = -1;
        // @hack redundant: low_health cleared, as effect_reset left it
        effect->boku_words.low_health = 0;
        return;
    default:
        effect_release(effect);
        return;
    }
}

void effect_boku_burst_start(Effect *effect, Unit *unit)
{
    effect->model = unit->model;
    effect->unit = unit;
    effect->animates = 0;
    effect->bound = 1;
    effect->life = 50;
    unit_offset_point(&effect->position.x, effect->other);
    // the first set extends through upright_alpha. the second extends through
    // upright_scale
    floats4_set(&effect->boku.ground_alpha, 1.0F, 1.0F, 1.0F, 1.0F);
    floats4_set(effect->boku.unk_0, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&effect->boku.ground_scale, 1.6F, 1.6F, 1.6F, 1.6F);
    vector_scale(&effect->boku.early_ground_scale, &effect->boku.ground_scale,
                 2.2F);
    effect->boku.early_ground_turns.x = random_fraction() * TURN_RADIANS;
    effect->boku.early_ground_turns.y = random_fraction() * TURN_RADIANS;
    vector_set(&effect->boku.upright_turns, 0.0F, 0.0F, TURN_RADIANS / 4,
               TURN_RADIANS / 4);
    effect->boku.upright_turn_steps.x =
        (random_fraction() - 0.5F) * (TURN_RADIANS / 24);
    effect->boku.upright_turn_steps.y =
        (random_fraction() - 0.5F) * (TURN_RADIANS / 32);
    effect->boku.upright_turn_steps.z =
        (random_fraction() - 0.5F) * (TURN_RADIANS / 40);
    effect->boku.upright_turn_steps.w =
        (random_fraction() - 0.5F) * (TURN_RADIANS / 48);
    float *width = &effect->boku.upright_widths.x;
    for (int i = 0; i < 4; i++) {
        *width++ = random_fraction() * 0.2F + 1.0F;
    }
}

#define EFFECT_YOTO_START_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_KATANA, 0x14)

// EFFECT_YOTO_LASTING takes the item directly. other states take a character,
// keep it as other and switch to the first matching yoto item. homing and flash
// start at a point on part 0 of that item
void effect_yoto_start(Effect *effect, Unit *unit, const short *variant)
{
    short state = *variant;
    if (!unit) {
        effect_release(effect);
        return;
    }
    effect->yoto_words.state = state;
    if (state != EFFECT_YOTO_LASTING) {
        effect->unit = 0;
        unsigned int i = 0;
        Unit *item = units;
        while (i < UNITS) {
            if (item->family == UNIT_ITEM &&
                ((unit->kind == CHAR_RYU &&
                  (item->kind == ITEM_YOTO || item->kind == ITEM_YOTO_1 ||
                   item->kind == ITEM_YOTO_3)) ||
                 (unit->kind == CHAR_E_RYU && item->kind == ITEM_E_YOTO))) {
                effect->unit = item;
                break;
            }
            i++;
            item++;
        }
        if (!effect->unit) {
            effect_release(effect);
            return;
        }
        effect->other = unit;
        effect->model = effect->unit->model;
    } else {
        effect->unit = unit;
        effect->model = unit->model;
    }
    effect->animates = 0;
    effect->bound = 1;
    // @hack spelling: the switch lists its cases out of numeric order
    switch (effect->yoto_words.state) {
    case EFFECT_YOTO_LASTING:
        effect->life = -1;
        // @hack redundant: here and for EFFECT_YOTO_MOTION, start_motion,
        // which nothing reads
        effect->yoto_words.start_motion = unit->motion;
        return;
    case EFFECT_YOTO_BRIEF:
        effect->life = 10;
        return;
    case EFFECT_YOTO_MOTION: {
        effect->life = -1;
        effect->yoto_words.start_motion = unit->motion;
        effect->yoto_words.motion = effect->other->motion;
        effect_sound(EFFECT_YOTO, EFFECT_YOTO_START_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_YOTO_FLASH: {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, 0.4F, 0.0F);
        effect->life = 13;
        // @hack redundant: here and for EFFECT_YOTO_HOMING, the position copied
        // from the unit, which the transform below replaces
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        // @hack redundant: ahead, the point 1 along the current matrix's z,
        // which nothing reads
        Vector ahead;
        matrix_current_transform_point(&ahead.x, &axis_z.x);
        vector_set(&effect->yoto.mesh_scale, 0.8F, 0.8F, 0.8F, 1.0F);
        effect->nodes[0] = model_node_add(effect->model, 0x20);
        effect_request(EFFECT_SHADE_FLASH, 0, 0, 1);
        return;
    }
    case EFFECT_YOTO_HOMING: {
        Vector offset;
        vector_set(&offset, 0.1F, 0.0F, 0.2F, 0.0F);
        effect->yoto.mesh_scale.x = 0.2F;
        effect->yoto.mesh_scale.y = 0.2F;
        effect->yoto.mesh_scale.z = 0.2F;
        effect->yoto.mesh_scale.w = 1.0F;
        effect->life = 13;
        effect->yoto_words.trail_mesh = 18;
        effect->yoto.trail_width = 0.06F;
        floats3_copy(&effect->position.x, effect->unit->position);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_transform_point(&effect->position.x, &offset.x);
        Vector ahead;
        matrix_current_transform_point(&ahead.x, &axis_z.x);
        floats3_subtract(&ahead.x, &ahead.x, &effect->position.x);
        // turn the throw's y axis to the z axis of the item's part 0
        float turn = random_fraction() * TURN_RADIANS;
        float tilt = random_fraction() * THROW_TILT_SPREAD + THROW_TILT_LEAST;
        float tilt_cos = cos(tilt);
        float turn_cos = cos(turn);
        float turn_sin = sin(turn);
        effect->velocity.x = turn_cos * tilt_cos;
        effect->velocity.y = sin(tilt);
        effect->velocity.z = turn_sin * tilt_cos;
        Vector direction;
        vector_normalize(&direction, &ahead);
        Vector axis;
        vector_cross(&axis, &axis_y, &direction);
        vector_normalize(&axis, &axis);
        __declspec(align(16)) Matrix turned;
        matrix_base_get(&turned);
        matrix_rotate_axis_angle_in(&turned, &axis.x,
                                    vector_angle_units(&axis_y, &direction));
        point_transform(&effect->velocity.x, &effect->velocity.x, &turned);
        vector_set_length(&effect->velocity, &effect->velocity, 0.6F);
        trail_start(effect->unit, TRAIL_EFFECT_BANDS, 1, effect);
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_HOLD, effect);
        return;
    }
    }
    effect_release(effect);
}

void effect_koku_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    unsigned short state = *variant;
    if (!unit) {
        effect_release(effect);
        return;
    }
    effect->koku_words.state = state;
    effect->animates = 0;
    effect->bound = 1;
    if (state) {
        effect_release(effect);
    } else {
        effect->life = -1;
        // @hack redundant: fade set to 1, as effect_reset left it
        effect->fade = 1.0F;
    }
}

void effect_fu_syuri_start(Effect *effect, Unit *unit,
                           const unsigned short *variant)
{
    if (!variant) {
        return;
    }
    effect->fu_syuri_words.state = *variant;
    effect->unit = unit;
    if (unit->family == UNIT_ITEM &&
        (unit->kind == ITEM_FU_SYURI || unit->kind == ITEM_FU_SYU2 ||
         unit->kind == ITEM_E_FU_SYU)) {
        effect->other = &units[unit->carrier];
        // @hack redundant: the address of units[carrier] cannot be null
        if (!effect->other) {
            effect_release(effect);
            return;
        }
        if (effect->fu_syuri_words.state == 0) {
            effect_fu_syuri_sparks_start(effect);
        } else {
            effect_release(effect);
        }
    } else {
        effect_release(effect);
    }
}

void effect_fu_syuri_sparks_start(Effect *effect)
{
    Unit *unit = effect->unit;
    effect->model = unit->model;
    effect->bound = 1;
    effect->life = -1;
    effect->animates = 0;
    // @hack redundant: placed cleared, as effect_reset left it
    effect->fu_syuri_words.placed = 0;
    floats3_copy(&effect->position.x, unit->position);
    vector_set(&effect->color, 1.5F, 1.5F, 0.75F, 1.0F);
}
