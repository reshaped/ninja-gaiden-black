// effect_start and effect_start_at: take the first free effect, fill what
// every kind shares, and run the kind's start

#include <stdlib.h>
#include "effect/kinds.h"
#include "actor/actor.h"
#include "camera/view.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "file/loaded.h"
#include "item/unit.h"
#include "lighting/effect_light.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "sound/play.h"
#include "stage/set/zeppelin.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// @hack spelling: a break could replace this empty start function for kind 0xed
static void effect_ed_start(Effect *effect, Unit *unit)
{
}

#define EFFECT_OK_LASER_BEAM_SOUND                                             \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARIO, 0x13) |                \
     SOUND_CUT_BY_HIT)

// EFFECT_DA_RAIL's two turns go opposite ways, by 0.2 to 0.4 of this a step
#define EFFECT_DA_RAIL_SPIN_SCALE (TURN_RADIANS / 240)

unsigned char effect_start(unsigned char kind, Unit *unit, void *data,
                           int bound)
{
    Effect *effect = effects;
    int refused = 0;
    int result = 0;
    if (!unit) {
        return 0;
    }
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    if (kind != EFFECT_KAGE_GLOW && kind != EFFECT_BOKU &&
        unit->sounds_and_effects_off == 1) {
        return 0;
    }
    // the light that kind 0x5d, EFFECT_GUNSHOT and EFFECT_GUN_BLAST lease
    //
    // @hack redundant: all three starts overwrite colour, position and range
    PointLight light;
    light.color[0] = 2.0F;
    light.color[1] = 2.0F;
    light.color[2] = 0.0F;
    light.position[0] = 0.0F;
    light.position[1] = 0.0F;
    light.position[2] = 0.0F;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.5F;
    light.range = 2.0F;
    light.priority = 0;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->used) {
            continue;
        }
        effect_reset(effect);
        effect->used = 1;
        effect->kind = kind;
        // @bug memory: here and in effect_start_at, a kind of EFFECT_MESH_KINDS
        // or higher reads its first frame and life past the end of
        // effect_meshes
        effect->frame = EFFECT_KIND_MESHES(kind).first;
        effect->unit = unit;
        effect->life = EFFECT_KIND_MESHES(kind).life;
        floats3_copy(&effect->position.x, effect->unit->position);
        if (bound) {
            effect->model = unit->model;
            effect->bound = 1;
        } else {
            effect->model = (Model *)loaded_files[LOADED_MODEL].data;
            effect->bound = 0;
        }
        switch (kind) {
        case EFFECT_DA_STAMP:
            effect_da_stamp_start(effect);
            zeppelin_05_peak_raise(1.0F);
            break;
        case EFFECT_DA_RAIL: {
            effect->animates = 0;
            float spin = ((RANDOM_FRACTION() * EFFECT_DA_RAIL_SPIN_SCALE) +
                          EFFECT_DA_RAIL_SPIN_SCALE) *
                         0.2F;
            vector_set(&effect->da_rail.turns[0], 0.0F, 0.0F, 0.0F, spin);
            vector_set(&effect->da_rail.turns[1], 0.0F, 0.0F, 0.0F, -spin);
            effect->variant = EFFECT_DA_RAIL_NONE;
            for (int j = 0; j < UNITS; j++) {
                if (units[j].family == UNIT_ITEM &&
                    units[j].kind == ITEM_DA_RAIL) {
                    effect->variant = j;
                }
            }
            Unit *effect_unit = effect->unit;
            effect->life =
                effect_unit->motion != EFFECT_DA_RAIL_TIMED_MOTION ? -1 : 25;
            effect->da_rail_words.start_motion = effect_unit->motion;
            effect->model = effect_unit->model;
            // @bug memory: nodes[0] is null where no node is free or the file
            // lacks mesh 0x2c. outside EFFECT_DA_RAIL_TIMED_MOTION,
            // effect_da_rail_draw writes through it
            effect->nodes[0] =
                node_add(effect->model->file, &effect->model->nodes, 0x2c);
            effect->nodes[1] =
                node_add(effect->model->file, &effect->model->nodes, 0x2d);
            effect->nodes[2] =
                node_add(effect->model->file, &effect->model->nodes, 0x2d);
            zeppelin_05_peak_raise(1.0F);
            break;
        }
        case EFFECT_DAINA_HIT:
            effect_daina_hit_start(effect, unit, (Unit *)data);
            break;
        case EFFECT_DAINA_PLAYER:
            effect_daina_player_start(effect, unit);
            break;
        case EFFECT_PART_FLICKER:
            effect_d1_start(effect, unit);
            break;
        case EFFECT_SOHEI_SCATTER: {
            float scale = RANDOM_FRACTION() * 0.4F + 0.25F;
            vector_set(&effect->sohei_scatter.mesh_scale, scale, scale, scale,
                       1.0F);
            // about the point of part 15 where EFFECT_SOHEI_MESH draws
            Vector at;
            at.x = RANDOM_FRACTION() - 0.5F - 0.63F;
            at.y = (RANDOM_FRACTION() - 0.5F) * 0.3F;
            at.z = RANDOM_FRACTION() * 0.5F + 1.9F;
            vector_copy3(&effect->position, &at);
            effect->at_end = EFFECT_HOLD_AT_END;
            // @bug logic: effect_slots_step starts this effect just before the
            // updates. its zero mesh period ends it before the first draw
            //
            // @hack redundant: effect_reset already set this value. the same
            // goes for EFFECT_BEAM_BURST's animates and at_end,
            // EFFECT_OK_LASER_BURST's burst_age and EFFECT_BREATH_PULSE's
            // breath_on
            effect->animates = 1;
            effect->life = 33;
            Model *model = effect->model;
            effect->node = node_add(model->file, &effect->unit->model->nodes,
                                    effect->frame);
            break;
        }
        case EFFECT_SOHEI_MESH:
            // @hack redundant: the at_end store could go since nothing reads
            // at_end while animates is clear. the same holds for
            // EFFECT_KATANA_OVERLAY, EFFECT_BLADE_GLINT and 0x65, here and in
            // effect_start_at
            effect->at_end = EFFECT_HOLD_AT_END;
            effect->animates = 0;
            break;
        case EFFECT_WEAPON_OVERLAY:
            effect_weapon_overlay_start(effect, unit);
            break;
        case EFFECT_KATANA_OVERLAY:
            effect->at_end = EFFECT_HOLD_AT_END;
            effect->animates = 0;
            effect->life = -1;
            vector_set(&effect->katana_overlay.mesh_scale, 1.0F, 1.0F, 1.0F,
                       1.0F);
            break;
        case EFFECT_KATANA_SWELL:
            effect_katana_swell_start(effect, unit);
            break;
        case EFFECT_WEAPON_SPARKS:
            effect_weapon_sparks_start(effect, unit);
            break;
        case EFFECT_GLINT:
            effect_glint_start(effect, unit);
            break;
        case EFFECT_SOHEI_MAGIC:
            effect_sohei_magic_start(effect, unit,
                                     (const unsigned short *)data);
            break;
        case EFFECT_VELOCITY_ALIGNED: {
            Unit *followed = (Unit *)data;
            effect->unit = followed;
            // @bug logic: each return here leaves the effect in use. where
            // followed is null and bound is set, effects_update then reads
            // through null
            if (!followed) {
                return 0;
            }
            if (followed->family == UNIT_NO_FAMILY) {
                return 0;
            }
            if (!followed->model) {
                return 0;
            }
            effect->model = followed->model;
            vector_copy3(&effect->position, &unit->positions[0]);
            vector_copy3(&effect->kind_69.start_velocity, &unit->velocities[0]);
            matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1],
                                 &axis_z, &effect->kind_69.start_velocity,
                                 &followed->matrices[0]);
            break;
        }
        case EFFECT_STICK_GLOW:
            effect->at_end = EFFECT_LOOP_AT_END;
            effect->other = item_unit_carrier_or_owner(unit);
            if (!effect->other) {
                effect_release(effect);
            }
            break;
        case EFFECT_STATIC_LOOP:
            effect->animates = 0;
            effect->at_end = EFFECT_LOOP_AT_END;
            break;
        case EFFECT_CARRIER_FLASH_1:
        case EFFECT_CARRIER_FLASH_2:
            effect_56_start(effect, unit, effects);
            break;
        case EFFECT_DEFLECT:
            effect_deflect_start(effect, (Unit *)data, unit);
            break;
        case EFFECT_BOMB_BURST: {
            effect_bomb_burst_start(effect, unit);
            EffectLightStart start;
            start.preset = EFFECT_LIGHT_PRESET_BURST;
            start.group = 1;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 24;
            // @bug logic: an early release resets the position, but the light
            // still starts at the world origin. EFFECT_WRECK_BURST and both
            // paths in effect_start_at have the same problem
            effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0,
                            0);
            break;
        }
        case EFFECT_WRECK_BURST: {
            effect_wreck_burst_start(effect, unit, (Effect *)data);
            EffectLightStart start;
            start.preset = EFFECT_LIGHT_PRESET_BURST;
            start.group = 1;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 24;
            effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0,
                            0);
            break;
        }
        case EFFECT_SCATTERED_LIGHT: {
            // bring the position toward the camera, scatter it across the view,
            // and raise it
            Vector toward;
            Vector side;
            Vector up;
            vector_subtract(&toward, &camera.position, &camera.target);
            vector_set_length(&toward, &toward, 0.2F);
            vector_add(&effect->position, &effect->position, &toward);
            point_transform(&side.x, &axis_x.x, &camera_matrices.rotation);
            point_transform(&up.x, &axis_y.x, &camera_matrices.rotation);
            vector_scale(&side, &side, (RANDOM_FRACTION() - 0.5F) * 2.0F);
            vector_scale(&up, &up, (RANDOM_FRACTION() - 0.5F) * 2.0F);
            vector_add(&toward, &side, &up);
            vector_add(&effect->position, &effect->position, &toward);
            effect->position.y += 0.5F;
            {
                EffectLightStart start;
                start.preset = EFFECT_LIGHT_PRESET_BURST;
                start.group = 0;
                start.priority = 0;
                start.unk_0 = 0;
                start.steps = effect->life;
                effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start,
                                0, 0);
            }
            break;
        }
        case EFFECT_MARUB:
            effect_marub_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_ARUMA:
            effect_aruma_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_FURAU_ICE:
            effect_furau_ice_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_BONE_TAIL:
            effect_bone_tail_start(effect, unit);
            break;
        case EFFECT_BONE_BURST:
            effect_bone_burst_start(effect, unit, (Unit *)data);
            break;
        case EFFECT_YOKU_BEAM:
            effect->start_data = data;
            effect->animates = 0;
            effect->life = -1;
            floats3_copy(&effect->yoku_beam.ends[0].x, (const float *)data);
            break;
        case EFFECT_BEAM_BURST:
            floats3_copy(&effect->position.x, (const float *)data);
            vector_copy3(&effect->beam_burst.mesh_point, &effect->position);
            effect->life += EFFECT_BEAM_BURST_START;
            effect->beam_burst.mesh_point.y -= 0.3F;
            effect->animates = 1;
            effect->at_end = EFFECT_END_AT_END;
            effect->life -= rand() % 10;
            effect->beam_burst.mesh_scale.x = RANDOM_FRACTION() * 0.7F + 0.8F;
            effect->beam_burst.mesh_scale.y = RANDOM_FRACTION() * 0.7F + 0.8F;
            effect->beam_burst.mesh_scale.z = 1.0F;
            effect->beam_burst.mesh_scale.w = 1.0F;
            vector_copy3(&effect->beam_burst.throw_point, &effect->position);
            effect->beam_burst.throw_point.y += 0.5F;
            effect->beam_burst.height_growth = RANDOM_FRACTION() * 0.7F + 1.0F;
            break;
        case EFFECT_YOKU_BEAM_POINT:
            effect->start_data = data;
            floats3_copy(&effect->position.x, (const float *)data);
            effect->animates = 0;
            effect->life += 30;
            break;
        case EFFECT_BLAST_00:
            effect->life = 120;
            effect->bound = 0;
            effect->other = item_unit_carrier_or_owner(unit);
            if (!effect->other) {
                effect_release(effect);
            }
            break;
        case EFFECT_OK_LASER_BEAM: {
            effect->start_data = data;
            effect->animates = 0;
            effect->life = -1;
            Unit *carrier_or_owner = item_unit_carrier_or_owner(unit);
            effect->unit = carrier_or_owner;
            if (carrier_or_owner) {
                effect->model = carrier_or_owner->model;
                effect->other = unit;
                effect_sound(EFFECT_OK_LASER_BEAM, EFFECT_OK_LASER_BEAM_SOUND,
                             &carrier_or_owner->positions[0],
                             carrier_or_owner - units, 0);
            } else {
                effect_release(effect);
            }
            break;
        }
        case EFFECT_OK_LASER_BURST: {
            Unit *other = (Unit *)data;
            effect->other = other;
            vector_copy3(&effect->position, &other->positions[0]);
            vector_copy3(&effect->ok_laser_burst.upper_point,
                         &effect->position);
            vector_copy3(&effect->ok_laser_burst.throw_point,
                         &effect->position);
            effect->position.y -= 0.2F;
            effect->ok_laser_burst.upper_point.y -= 0.2F;
            effect->ok_laser_burst_words.item_move = effect->other->move;
            effect->ok_laser_burst_words.burst_age = 0;
            effect->animates = 0;
            effect->frame = 0x1e;
            effect->life = -1;
            effect->ok_laser_burst.upper_scale = 0.0F;
            effect->ok_laser_burst.lower_scale = 0.0F;
            effect->ok_laser_burst.unk_8 = 1.0F;
            effect->ok_laser_burst.unk_c = 1.0F;
            break;
        }
        case EFFECT_BURST_FLARE:
            effect->start_data = data;
            floats3_copy(&effect->position.x, (const float *)data);
            effect->animates = 0;
            effect->life = 70;
            break;
        case EFFECT_LIT_BURST:
            effect_5d_start(effect, unit, &light);
            break;
        case EFFECT_GUNSHOT:
            effect_gunshot_start(effect, unit, &light);
            break;
        case EFFECT_GUN_BLAST:
            effect_gun_blast_start(effect, unit, &light);
            break;
        case EFFECT_BLAST_SCATTER:
            effect_blast_scatter_start(effect, unit);
            break;
        case EFFECT_KAGE_PUFFS:
            effect_kage_puffs_start(effect, unit);
            break;
        case EFFECT_KAGE_GLOW_26:
        case EFFECT_KAGE_GLOW:
            vector_copy3(&effect->position, &unit->points[1]);
            effect->at_end = EFFECT_LOOP_AT_END;
            for (int j = 0; j < EFFECT_PAST_POINTS; j++) {
                vector_copy3(&effect->kind_26.past_points[j],
                             &effect->position);
            }
            break;
        case EFFECT_WALL_BLOOD:
            effect_wall_blood_start(effect, unit);
            break;
        case EFFECT_GROUND_BLOOD:
            effect_ground_blood_start(effect, unit);
            break;
        case EFFECT_SLASH_HAZE: {
            // the trail's two points a step ago and two steps ago, and the span
            // between them at each
            Vector before[2];
            Vector before_last[2];
            Vector spans[2];
            Vector normal;
            __declspec(align(16)) Matrix aim;
            unit_trail_points_before(unit, before, before_last);
            vector_subtract(&spans[0], &before[0], &before[1]);
            vector_subtract(&spans[1], &before_last[0], &before_last[1]);
            vector_normalize(&spans[0], &spans[0]);
            vector_normalize(&spans[1], &spans[1]);
            // the mesh lies in the plane the trail swept, its x along the span
            // a step ago. it stands on that span, 0.7 from the second point
            vector_cross(&normal, &spans[0], &spans[1]);
            vector_normalize(&normal, &normal);
            vector_scale(&spans[0], &spans[0], -1.0F);
            matrix_aim(&aim, AXIS_Z, &normal, AXIS_X, &spans[0]);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
            vector_subtract(&spans[0], &before[0], &before[1]);
            vector_set_length(&spans[0], &spans[0], 0.7F);
            vector_add(&effect->position, &before[1], &spans[0]);
            // @bug logic: pending_effects_run starts this effect before
            // updates. its mesh period is zero, so the first update ends it
            // before it can draw
            break;
        }
        case EFFECT_BLADE_GLINT: {
            // @hack redundant: only the second point of each array is used
            Vector points[7] = {
                {0.12499F, 0.0F, 1.01042F, 0.0F},
                {0.08273F, 0.0F, 0.92434F, 0.0F},
                {0.0551F, 0.0F, 0.82363F, 0.0F},
                {0.03559F, 0.0F, 0.69369F, 0.0F},
                {0.01772F, 0.0F, 0.43706F, 0.0F},
                {-0.00015F, 0.0F, 0.0846F, 0.0F},
                {-0.00015F, 0.0F, -0.11194F, 0.0F},
            };
            Vector do_sw_points[8] = {
                {0.0F, -1.67887F, -0.4808F, 0.0F},
                {0.0F, -1.37887F, -0.3308F, 0.0F},
                {0.0F, -1.07887F, -0.1608F, 0.0F},
                {0.0F, -0.77887F, -0.0608F, 0.0F},
                {0.0F, -0.47887F, -0.0008F, 0.0F},
                {0.0F, -0.27887F, 0.00806F, 0.0F},
                {-0.01216F, -0.12134F, 0.00806F, 1.0F},
                {-0.01216F, 0.20134F, 0.00806F, 1.0F},
            };
            effect->at_end = EFFECT_HOLD_AT_END;
            effect->animates = 0;
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES]);
            if (unit->kind != ITEM_DO_SW) {
                matrix_current_transform_point(&effect->position.x,
                                               &points[1].x);
                effect->frame = 0x11;
            } else {
                matrix_current_transform_point(&effect->position.x,
                                               &do_sw_points[1].x);
                effect->frame = 4;
            }
            break;
        }
        case EFFECT_SYURI_COPIES:
            effect->at_end = EFFECT_LOOP_AT_END;
            vector_copy3(&effect->position, &unit->positions[0]);
            for (int j = 0; j < EFFECT_PAST_POINTS; j++) {
                vector_copy3(&effect->syuri_copies.past_points[j],
                             &effect->position);
            }
            break;
        case EFFECT_ITEM_HIT:
        case EFFECT_BULLET_HIT:
        case EFFECT_ARROW_HIT:
        case EFFECT_ITEM_HIT_FLASH:
        case EFFECT_RYU_HIT_FLASH: {
            effect->variant = kind;
            effect->at_end = EFFECT_HOLD_AT_END;
            // @hack redundant: nothing reads unk_14c, so this store and
            // EFFECT_ARMED_FLASH's could go
            effect->unk_14c = 0;
            // shift thrown item and arrow flashes toward the player. leave
            // other flashes at the hit point
            if (kind == EFFECT_ITEM_HIT_FLASH || kind == EFFECT_ARROW_HIT) {
                Vector toward;
                toward.x = units[0].positions[0].x - unit->position_before[0];
                toward.y = units[0].positions[0].y - unit->position_before[1];
                toward.z = units[0].positions[0].z - unit->position_before[2];
                vector_set_length(&toward, &toward, 0.3F);
                effect->position.x += toward.x;
                effect->position.y += toward.y;
                effect->position.z += toward.z;
            } else {
                floats3_copy(&effect->position.x, (const float *)data);
            }
            effect->angles[2] =
                (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 12);
            switch (kind) {
            case EFFECT_ARROW_HIT:
            case EFFECT_ITEM_HIT_FLASH:
                // @hack redundant: at_end already holds EFFECT_HOLD_AT_END
                effect->at_end = EFFECT_HOLD_AT_END;
                break;
            case EFFECT_RYU_HIT_FLASH:
                effect->animates = 0;
                effect->life = 8;
                break;
            default:
                effect->at_end = EFFECT_LOOP_AT_END;
                break;
            }
            EffectLightStart start;
            start.preset = effect->variant == EFFECT_ITEM_HIT ||
                                   effect->variant == EFFECT_BULLET_HIT
                               ? EFFECT_LIGHT_PRESET_PALE_YELLOW
                               : EFFECT_LIGHT_PRESET_PALE_BLUE;
            start.group = 0;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 9;
            effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0,
                            0);
            // every bullet hit starts on a bullet item
            if (kind == EFFECT_BULLET_HIT) {
                effect->life = 50;
                int sound = SOUND_NONE;
                switch (unit->kind) {
                case ITEM_BULLT_02:
                    if (unit->move_before == 1) {
                        sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_02_SOUND;
                    }
                    break;
                case ITEM_BULLT_08:
                    sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_08_SOUND;
                    break;
                case ITEM_BULLT_00:
                case ITEM_M_BLT_00:
                    if (unit->move_before == 1) {
                        sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_00_SOUND;
                    }
                    break;
                case ITEM_BULLT_10:
                case ITEM_M_BLT_10:
                    sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_10_SOUND;
                    break;
                case ITEM_BULLT_04:
                case ITEM_M_BLT_04:
                    sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_04_SOUND;
                    break;
                case ITEM_BULLT_11:
                    sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_11_SOUND;
                    break;
                }
                if (sound != SOUND_NONE) {
                    effect_sound(EFFECT_BULLET_HIT, sound, &effect->position,
                                 SOUND_NO_UNIT, 0);
                }
            }
            break;
        }
        case EFFECT_BULLET_BURST:
            effect_bullet_burst_start(effect, unit, (const float *)data);
            break;
        case EFFECT_ARW01_TRAIL:
            effect->life = -1;
            effect->animates = 0;
            break;
        case EFFECT_ARW01_HIT:
            effect_arw01_hit_start(effect, (Unit *)data);
            break;
        case EFFECT_WATER_RING: {
            // position.w is the index of the unit's water point
            const Particle *ring = (const Particle *)data;
            effect->variant = FLOAT_WORD(ring->position.w);
            vector_copy(&effect->position, &ring->position);
            vector_copy3(&effect->velocity, &ring->velocity);
            break;
        }
        case EFFECT_STRETCH_FADE: {
            Vector at;
            __declspec(align(16)) Matrix matrix;
            // @hack redundant: both zeroes overwritten before use
            at.x = 0.0F;
            at.y = 0.0F;
            at.z = 0.5F;
            at.w = 1.0F;
            effect->at_end = EFFECT_HOLD_AT_END;
            effect->life += 10 - rand() % 20;
            at.x = (RANDOM_FRACTION() - 0.5F) * 0.5F;
            at.y = (RANDOM_FRACTION() - 0.5F) * 0.5F;
            vector_copy3(&effect->kind_3b.part_offset, &at);
            matrix_copy(&matrix, &unit->matrices[0]);
            vector_copy((Vector *)&matrix._41, &unit->positions[0]);
            matrix_product(&matrix,
                           &unit->matrices[UNIT_OWN_MATRICES + EFFECT_3B_PART],
                           &matrix);
            vector_copy((Vector *)&matrix._41, &unit->points[EFFECT_3B_PART]);
            point_transform(&effect->position.x, &at.x, &matrix);
            break;
        }
        case EFFECT_ARMED_FLASH:
            if (data) {
                floats3_copy(&effect->position.x, (const float *)data);
            }
            effect->model = 0;
            effect->at_end = EFFECT_HOLD_AT_END;
            effect->unk_14c = 0;
            break;
        case EFFECT_ARROW_STREAK:
            effect_arrow_streak_start(effect, unit);
            break;
        case EFFECT_ARW03_BLAST:
            effect_arw03_blast_start(effect, unit);
            break;
        case EFFECT_IMPACT:
            effect_impact_start(effect, unit, (const EffectImpactStart *)data);
            break;
        case EFFECT_DEFEAT:
            unit_held_effect_done[unit - units] = 0;
            effect_defeat_start(effect, unit,
                                (const EffectVariantOverride *)data);
            break;
        case EFFECT_CHARACTER_VARIANT:
            effect_80_start(effect, unit, (const EffectVariantOverride *)data);
            break;
        case EFFECT_MSQUARE:
            effect_msquare_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_REVIVE:
            effect_revive_start(effect);
            break;
        case EFFECT_GROUND_BURST: {
            unsigned short variant = *(const unsigned short *)data;
            EffectGroundBurstStart start;
            // @hack spelling: every case sets the position. one copy before the
            // switch could cover them all
            switch (variant) {
            case 2:
                vector_copy3(&start.position, &effect->position);
                vector_scale(&start.normal,
                             (const Vector *)&unit->matrices[0]._21, -1.0F);
                break;
            // @hack redundant: variant 5 scales the y row by 1 for its normal.
            // the default case copies it directly
            case 5:
                vector_copy3(&start.position, &effect->position);
                vector_scale(&start.normal,
                             (const Vector *)&unit->matrices[0]._21, 1.0F);
                break;
            default:
                vector_copy3(&start.position, &effect->position);
                floats3_copy(&start.normal.x, &unit->matrices[0]._21);
                break;
            }
            start.variant = variant;
            effect_ground_burst_start(effect, unit, &start);
            break;
        }
        case EFFECT_GROUND_IMPACT:
            effect_ground_impact_start(effect, unit,
                                       (const EffectGroundImpactStart *)data);
            break;
        case EFFECT_FIRE_NINPO:
            effect_fire_ninpo_start(effect, unit, (const unsigned char *)data);
            break;
        case EFFECT_KAEN_BALL:
            effect_kaen_ball_start(effect, unit, (const unsigned char *)data);
            break;
        case EFFECT_ONIBI:
            effect_onibi_start(effect, unit);
            break;
        case EFFECT_PLAYER_BILLBOARDS:
            effect_a0_start(effect, (Unit *)data);
            break;
        case EFFECT_HYOGA:
            effect_hyoga_start(effect, unit, (const short *)data);
            break;
        case EFFECT_HYOGA_PIECES:
            effect_hyoga_pieces_start(effect, unit);
            break;
        case EFFECT_SPARK:
            effect_spark_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_SPARK_BOLT:
            effect_spark_bolt_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_KL_TWIST:
            effect_kl_twist_start(effect, unit, (const short *)data);
            break;
        case EFFECT_HIT_DEBRIS:
            effect_hit_debris_start(effect, unit,
                                    (const EffectHitDebrisStart *)data);
            break;
        case EFFECT_S_DOK_AURA:
            unit->part_used[0] = 0;
            effect->animates = 0;
            effect->life = -1;
            break;
        case EFFECT_DOKU_AURA:
            effect->animates = 0;
            effect->life = -1;
            break;
        case EFFECT_KASEK_DEBRIS: {
            Effect *other = effects;
            for (int j = 0; j < EFFECTS; j++, other++) {
                if (i != j && other->used &&
                    other->kind == EFFECT_KASEK_DEBRIS) {
                    refused = 1;
                    break;
                }
            }
            if (!refused) {
                effect_kasek_debris_start(effect);
            }
            break;
        }
        case EFFECT_PULSING_SPURT:
            effect_pulsing_spurt_start(effect, (const unsigned short *)data);
            break;
        case EFFECT_SWAT:
            effect_swat_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_ARMY:
            effect_army_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_UFO:
            effect_ufo_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_TANK:
            effect_tank_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_HELI:
            effect_heli_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_TRUCK_SHOT:
            effect_truck_shot_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_DOKU:
            effect_doku_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_S_DOK:
            effect_s_dok_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_CHARGE_FULL:
            effect_charge_full_start(unit, effect);
            break;
        case EFFECT_CHARGE_RISING:
            effect_charge_rising_start(unit, effect);
            break;
        case EFFECT_MOTES:
            effect_motes_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_WEAPON_FLASH:
            effect_weapon_flash_start(effect, unit,
                                      (const unsigned short *)data);
            break;
        case EFFECT_HIT_RECOLOR:
            effect_hit_recolor_start(effect, unit,
                                     (const unsigned short *)data);
            break;
        case EFFECT_PART_SPURT:
            effect_part_spurt_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_KASEK:
            effect_kasek_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_ZANBA:
            effect_zanba_start(effect, unit);
            break;
        case EFFECT_BOKU:
            effect_boku_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_YOTO:
            effect_yoto_start(effect, unit, (const short *)data);
            break;
        case EFFECT_SM_SY:
            effect_sm_sy_start(effect, unit);
            break;
        case EFFECT_DRAGN:
            effect_dragn_start(effect, (const int *)data);
            break;
        case EFFECT_KOKU:
            effect_koku_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_FU_SYURI:
            effect_fu_syuri_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_HITODAMA:
            effect_hitodama_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_KOTEI:
            effect_kotei_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_SUMAU:
            effect_sumau_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_UNAGI_BALL:
            effect_unagi_ball_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_WRECK_SPARKS:
            effect_wreck_sparks_start(effect, unit, (const int *)data);
            // the start function clears used if the unit has no record
            if (!effect->used) {
                refused = 1;
            }
            break;
        case EFFECT_RAY_FLARE:
            effect_ray_flare_start(effect, unit, (const short *)data);
            break;
        case EFFECT_ENMY_BL:
            effect_enmy_bl_start(effect, unit, (const unsigned short *)data);
            break;
        case EFFECT_ITEM_GLOW:
            effect_item_glow_start(effect, unit, (const short *)data);
            break;
        case EFFECT_ROD_HIT:
            effect_rod_hit_start(effect, unit, (const EffectImpactStart *)data);
            break;
        case EFFECT_EMPTY:
            effect_ed_start(effect, unit);
            break;
        case EFFECT_DROP_COLLECT:
            effect_drop_collect_start(effect, unit,
                                      (const unsigned char *)data);
            break;
        case EFFECT_ROD_RISE:
            effect_rod_rise_start(effect, unit);
            break;
        case EFFECT_ROD_SPREAD:
            effect_rod_spread_start(effect, unit);
            break;
        case EFFECT_BREATH_PULSE:
            effect->animates = 0;
            effect->life = -1;
            // @hack redundant: here and for EFFECT_SCENE_BLOOD,
            // EFFECT_PLAYER_BLOOD_SPRAY, EFFECT_T_FIRE and EFFECT_TITAN_SWORD,
            // the effect already holds unit
            effect->unit = unit;
            effect->breath_pulse_words.breath_on = 0;
            break;
        case EFFECT_SCENE_BLOOD:
            effect->animates = 0;
            effect->life = 40;
            effect->unit = unit;
            break;
        case EFFECT_OVERHEAD_OVERLAY:
            effect_overhead_overlay_start(effect);
            break;
        case EFFECT_PLAYER_BLOOD_SPRAY:
            effect->animates = 0;
            effect->life = 10;
            effect->unit = unit;
            break;
        case EFFECT_PLAYER_BLOOD_BURST:
            effect_player_blood_burst_start(effect, unit);
            break;
        case EFFECT_TOGGLE_OFF_FLASH:
            effect_toggle_off_flash_start(effect);
            break;
        case EFFECT_TOGGLE_FLASH:
            effect_toggle_flash_start(effect);
            break;
        case EFFECT_T_FIRE:
            actor_take(unit, 0x8700, 0, 0, 0);
            effect->animates = 0;
            effect->life = -1;
            effect->unit = unit;
            break;
        case EFFECT_TITAN_SWORD:
            effect->animates = 0;
            effect->life = -1;
            effect->unit = unit;
            break;
        case EFFECT_BODY_PUFFS:
            effect->other = (Unit *)data;
            switch (unit->kind) {
            case CHAR_HAMU:
                effect->life = rand() % 4 + 18;
                break;
            case CHAR_MIST:
            case CHAR_MIMIC:
                effect_release(effect);
                break;
            default:
                effect->life = rand() % 20 + 60;
                break;
            }
            break;
        }
        result = 1;
        if (refused) {
            effect->used = 0;
            result = 0;
        }
        break;
    }
    return result;
}

unsigned char effect_start_at(unsigned char kind, const float *position,
                              void *data, Unit *unit, int bound)
{
    Effect *effect = effects;
    int result = 0;
    if (kind >= EFFECT_NO_KIND) {
        return 0;
    }
    if (unit && unit->sounds_and_effects_off == 1) {
        return 0;
    }
    for (int i = 0; i < EFFECTS; i++, effect++) {
        if (effect->used) {
            continue;
        }
        effect_reset(effect);
        effect->frame = EFFECT_KIND_MESHES(kind).first;
        effect->used = 1;
        effect->kind = kind;
        effect->life = EFFECT_KIND_MESHES(kind).life;
        if (position) {
            floats3_copy(&effect->position.x, position);
        }
        if (unit && bound == 1) {
            effect->model = unit->model;
            effect->unit = unit;
        } else {
            effect->model = (Model *)loaded_files[LOADED_MODEL].data;
            effect->unit = 0;
        }
        effect->bound = bound;
        switch (kind) {
        case EFFECT_STATIC_LOOP:
            effect->animates = 0;
            effect->at_end = EFFECT_LOOP_AT_END;
            break;
        case EFFECT_WARP: {
            Effect *other = effects;
            for (int j = 0; j < EFFECTS; j++, other++) {
                if (other->used && other != effect &&
                    other->kind == EFFECT_WARP && other->unit == unit) {
                    effect_reset(effect);
                    return 0;
                }
            }
            effect_warp_start(effect, (const short *)data);
            break;
        }
        case EFFECT_FOG_FLASH:
            effect_fog_flash_start(effect, (const short *)data);
            break;
        case EFFECT_POINT_LIGHT:
            effect_point_light_start(effect, unit,
                                     (const EffectLightStart *)data);
            break;
        case EFFECT_GROUND_BURST:
            // @bug memory: passing &data makes the start read the arguments as
            // an EffectGroundBurstStart. no caller requests a ground burst
            // through effect_start_at
            effect_ground_burst_start(effect, unit,
                                      (const EffectGroundBurstStart *)&data);
            break;
        case EFFECT_BOMB_BURST: {
            effect_bomb_burst_start(effect, unit);
            EffectLightStart start;
            start.preset = EFFECT_LIGHT_PRESET_BURST;
            start.group = 1;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 24;
            effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0,
                            0);
            break;
        }
        case EFFECT_WRECK_BURST: {
            effect_wreck_burst_start(effect, unit, (Effect *)data);
            EffectLightStart start;
            start.preset = EFFECT_LIGHT_PRESET_BURST;
            start.group = 1;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 24;
            effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0,
                            0);
            break;
        }
        }
        result = 1;
        break;
    }
    return result;
}
