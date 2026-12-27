// the starts of EFFECT_CHARGE_FULL, EFFECT_CHARGE_RISING, EFFECT_MOTES,
// EFFECT_WEAPON_FLASH, EFFECT_PART_SPURT, EFFECT_HIT_RECOLOR, EFFECT_KASEK,
// EFFECT_ARROW_STREAK, EFFECT_ARW03_BLAST and EFFECT_WRECK_SPARKS

#include <math.h>
#include <stdlib.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/move.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/unit.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material_fade.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// a sound that the start of a charge stops
#define EFFECT_CHARGE_STOPPED_SOUND                                            \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_RYU, 0x37) | SOUND_CUT_BY_HIT)
// overlay alpha during a charge, out of 255
#define EFFECT_CHARGE_OVERLAY_ALPHA 0xf0

// @hack link: adding __forceinline to this static function keeps its body
// inside effect_charge_full_start and effect_charge_rising_start
static __forceinline void effect_charge_start(Unit *unit, Effect *effect,
                                              unsigned char kind)
{
    Unit *item = unit_carried_item(unit, 0);
    EffectOverlayOnUnitRequest overlay = {1, 1.2F};
    channels_stop(EFFECT_CHARGE_STOPPED_SOUND);
    // @bug memory: for a CHAR_RYU that carries nothing in slot 0, the test
    // reads its null item's family
    if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_RYU ||
        item->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    // @hack redundant: the kind, as effect_start stored it, and pattern_on, as
    // effect_reset cleared it
    effect->kind = kind;
    effect->life = -1;
    effect->bound = 1;
    effect->animates = 0;
    effect->other = unit;
    effect->variant = unit->motion;
    effect->unit = item;
    effect->charge_words.pattern_on = 0;
    effect->charge_words.burst_pending = 1;
    effect->charge_words.rumble_pending = 1;
    effect_request(EFFECT_OVERLAY_ON_UNIT, unit, &overlay, 1);
    screen_overlay.alpha = EFFECT_CHARGE_OVERLAY_ALPHA;
}

void effect_charge_full_start(Unit *unit, Effect *effect)
{
    effect_charge_start(unit, effect, EFFECT_CHARGE_FULL);
}

void effect_charge_rising_start(Unit *unit, Effect *effect)
{
    effect_charge_start(unit, effect, EFFECT_CHARGE_RISING);
}

void effect_motes_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (variant) {
        effect->motes_words.state = *variant;
    } else {
        effect->motes_words.state = EFFECT_MOTES_SPARSE;
    }
    effect->animates = 0;
    effect->life = -1;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
}

// upward shake on impact, curve 16
#define EFFECT_WEAPON_FLASH_SHAKE 25

void effect_weapon_flash_start(Effect *effect, Unit *unit,
                               const unsigned short *variant)
{
    Particle particle;
    Vector direction;
    Vector point;
    EffectImpactStart start;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (!variant) {
        effect_release(effect);
        return;
    }
    unsigned short state = *variant;
    Unit *item = unit_carried_item(unit, 0);
    if (!item) {
        effect_release(effect);
        return;
    }
    // @hack redundant: two tests of item's family, which is UNIT_ITEM for any
    // item unit_carried_item gives
    if (item->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (item->family != UNIT_ITEM) {
        effect_release(effect);
        return;
    }
    particle_reset(&particle);
    floats3_copy(&point.x, item->position);
    matrix_push(&item->matrices[0]);
    matrix_current_transform_direction(&direction.x, &axis_x.x);
    vector_set_length(&direction, &direction, -0.1F);
    switch (item->kind) {
    case ITEM_SAI:
        vector_copy3(&point, &item->points[0]);
        break;
    case ITEM_SYURI:
    case ITEM_EX_SYURI:
    case ITEM_SYURI_02:
    case ITEM_BULLT_00:
    case ITEM_BULLT_01:
    case ITEM_BULLT_02:
    case ITEM_BEAM_00:
    case ITEM_BULLT_04:
    case ITEM_BULLT_10:
    case ITEM_M_BLT_04:
    case ITEM_M_BLT_00:
    case ITEM_M_BLT_10:
    case ITEM_E_SYURI:
    case ITEM_E_EX_SYU:
        vector_normalize(&direction, &item->velocities[0]);
        vector_scale(&direction, &direction, -0.1F);
        break;
    case ITEM_NCHAK:
    case ITEM_FLAIL:
    case ITEM_E_NCHAK:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        vector_copy3(&point, &item->points[0]);
        break;
    case ITEM_KATANA:
    case ITEM_NINJATOU:
    case ITEM_ONO:
    case ITEM_ZANBA:
    case ITEM_JYONINTO:
    case ITEM_SKATA:
    case ITEM_YOTO:
    case ITEM_KOKU:
    case ITEM_SABER:
    case ITEM_SSABE:
    case ITEM_KUROTO:
    case ITEM_HANINTO:
    case ITEM_E_KATA:
    case ITEM_E_ZANBA:
    case ITEM_E_SKATA:
    case ITEM_E_YOTO:
    case ITEM_E_KOKU:
    case ITEM_E_SABER:
    case ITEM_E_SSABE:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
    case ITEM_AKATOU:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3:
        break;
    default:
        vector_subtract(&direction, &item->positions[1], &item->positions[2]);
        vector_set_length(&direction, &direction, -0.1F);
        break;
    }
    matrix_pop(1);
    vector_copy3(&effect->position, &point);
    vector_copy3(&particle.position, &point);
    matrix_push(&item->matrices[0]);
    effect->weapon_flash_words.state = state;
    switch (state) {
    case EFFECT_WEAPON_FLASH_IMPACT:
        vector_copy3(&start.position, &particle.position);
        // @bug logic: point leaves the item's position only for the six kinds
        // that take points[0]. for every other item the flash and streaks get a
        // zero direction. the one selected by item kind goes unused
        vector_subtract(&start.direction, &particle.position,
                        &item->positions[0]);
        vector_normalize(&start.direction, &start.direction);
        // @hack redundant: direction is never read again
        vector_copy3(&direction, &start.direction);
        start.variant = EFFECT_IMPACT_LIT_FLASH;
        effect_start(EFFECT_IMPACT, item, &start, 0);
        effect_rising_puffs_emit(&particle);
        // @hack redundant: neither particle.velocity nor start.variant is read
        // again
        vector_set_length(&particle.velocity, &start.direction, 0.01F);
        start.variant = EFFECT_IMPACT_DOUBLE_RISE;
        effect_streaks_emit(item, EFFECT_STREAKS_HIT, 1, &start.position,
                            &start.direction);
        camera_rig_shake_at(camera_system.current, EFFECT_WEAPON_FLASH_SHAKE,
                            &particle.position.x);
        matrix_pop(1);
        return;
    case EFFECT_WEAPON_FLASH_GROW:
        effect->animates = 0;
        effect->life = 9;
        effect_rising_puffs_emit(&particle);
        matrix_pop(1);
        return;
    }
    // @bug memory: any other state releases the effect with item's matrix
    // still pushed and current. each such start leaves the matrix stack a
    // slot deeper. once the stack's slots are full, the next push writes
    // below them
    effect_release(effect);
}

void effect_part_spurt_start(Effect *effect, Unit *unit,
                             const unsigned short *variant)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family != UNIT_CHARACTER) {
        effect_release(effect);
    } else if (!variant) {
        effect_release(effect);
    } else {
        effect->part_spurt_words.state = *variant;
        // @hack redundant: unit, as effect_start stored it
        effect->unit = unit;
        effect->animates = 0;
        if (effect->part_spurt_words.state != 0) {
            return;
        }
        unsigned short count = model_file_info(unit->model->file)->part_count;
        unsigned short tries = 0;
        do {
            effect->part_spurt_words.part = rand() % count;
            // @bug logic: the loop releases the effect at its count-th pick,
            // before testing that pick. for a model of one part, it always
            // releases the effect. for a model of none, rand() % count
            // divides by 0
            if (++tries >= count) {
                effect_release(effect);
                return;
            }
        } while (!effect->unit->part_used[effect->part_spurt_words.part]);
        effect->life = 25;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES +
                                                effect->part_spurt_words.part]);
        floats3_copy(&effect->part_spurt.part_point.x, &matrix_current.m[12]);
        vector_random_sphere(&effect->part_spurt.throw_velocity, 1.0F);
        vector_set_length(&effect->part_spurt.throw_velocity,
                          &effect->part_spurt.throw_velocity, 0.1F);
    }
}

#define EFFECT_HIT_RECOLOR_LIFE 10
// fade back to colouring 0. bit 0x100 of MATERIAL_FADE_AFTER starts this fade
// when the preceding fade ends
#define EFFECT_HIT_RECOLOR_FADE_BACK (0x100 | MATERIAL_FADE_SQUARE)

// @hack link: adding __forceinline to this static function expands its body in
// each case of effect_hit_recolor_start
static __forceinline void effect_hit_recolor_fades_set(Effect *effect,
                                                       unsigned short coloring)
{
    effect->life = EFFECT_HIT_RECOLOR_LIFE;
    effect->hit_recolor_words.hit_coloring = coloring;
    effect->hit_recolor_words.rest_coloring = 0;
    effect->hit_recolor_words.fade_there_steps =
        float_to_int(floor(effect->life * 0.5));
    effect->hit_recolor_words.fade_back_steps =
        effect->life - effect->hit_recolor_words.fade_there_steps;
}

// fade the unit model and any associated models to hit_coloring and back
void effect_hit_recolor_start(Effect *effect, Unit *unit,
                              const unsigned short *struck_part)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family != UNIT_CHARACTER) {
        effect_release(effect);
    } else if (!struck_part) {
        effect_release(effect);
    } else {
        // @hack redundant: kind and unit, as effect_start stored them, and
        // other, as effect_reset cleared it
        effect->kind = EFFECT_HIT_RECOLOR;
        effect->bound = 0;
        effect->animates = 0;
        effect->hit_recolor_words.struck_part = *struck_part;
        effect->unit = unit;
        effect->other = 0;
        unsigned short kind = unit->kind;
        switch (kind) {
        case CHAR_UNAGI:
        case CHAR_YOKU:
        case CHAR_HELI:
        case CHAR_DAINA:
        case CHAR_FURAU:
        case CHAR_MARUB:
        case CHAR_HYUDO:
        case CHAR_HYU_R:
        case CHAR_HYU_L:
        case CHAR_F_UNA:
            effect_hit_recolor_fades_set(effect, 1);
            material_fades_start(effect->unit->model,
                                 effect->hit_recolor_words.hit_coloring,
                                 MATERIAL_FADE_SQUARE,
                                 effect->hit_recolor_words.fade_there_steps);
            material_fades_start(effect->unit->model,
                                 effect->hit_recolor_words.rest_coloring,
                                 EFFECT_HIT_RECOLOR_FADE_BACK,
                                 effect->hit_recolor_words.fade_back_steps);
            return;
        case CHAR_S_ARU:
        case CHAR_S_A_F:
            if (kind == CHAR_S_ARU) {
                for (unsigned int i = 0; i < UNITS; i++) {
                    if (units[i].family == UNIT_CHARACTER &&
                        units[i].kind == CHAR_S_A_F) {
                        effect->other = &units[i];
                        break;
                    }
                }
            } else {
                // @bug memory: for a CHAR_S_A_F that hangs from nothing, a
                // carrier of UNIT_NONE puts the effect's unit past the end of
                // units. the null test of the effect's unit passes it. the
                // fades then read its model from past the table
                effect->unit = &units[unit->carrier];
                effect->other = unit;
            }
            effect_hit_recolor_fades_set(effect, 1);
            if (effect->unit) {
                material_fades_start(
                    effect->unit->model, effect->hit_recolor_words.hit_coloring,
                    MATERIAL_FADE_SQUARE,
                    effect->hit_recolor_words.fade_there_steps);
                material_fades_start(effect->unit->model,
                                     effect->hit_recolor_words.rest_coloring,
                                     EFFECT_HIT_RECOLOR_FADE_BACK,
                                     effect->hit_recolor_words.fade_back_steps);
            }
            if (effect->other) {
                material_fades_start(
                    effect->other->model,
                    effect->hit_recolor_words.hit_coloring,
                    MATERIAL_FADE_SQUARE,
                    effect->hit_recolor_words.fade_there_steps);
                material_fades_start(effect->other->model,
                                     effect->hit_recolor_words.rest_coloring,
                                     EFFECT_HIT_RECOLOR_FADE_BACK,
                                     effect->hit_recolor_words.fade_back_steps);
            }
            return;
        case CHAR_SUMAU:
        case CHAR_SMU_F: {
            unsigned short other_kind =
                kind == CHAR_SUMAU ? CHAR_SMU_F : CHAR_SUMAU;
            for (unsigned int i = 0; i < UNITS; i++) {
                if (units[i].family == UNIT_CHARACTER &&
                    other_kind == units[i].kind) {
                    effect->other = &units[i];
                    break;
                }
            }
            effect_hit_recolor_fades_set(effect, 2);
            Pack *extras =
                pack_child(&unit->model->file->pack, MODEL_SECTION_EXTRAS);
            Pack *sets = 0;
            if (extras) {
                sets = pack_child(extras, MODEL_EXTRA_COLOR_SETS);
            }
            if (sets && color_set_users(sets, 0)) {
                material_fade_start(unit->model, 0,
                                    effect->hit_recolor_words.hit_coloring,
                                    MATERIAL_FADE_SQUARE,
                                    effect->hit_recolor_words.fade_there_steps);
                material_fade_start(unit->model, 0,
                                    effect->hit_recolor_words.rest_coloring,
                                    EFFECT_HIT_RECOLOR_FADE_BACK,
                                    effect->hit_recolor_words.fade_back_steps);
            }
            if (!effect->other) {
                return;
            }
            sets = model_file_color_sets(effect->other->model->file);
            if (sets && color_set_users(sets, 0)) {
                material_fade_start(effect->other->model, 0,
                                    effect->hit_recolor_words.hit_coloring,
                                    MATERIAL_FADE_SQUARE,
                                    effect->hit_recolor_words.fade_there_steps);
                material_fade_start(effect->other->model, 0,
                                    effect->hit_recolor_words.rest_coloring,
                                    EFFECT_HIT_RECOLOR_FADE_BACK,
                                    effect->hit_recolor_words.fade_back_steps);
            }
            return;
        }
        case CHAR_TANK:
        case CHAR_TAN_H:
        case CHAR_TAN_K: {
            Unit *tank = 0;
            Unit *middle = 0;
            Unit *top = 0;
            switch (kind) {
            case CHAR_TANK:
                tank = unit;
                for (unsigned int i = 0; i < UNITS; i++) {
                    if (units[i].family == UNIT_CHARACTER &&
                        units[i].kind == CHAR_TAN_H) {
                        middle = &units[i];
                    }
                    if (units[i].family == UNIT_CHARACTER &&
                        units[i].kind == CHAR_TAN_K) {
                        top = &units[i];
                    }
                }
                break;
            case CHAR_TAN_H:
                middle = unit;
                // @bug memory: here and at the two carriers CHAR_TAN_K's case
                // reads, a carrier of UNIT_NONE gives a unit past the end of
                // units. the null tests of tank and middle pass it
                tank = &units[unit->carrier];
                for (unsigned int i = 0; i < UNITS; i++) {
                    if (units[i].family == UNIT_CHARACTER &&
                        units[i].kind == CHAR_TAN_K) {
                        top = &units[i];
                        break;
                    }
                }
                break;
            case CHAR_TAN_K:
                middle = &units[unit->carrier];
                top = unit;
                tank = &units[middle->carrier];
                break;
            }
            effect_hit_recolor_fades_set(effect, 1);
            if (tank) {
                material_fades_start(
                    tank->model, effect->hit_recolor_words.hit_coloring,
                    MATERIAL_FADE_SQUARE,
                    effect->hit_recolor_words.fade_there_steps);
                material_fades_start(tank->model,
                                     effect->hit_recolor_words.rest_coloring,
                                     EFFECT_HIT_RECOLOR_FADE_BACK,
                                     effect->hit_recolor_words.fade_back_steps);
            }
            if (middle) {
                material_fades_start(
                    middle->model, effect->hit_recolor_words.hit_coloring,
                    MATERIAL_FADE_SQUARE,
                    effect->hit_recolor_words.fade_there_steps);
                material_fades_start(middle->model,
                                     effect->hit_recolor_words.rest_coloring,
                                     EFFECT_HIT_RECOLOR_FADE_BACK,
                                     effect->hit_recolor_words.fade_back_steps);
            }
            if (top) {
                material_fades_start(
                    top->model, effect->hit_recolor_words.hit_coloring,
                    MATERIAL_FADE_SQUARE,
                    effect->hit_recolor_words.fade_there_steps);
                material_fades_start(top->model,
                                     effect->hit_recolor_words.rest_coloring,
                                     EFFECT_HIT_RECOLOR_FADE_BACK,
                                     effect->hit_recolor_words.fade_back_steps);
            }
            return;
        }
        case CHAR_KOTEI: {
            // an unlisted part leaves both selections at 0 and starts the same
            // fades twice
            unsigned short picked[2];
            picked[0] = 0;
            picked[1] = 0;
            switch (effect->hit_recolor_words.struck_part) {
            case 1:
            case 2:
                picked[0] = 0;
                effect->hit_recolor_words.first_color_set = 0;
                picked[1] = 11;
                effect->hit_recolor_words.second_color_set = 11;
                break;
            case 3:
            case 4:
                picked[0] = 2;
                effect->hit_recolor_words.first_color_set = 2;
                picked[1] = 12;
                effect->hit_recolor_words.second_color_set = 12;
                break;
            case 11:
            case 12:
                picked[0] = 8;
                effect->hit_recolor_words.first_color_set = 8;
                picked[1] = 13;
                effect->hit_recolor_words.second_color_set = 13;
                break;
            case 15:
            case 16:
                picked[0] = 9;
                effect->hit_recolor_words.first_color_set = 9;
                picked[1] = 14;
                effect->hit_recolor_words.second_color_set = 14;
                break;
            }
            effect_hit_recolor_fades_set(effect, 1);
            effect->hit_recolor_words.color_set_count = 2;
            // @hack redundant: the test of effect->unit, which is never null
            if (!effect->unit) {
                return;
            }
            Pack *sets = model_file_color_sets(effect->unit->model->file);
            for (unsigned int i = 0;
                 i < effect->hit_recolor_words.color_set_count; i++) {
                if (sets && color_set_users(sets, picked[i])) {
                    material_fade_start(
                        effect->unit->model, picked[i],
                        effect->hit_recolor_words.hit_coloring,
                        MATERIAL_FADE_SQUARE,
                        effect->hit_recolor_words.fade_there_steps);
                    material_fade_start(
                        effect->unit->model, picked[i],
                        effect->hit_recolor_words.rest_coloring,
                        EFFECT_HIT_RECOLOR_FADE_BACK,
                        effect->hit_recolor_words.fade_back_steps);
                }
            }
            return;
        }
        case CHAR_KASEK: {
            switch (effect->hit_recolor_words.struck_part) {
            case 13:
            case 14:
            case 15:
            case 16:
            case 17:
            case 18:
            case 19:
                effect->hit_recolor_words.color_set = 1;
                break;
            case 21:
            case 22:
            case 23:
            case 24:
            case 25:
            case 26:
            case 27:
            case 28:
                effect->hit_recolor_words.color_set = 2;
                break;
            default:
                effect_release(effect);
                return;
            }
            effect_hit_recolor_fades_set(effect, 2);
            Pack *sets = model_file_color_sets(unit->model->file);
            if (sets &&
                color_set_users(sets, effect->hit_recolor_words.color_set)) {
                material_fade_start(unit->model,
                                    effect->hit_recolor_words.color_set,
                                    effect->hit_recolor_words.hit_coloring,
                                    MATERIAL_FADE_SQUARE,
                                    effect->hit_recolor_words.fade_there_steps);
                material_fade_start(unit->model,
                                    effect->hit_recolor_words.color_set,
                                    effect->hit_recolor_words.rest_coloring,
                                    EFFECT_HIT_RECOLOR_FADE_BACK,
                                    effect->hit_recolor_words.fade_back_steps);
            }
            return;
        }
        case CHAR_KAS_F: {
            switch (effect->hit_recolor_words.struck_part) {
            case 14:
            case 15:
            case 16:
            case 17:
            case 18:
            case 19:
                effect->hit_recolor_words.color_set = 1;
                break;
            case 22:
            case 23:
            case 24:
            case 25:
            case 26:
            case 27:
                effect->hit_recolor_words.color_set = 2;
                break;
            default:
                effect_release(effect);
                return;
            }
            effect_hit_recolor_fades_set(effect, 2);
            Pack *sets = model_file_color_sets(unit->model->file);
            if (sets &&
                color_set_users(sets, effect->hit_recolor_words.color_set)) {
                material_fade_start(unit->model,
                                    effect->hit_recolor_words.color_set,
                                    effect->hit_recolor_words.hit_coloring,
                                    MATERIAL_FADE_SQUARE,
                                    effect->hit_recolor_words.fade_there_steps);
                material_fade_start(unit->model,
                                    effect->hit_recolor_words.color_set,
                                    effect->hit_recolor_words.rest_coloring,
                                    EFFECT_HIT_RECOLOR_FADE_BACK,
                                    effect->hit_recolor_words.fade_back_steps);
            }
            return;
        }
        default:
            break;
        }
        effect_release(effect);
    }
}

void effect_kasek_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    effect->kasek_words.state = *variant;
    effect->kasek.alpha = 0.0F;
    effect->life = 108;
    switch (unit->kind) {
    case CHAR_KASEK:
        switch (effect->kasek_words.state) {
        case EFFECT_KASEK_FIRST_LIMB:
            effect->kasek.limb_length = 6.0F;
            effect->kasek.limb_radius = 0.7F;
            effect->kasek_words.throw_part = 13;
            break;
        case EFFECT_KASEK_SECOND_LIMB:
            effect->kasek.limb_length = -6.0F;
            effect->kasek.limb_radius = 0.7F;
            effect->kasek_words.throw_part = 22;
            break;
        }
        break;
    case CHAR_KAS_F:
        switch (effect->kasek_words.state) {
        case EFFECT_KASEK_KAS_F_FIRST_LIMB:
            effect->kasek.limb_length = 7.0F;
            effect->kasek.limb_radius = 0.8F;
            effect->kasek_words.throw_part = 13;
            break;
        case EFFECT_KASEK_KAS_F_SECOND_LIMB:
            effect->kasek.limb_length = -7.0F;
            effect->kasek.limb_radius = 0.8F;
            effect->kasek_words.throw_part = 21;
            break;
        }
        break;
    default:
        effect_release(effect);
        return;
    }
    switch (unit->kind) {
    case CHAR_KASEK:
        effect->model = effect->unit->model;
        break;
    case CHAR_KAS_F:
        // @bug logic: item_unit_carrier_or_owner gives null for a character,
        // so the effect is released on every CHAR_KAS_F. ITEM_TM_TOGEG has
        // CHAR_KAS_F's number. on one that a CHAR_KASEK carries or owns, the
        // effect runs
        effect->other = item_unit_carrier_or_owner(unit);
        if (effect->other && effect->other->family == UNIT_CHARACTER &&
            effect->other->kind == CHAR_KASEK) {
            effect->model = effect->other->model;
        } else {
            effect_release(effect);
        }
        break;
    default:
        effect_release(effect);
        break;
    }
}

// the calls of effect_arrow_streak_emit for an ITEM_SARW shot under water, and
// the particles each throws
#define EFFECT_ARROW_STREAK_EMITS 6
#define EFFECT_ARROW_STREAK_EMIT_PARTICLES 7
#define EFFECT_ARROW_STREAK_LIGHT_COLOR 5 // in effect_light_colors

void effect_arrow_streak_start(Effect *effect, Unit *unit)
{
    Vector offset = {-0.4F, 0.0F, 0.0F, 1.0F};
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    effect->bound = 1;
    effect->at_end = EFFECT_HOLD_AT_END;
    effect->arrow_streak_words.shown = 1;
    // @hack redundant: unit, as effect_start stored it
    effect->unit = unit;
    effect->animates = 0;
    effect->size = 1.0F;
    effect->other = item_unit_carrier_or_owner(unit);
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    // unit is an item, as it has a carrier or an owner. on an item of a kind
    // the switch lacks, the effect keeps the model effect_start gave it
    switch (unit->kind) {
    case ITEM_ARW01:
    case ITEM_ARW02:
    case ITEM_ARW03:
    case ITEM_E_ARW03:
        effect->model = unit->model;
        effect->frame = 2;
        break;
    case ITEM_ARW10:
        effect->model = unit->model;
        effect->frame = 2;
        break;
    case ITEM_SARW: {
        for (unsigned int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_SGUN) {
                effect->other = &units[i];
                break;
            }
        }
        // @bug logic: with no ITEM_SGUN among the units, other keeps unit's
        // carrier or owner. the test below passes that unit. the effect then
        // takes its model and matrix as the gun's
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            effect_release(effect);
            return;
        }
        effect->model = effect->other->model;
        effect->frame = 2;
        __declspec(align(16)) Matrix aim;
        matrix_copy(&aim, &effect->other->matrices[0]);
        floats3_copy(&aim.m[12], effect->other->position);
        point_transform(&effect->arrow_streak.muzzle.x, &offset.x, &aim);
        vector_scale(
            &effect->arrow_streak.aim,
            (const Vector *)&effect->other->matrices[0].m[MATRIX_ROW_X], -1.0F);
        // the effect's angles turn its z axis along the aim
        Vector toward;
        Vector side;
        Vector up;
        vector_normalize(&toward, &effect->arrow_streak.aim);
        vector_cross(&side, &axis_y, &toward);
        vector_normalize(&side, &side);
        vector_cross(&up, &toward, &side);
        vector_normalize(&up, &up);
        matrix_base_get(&aim);
        aim.m[0] = side.x;
        aim.m[1] = side.y;
        aim.m[2] = side.z;
        aim.m[4] = up.x;
        aim.m[5] = up.y;
        aim.m[6] = up.z;
        aim.m[8] = toward.x;
        aim.m[9] = toward.y;
        aim.m[10] = toward.z;
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        if (units[0].move_class == MOVE_CLASS_UNDERWATER) {
            Particle particle;
            Vector axis;
            particle_reset(&particle);
            vector_copy3(&particle.position, &effect->arrow_streak.muzzle);
            // @hack redundant: effect_arrow_streak_emit sets EFFECT_SARW_BUBBLE
            // again
            particle.kind = EFFECT_SARW_BUBBLE;
            particle.unit = effect->other;
            particle.trail_count = EFFECT_ARROW_STREAK_EMIT_PARTICLES;
            particle.wave_way = PARTICLE_WAVE_DRAGGED;
            floats3_copy(&axis.x, &effect->other->matrices[0].m[MATRIX_ROW_X]);
            vector_normalize(&axis, &axis);
            vector_set(&particle.velocity_scale, 0.9F, 0.9F, 0.9F, 1.0F);
            for (int i = 0; i < EFFECT_ARROW_STREAK_EMITS; i++) {
                vector_scale(&particle.velocity, &axis, -(i * 0.02F + 0.08F));
                effect_arrow_streak_emit(&particle);
            }
        }
        break;
    }
    case ITEM_ARW11:
        effect->model = unit->model;
        effect->frame = 2;
        break;
    }
    if (!effect->model) {
        effect_release(effect);
        return;
    }
    if (scene_is_playing()) {
        return;
    }
    PointLight light;
    light.color_vector = effect_light_colors[EFFECT_ARROW_STREAK_LIGHT_COLOR];
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.15F;
    light.attenuation[2] = 0.05F;
    light.range = 4.0F;
    light.priority = 0;
    light.position[0] = effect->position.x;
    light.position[1] = effect->position.y;
    light.position[2] = effect->position.z;
    light.group = 1;
    effect->light = effect_light_take(&light, effect->life);
}

#define EFFECT_ARW03_BLAST_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ARW00, 3)
#define EFFECT_ARW03_BLAST_RUMBLE_KIND 0x30
#define EFFECT_ARW03_BLAST_RUMBLE_PRIORITY 6

void effect_arw03_blast_start(Effect *effect, Unit *unit)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    effect->other = 0;
    for (int i = 0; i < UNITS; i++) {
        if ((units[i].family == UNIT_ITEM && units[i].kind == ITEM_BOW03) ||
            (units[i].family == UNIT_ITEM && units[i].kind == ITEM_E_BOW03)) {
            effect->other = &units[i];
            break;
        }
    }
    // @hack redundant: the second test, of other's family, which the search
    // found to be UNIT_ITEM
    if (!effect->other) {
        effect_release(effect);
    } else if (effect->other->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!effect->other->model) {
        effect_release(effect);
    } else {
        // @hack redundant: unit, as effect_start stored it
        effect->unit = unit;
        effect->model = effect->other->model;
        effect->bound = 1;
        effect->animates = 0;
        effect->at_end = EFFECT_LOOP_AT_END;
        effect->life = 45;
        effect->arw03_blast_words.unk_2 = 40;
        effect->arw03_blast_words.burst_end_age = 12;
        effect->arw03_blast_words.scatter_end_age = 12;
        effect->arw03_blast_words.drift_start_age = 12;
        Vector toward;
        toward.x = camera.position.x - unit->position[0];
        toward.y = camera.position.y - unit->position[1];
        toward.z = camera.position.z - unit->position[2];
        float distance = sqrt(vector_dot_inline(&toward, &toward));
        vector_set_length(&toward, &toward, 0.3F);
        vector_add(&effect->position, &toward, &effect->unit->positions[0]);
        effect_sound(EFFECT_ARW03_BLAST, EFFECT_ARW03_BLAST_SOUND,
                     &effect->unit->positions[0], unit - units, 0);
        rumble_request_set(player_pads[0], EFFECT_ARW03_BLAST_RUMBLE_KIND,
                           EFFECT_ARW03_BLAST_RUMBLE_PRIORITY, unit - units,
                           effect->unit->position);
        effect->arw03_blast.particle_scale = 1.0F;
        if (distance < 6.0F) {
            effect->arw03_blast.particle_scale = 0.55F;
            effect->life = EFFECT_ARW03_BLAST_SHORT_LIFE;
            effect->arw03_blast_words.burst_end_age =
                EFFECT_ARW03_BLAST_SHORT_BURST_END_AGE;
            effect->arw03_blast_words.drift_start_age = 9;
        } else if (distance < 9.0F) {
            effect->arw03_blast.particle_scale = 0.7F;
            effect->life = 30;
            effect->arw03_blast_words.burst_end_age = 9;
            effect->arw03_blast_words.drift_start_age = 9;
        }
    }
}

#define EFFECT_WRECK_SPARKS_TANK_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0x13)

// the flickers each slot throws with its spark
#define EFFECT_WRECK_SPARKS_FLICKERS 32

void effect_wreck_sparks_start(Effect *effect, Unit *unit, const int *sparks)
{
    int throws_sparks = 1;
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = 60;
    EffectWreckSparksRecord *record =
        (EffectWreckSparksRecord *)unit_effect_record(unit,
                                                      EFFECT_WRECK_SPARKS);
    if (!record) {
        // clear used directly. effect_release would also signal completion to a
        // character waiting on its held effect
        effect->used = 0;
        return;
    }
    if (sparks) {
        throws_sparks = *sparks;
    }
    matrix_stack_push();
    for (int i = 0; i < record->slots; i++) {
        Vector point;
        Vector velocity;
        ParticleSlot *slot =
            particle_slot_find(unit - units, PARTICLE_DRAW_QUEUED, i);
        if (!slot) {
            break;
        }
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current,
                       &unit->matrices[UNIT_OWN_MATRICES + record->part],
                       &matrix_current);
        point_transform_inline(&point.x, &record->offset.x, &matrix_current);
        float spark_pitch = ANGLE_RADIANS((rand() * 2) % (ANGLE_TURN / 4));
        velocity.y = sin(spark_pitch);
        velocity.w = cos(spark_pitch);
        float spark_heading = ANGLE_RADIANS(rand() * 2);
        velocity.x = sin(spark_heading);
        velocity.z = cos(spark_heading);
        velocity.x *= velocity.w;
        velocity.z *= velocity.w;
        vector_set_length(&velocity, &velocity, record->speed);
        if (throws_sparks) {
            particle_slot_emit(slot, &point.x, &velocity.x,
                               PARTICLE_SLOT_SOURCE, record->scale);
            // @hack redundant: particle_slot_find only returns slots with a
            // list
            if (slot->list) {
                Particle particle;
                Vector spread = {0.0F};
                particle_reset(&particle);
                // @hack redundant: particle_reset already set color and alpha.
                // flicker ignores first_mesh, second_mesh, last_mesh and
                // vars[0] through vars[2]
                particle.trail_count = 0;
                particle.meshes = 0;
                particle.kind = 0;
                particle.fall = 0.25F;
                particle.model = slot->key.model;
                particle.color = OPAQUE_WHITE;
                particle.faces_camera = 1;
                particle.alpha = 1.0F;
                particle.life = 60;
                particle.size.x = particle.size.y = particle.size.z = 0.25F;
                vector_copy3(&particle.position, &point);
                particle.first_mesh = slot->key.first_mesh;
                particle.second_mesh = slot->key.second_mesh;
                particle.last_mesh = slot->key.last_mesh;
                particle.mesh = slot->key.first_mesh;
                particle.phase = PARTICLE_SLOT_FLICKER;
                vector_set(&particle.vars[1], 0.0F, 0.0F, 0.0F, 1.0F);
                vector_set(&particle.vars[0], 0.5F, 0.5F, 0.5F, 1.0F);
                vector_set(&particle.vars[2], 0.0F, 0.0F, 0.0F, 0.0F);
                // the flickers leave the point at 0.25 to 0.5 a step, up to a
                // quarter turn above or below level
                for (int n = EFFECT_WRECK_SPARKS_FLICKERS; n; n--) {
                    int pitch_angle = rand() - ANGLE_TURN / 4;
                    int heading_angle = rand() * 2;
                    float speed = random_fraction() * 0.5F;
                    speed += 0.5F;
                    float pitch = ANGLE_RADIANS(pitch_angle);
                    particle.velocity.y = sin(pitch);
                    particle.velocity.w = cos(pitch);
                    float heading = ANGLE_RADIANS(heading_angle);
                    particle.velocity.x = sin(heading);
                    particle.velocity.z = cos(heading);
                    float flat = particle.velocity.w * speed * 0.5F;
                    particle.velocity.x = flat * particle.velocity.x;
                    particle.velocity.z = flat * particle.velocity.z;
                    particle.velocity.y = particle.velocity.y * speed * 0.5F;
                    particle_emit(slot->list, &particle, &spread.x);
                }
            }
        }
        if (i != 0) {
            continue;
        }
        vector_copy3(&effect->position, &point);
        effect->wreck_sparks_words.centre_mesh = record->centre_mesh;
        effect->wreck_sparks_words.point_mesh = record->point_mesh;
        for (int j = 0; j < EFFECT_WRECK_SPARKS_POINTS; j++) {
            effect->wreck_sparks.point_meshes[j].scale = record->point_scale;
            effect->wreck_sparks.point_meshes[j].lift = record->point_lift;
            effect->wreck_sparks.point_meshes[j].drawn_scale = 5.0F;
            effect->wreck_sparks.point_meshes[j].alpha = 1.0F;
            vector_copy3(&effect->wreck_sparks.points[j], &effect->position);
            Vector offset;
            float pitch = ANGLE_RADIANS((rand() * 2) % (ANGLE_TURN / 4));
            offset.y = sin(pitch);
            offset.w = cos(pitch);
            float heading = ANGLE_RADIANS(rand() * 2);
            offset.x = sin(heading);
            offset.z = cos(heading);
            offset.x *= offset.w;
            offset.z *= offset.w;
            vector_scale(&offset, &offset, RANDOM_FRACTION() * 5.0F);
            vector_add(&effect->wreck_sparks.points[j],
                       &effect->wreck_sparks.points[j], &offset);
        }
        if (record->below_shown) {
            effect->wreck_sparks.below_scale = record->point_scale * 1.5F;
            effect->wreck_sparks.below_shown = 1.0F;
            effect->wreck_sparks.below_drawn_scale = 8.0F;
            effect->wreck_sparks.below_alpha = 1.0F;
            vector_copy3(&effect->wreck_sparks.below_point, &effect->position);
            effect->wreck_sparks.below_point.y -= 0.5F;
        } else {
            effect->wreck_sparks.below_shown = 0.0F;
            effect->wreck_sparks.below_drawn_scale = 0.0F;
            effect->wreck_sparks.below_alpha = 0.0F;
        }
        ParticleSlot *trail =
            particle_slot_find(unit - units, PARTICLE_DRAW_MESHES, 0);
        if (!trail) {
            continue;
        }
        for (int k = 0; k < record->trails; k++) {
            Vector away;
            float pitch = ANGLE_RADIANS((rand() * 2) % (ANGLE_TURN / 4));
            velocity.y = sin(pitch);
            velocity.w = cos(pitch);
            float heading = ANGLE_RADIANS(rand() * 2);
            velocity.x = sin(heading);
            velocity.z = cos(heading);
            velocity.x *= velocity.w;
            velocity.z *= velocity.w;
            vector_set_length(&velocity, &velocity, record->trail_speed);
            vector_scale(&away, &velocity, record->trail_distance);
            vector_add(&away, &away, &point);
            particle_slot_emit(trail, &away.x, &velocity.x, PARTICLE_SLOT_FIRST,
                               record->trail_scale);
        }
    }
    matrix_stack_pop();
    if (unit->kind == CHAR_TANK) {
        effect_sound(EFFECT_WRECK_SPARKS, EFFECT_WRECK_SPARKS_TANK_SOUND,
                     &effect->unit->positions[0], unit - units, 0);
    }
}
