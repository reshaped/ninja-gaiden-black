// the starts of EFFECT_WEAPON_SPARKS, EFFECT_GLINT, EFFECT_PULSING_SPURT,
// EFFECT_SWAT, EFFECT_ARMY, EFFECT_UFO, EFFECT_TANK, EFFECT_HELI,
// EFFECT_TRUCK_SHOT, EFFECT_HITODAMA and EFFECT_KOTEI

#include <stdlib.h>
#include "actor/actor.h"
#include "camera/rig.h"
#include "character/info.h"
#ifdef NGB_ARM64
#include "collision/mesh.h"
#endif
#include "collision/probe.h"
#include "effect/blade.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/level.h"
#include "item/unit.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

#define EFFECT_ARMY_SWAT_RUMBLE_KIND 0xee
#define EFFECT_ARMY_SWAT_RUMBLE_PRIORITY 5

#define EFFECT_WEAPON_SPARKS_LIGHT_STEPS 6000

// how many meshes, one after another in its model, a muzzle flash picks from
#define EFFECT_MUZZLE_FLASH_MESHES 6

void effect_weapon_sparks_start(Effect *effect, Unit *unit)
{
    effect->unit = unit_carried_item(unit, 0);
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    effect->other = unit;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.5F, 1.5F, 0.75F, 1.0F);
    PointLight light;
    light.position[0] = effect->position.x;
    light.position[1] = effect->position.y;
    light.position[2] = effect->position.z;
    light.color[0] = effect->color.x;
    light.color[1] = effect->color.y;
    light.color[2] = effect->color.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.15F;
    light.attenuation[2] = 0.05F;
    light.group = 1;
    light.priority = 1;
    light.range = 2.0F;
    // @bug logic: the light is taken for EFFECT_WEAPON_SPARKS_LIGHT_STEPS
    // steps, but the effect runs until released. past those steps, another
    // effect may hold the light. the update still sets it, and effect_release
    // frees it
    effect->light = effect_light_take(&light, EFFECT_WEAPON_SPARKS_LIGHT_STEPS);
}

void effect_glint_start(Effect *effect, Unit *unit)
{
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->unit->family) {
    case UNIT_ITEM:
        switch (effect->unit->kind) {
        case ITEM_HAM:
            vector_set(&effect->glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
            // @hack redundant: hammer_level cleared, as effect_reset left it,
            // here and for a CHAR_REI
            effect->glint_words.hammer_level = 0;
            effect->frame = 2;
            break;
        case ITEM_HAMMER:
        case ITEM_E_HAMMER:
        case ITEM_E_HAMMER2:
            effect->other = item_unit_carrier_or_owner(unit);
            if (!effect->other) {
                effect_release(effect);
            } else if (effect->other->family != UNIT_CHARACTER) {
                effect_release(effect);
            } else {
                vector_set(&effect->glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
                switch (effect->other->kind) {
                case CHAR_RYU:
                case CHAR_E_RYU: {
                    unsigned short level = item_level(effect->unit->kind);
                    // @hack redundant: a test whose two arms are both level
                    effect->glint_words.hammer_level =
                        level > 0 ? level : level;
                    effect->frame = 0x18;
                    break;
                }
                case CHAR_REI:
                    effect->glint_words.hammer_level = 0;
                    effect->frame = 2;
                    break;
                default:
                    effect_release(effect);
                    break;
                }
            }
            break;
        case ITEM_ZANBA:
        case ITEM_E_ZANBA:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
            effect->frame = 0xe;
            vector_set(&effect->glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
            break;
        }
        break;
    case UNIT_CHARACTER:
        switch (effect->unit->kind) {
        case CHAR_HAMU:
            effect->frame = 0x16;
            vector_set(&effect->glint.scale, 0.8F, 0.8F, 1.0F, 1.0F);
            break;
        case CHAR_ARIO:
            effect->frame = 0x1a;
            vector_set(&effect->glint.scale, 0.3F, 0.3F, 1.0F, 1.0F);
            break;
        }
        break;
    }
}

void effect_pulsing_spurt_start(Effect *effect, const unsigned short *variant)
{
    effect->pulsing_spurt_words.state = *variant;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    if (effect->pulsing_spurt_words.state != 0) {
        effect_release(effect);
    }
}

#define EFFECT_SWAT_FLASH_LIFE 18
#define EFFECT_SWAT_M_BLT_06_SOUND                                             \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_M_SWA, 0x1a)
#define EFFECT_SWAT_SMOKEBOM_SOUND                                             \
    (BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_SMOKEBOM, 0) | SOUND_CUT_BY_HIT)
#define EFFECT_SWAT_SMOKEBOM_LIGHT_STEPS 20
#define EFFECT_SWAT_SMOKEBOM_SHAKE 19 // one of CAMERA_SHAKES
#define EFFECT_SWAT_FLASH_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SWAT, 0x1a)
#define EFFECT_SWAT_BALL_SOUND                                                 \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_SWA, 0xc) |                \
     SOUND_CUT_BY_HIT)

void effect_swat_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    effect->swat_words.state = *variant;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->swat_words.state) {
    case EFFECT_SWAT_FLIGHT: {
        Unit *carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->family != UNIT_CHARACTER) {
            break;
        }
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            Unit *carried = unit_carried_item(carrier, i);
            if (carried && (carried->kind == ITEM_GRENADE ||
                            carried->kind == ITEM_M_GRE)) {
                effect->other = carried;
                effect->life = -1;
                return;
            }
        }
        break;
    }
    case EFFECT_SWAT_FLASH: {
        // assume unit is an item without checking its family
        EffectGroundImpactStart place;
        place.variant = EFFECT_GROUND_IMPACT_PUFFS;
        floats3_copy(&place.position.x, effect->unit->position);
        vector_copy3(&place.normal, &axis_y);
        Vector offset;
        vector_scale(&offset, &axis_y, 0.05F);
        vector_add(&place.position, &place.position, &offset);
        // @bug uninitialized: place.surface is never set. out of the water,
        // EFFECT_GROUND_IMPACT's start reads a mesh kind from it. that decides
        // whether it sets meshes_08_particles' meshes_end and wind
#ifdef NGB_ARM64
        // the xbox value is unknown. choose a kind that leaves the list alone
        place.surface = MESH_KIND_NOT_GROUND << SURFACE_MESH_KIND_SHIFT;
#endif
        if (unit->kind != ITEM_SMOKEBOM) {
            effect_start(EFFECT_GROUND_IMPACT, effect->unit, &place, 0);
        }
        EffectLightStart start;
        start.preset = EFFECT_LIGHT_PRESET_BURST;
        start.group = 0;
        start.priority = 3;
        start.unk_0 = 0;
        start.steps = EFFECT_SWAT_FLASH_LIFE;
        effect_start_at(EFFECT_POINT_LIGHT, &effect->position.x, &start, 0, 0);
        effect->life = EFFECT_SWAT_FLASH_LIFE;
        screen_shade_track_add(0x2b, 1, 5, 5);
        effect->bound = 0;
        if (unit->kind == ITEM_M_BLT_06) {
            effect_sound(EFFECT_SWAT, EFFECT_SWAT_M_BLT_06_SOUND,
                         &effect->position, effect->unit - units, 0);
        } else if (unit->kind == ITEM_SMOKEBOM) {
            EffectImpactStart at;
            floats3_copy(&at.position.x, effect->unit->position);
            vector_copy3(&at.direction, &axis_y);
            at.variant = EFFECT_IMPACT_SMOKE_DISTORTION;
            effect_start(EFFECT_IMPACT, effect->unit, &at, 0);
            at.variant = EFFECT_IMPACT_SMOKE_RISE;
            effect_start(EFFECT_IMPACT, effect->unit, &at, 0);
            at.position.y += 0.5F;
            at.variant = EFFECT_IMPACT_CROSSED;
            effect_start(EFFECT_IMPACT, effect->unit, &at, 0);
            at.variant = EFFECT_IMPACT_TILTED;
            effect_start(EFFECT_IMPACT, effect->unit, &at, 0);
            effect_sound(EFFECT_SWAT, EFFECT_SWAT_SMOKEBOM_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
            actor_start(effect->unit, 0x8000, 0);
            camera_rig_shake_at(0, EFFECT_SWAT_SMOKEBOM_SHAKE,
                                effect->unit->position);
            effect_outward_puffs_emit_rings(8, effect->unit, 0);
            blade_sparks_emit(&axis_y, effect->unit->position, &axis_y,
                              effect->unit);
            blade_sparks_emit(&axis_y, effect->unit->position, &axis_y,
                              effect->unit);
            blade_sparks_emit(&axis_y, effect->unit->position, &axis_y,
                              effect->unit);
            blade_sparks_emit(&axis_y, effect->unit->position, &axis_y,
                              effect->unit);
            PointLight light;
            light.priority = 1;
            light.color[0] = 1.0F;
            light.color[1] = 1.0F;
            light.color[2] = 1.0F;
            light.position[0] = effect->unit->position[0];
            light.position[1] = effect->unit->position[1];
            light.position[2] = effect->unit->position[2];
            light.range = 4.0F;
            light.attenuation[0] = 0.0F;
            light.attenuation[1] = 0.15F;
            light.attenuation[2] = 0.4F;
            light.group = 1;
            effect_light_take(&light, EFFECT_SWAT_SMOKEBOM_LIGHT_STEPS);
        } else {
            effect_sound(EFFECT_SWAT, EFFECT_SWAT_FLASH_SOUND,
                         &effect->position, effect->unit - units, 0);
        }
        rumble_request_set(player_pads[0], EFFECT_ARMY_SWAT_RUMBLE_KIND,
                           EFFECT_ARMY_SWAT_RUMBLE_PRIORITY,
                           effect->unit - units, &effect->position.x);
        return;
    }
    case EFFECT_SWAT_SPURT:
        effect->life = 40;
        return;
    case EFFECT_SWAT_STICK: {
        Unit *stick = item_carried_by(unit, ITEM_STICK_00, ITEM_M_STICK);
        if (!stick) {
            break;
        }
        effect->unit = stick;
        effect->model = stick->model;
        effect->other = unit;
        effect->life = -1;
        effect->frame = rand() % 3 + 1;
        return;
    }
    case EFFECT_SWAT_BALL: {
        Unit *carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->family != UNIT_CHARACTER) {
            break;
        }
        // @hack redundant: unit, model, bound, animates and position stored
        // again with the values they hold. the first two scales, the turns and
        // touched_player cleared, as effect_reset left them
        effect->unit = unit;
        effect->model = unit->model;
        effect->other = carrier;
        effect->bound = 1;
        effect->animates = 0;
        effect->life = -1;
        floats3_copy(&effect->position.x, unit->position);
        effect->swat_words.phase = EFFECT_SWAT_BALL_STARTED;
        vector_set(&effect->swat.every_phase_scale, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&effect->swat.started_scale, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&effect->swat.thrown_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->swat.mesh_3_turn = 0.0F;
        effect->swat.mesh_6_turn = 0.0F;
        effect->swat.mesh_0_turn = 0.0F;
        effect->swat_words.touched_player = 0;
        effect_sound(EFFECT_SWAT, EFFECT_SWAT_BALL_SOUND,
                     &effect->other->positions[0], effect->other - units, 0);
        return;
    }
    }
    effect_release(effect);
}

#define EFFECT_ARMY_MUZZLE_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_FORT, 0)

void effect_army_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    effect->army_words.state = *variant;
    // @hack redundant: burst_steps cleared, as effect_reset left it
    effect->army_words.burst_steps = 0;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->army_words.state) {
    case EFFECT_ARMY_GRENADE: {
        Unit *carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->family != UNIT_CHARACTER) {
            break;
        }
        effect->other = carrier;
        effect->life = -1;
        return;
    }
    case EFFECT_ARMY_ROCKET_FLIGHT: {
        effect->life = -1;
        Unit *carrier = item_unit_carrier_or_owner(unit);
        effect->other = carrier;
        if (!carrier) {
            break;
        }
        Unit *launcher = item_carried_by(carrier, ITEM_AMY_ROC, ITEM_M_A_ROC);
        if (!launcher) {
            break;
        }
        effect->unit = launcher;
        effect->other = unit;
        effect->model = launcher->model;
        vector_set(&effect->army_rocket_flight.facing_scale, 0.25F, 0.25F,
                   0.25F, 1.0F);
        vector_set(&effect->army_rocket_flight.tail_scale, 0.2F, 0.2F, 0.2F,
                   1.0F);
        // @hack spelling: a local takes the offset and vector_copy3 moves it to
        // nozzle_offset. vector_set_xyz can write nozzle_offset directly
        Vector offset;
        vector_set_xyz(&offset, 0.0F, 0.0F, -0.3F);
        vector_copy3(&effect->army_rocket_flight.nozzle_offset, &offset);
        effect->nodes[0] = model_node_add(effect->model, 1);
        return;
    }
    case EFFECT_ARMY_ROCKET_BURST: {
        // @hack redundant: unit stored as effect_start left it
        effect->unit = unit;
        effect->life = 60;
        Unit *carrier = item_unit_carrier_or_owner(unit);
        effect->other = carrier;
        if (!carrier) {
            break;
        }
        rumble_request_set(player_pads[0], EFFECT_ARMY_SWAT_RUMBLE_KIND,
                           EFFECT_ARMY_SWAT_RUMBLE_PRIORITY, unit - units,
                           unit->position);
        return;
    }
    case EFFECT_ARMY_MUZZLE_FLASH: {
        effect->life = 3;
        effect->other = unit;
        Unit *carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->family != UNIT_CHARACTER) {
            break;
        }
        if (carrier->kind != CHAR_ARMY && carrier->kind != CHAR_M_ARM) {
            break;
        }
        Unit *fort = item_carried_by(carrier, ITEM_FORT, ITEM_M_FORT);
        if (!fort) {
            break;
        }
        effect->unit = fort;
        effect->model = fort->model;
        vector_set(&effect->muzzle_flash.flash_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->muzzle_flash_words.flash_mesh =
            rand() % EFFECT_MUZZLE_FLASH_MESHES + 4;
        effect->muzzle_flash_words.glow_mesh = 0xb;
        effect->muzzle_flash_words.muzzle_corner = rand() % 4;
        // @hack redundant: the four initial vectors and the random angles
        // in the final unk_10 vector go unread
        vector_set(&effect->muzzle_flash.unk_10[0], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[1], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[2], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[3], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set_xyz(&effect->muzzle_flash.muzzle_offset, 0.3F, 0.28F, 2.0F);
        unsigned short corner = effect->muzzle_flash_words.muzzle_corner;
        if (corner == 1 || corner == 2) {
            effect->muzzle_flash.muzzle_offset.x *= -1.0F;
        }
        if (corner == 2 || corner == 3) {
            effect->muzzle_flash.muzzle_offset.y = -0.18F;
        }
        effect->muzzle_flash.unk_10[6].x = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].y = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].z = random_fraction() * TURN_RADIANS;
        ModelNode *node = model_node_find(effect->model, 2);
        if (node) {
            matrix_load(node->matrix);
            matrix_current_transform_point(
                &effect->position.x, &effect->muzzle_flash.muzzle_offset.x);
        } else {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 2]);
            matrix_current_transform_point(
                &effect->position.x, &effect->muzzle_flash.muzzle_offset.x);
        }
        if (rand() % 2 == 0) {
            effect_sound(EFFECT_ARMY, EFFECT_ARMY_MUZZLE_SOUND,
                         &fort->positions[0], fort - units, 0);
        }
        return;
    }
    case EFFECT_ARMY_GUN_BURST:
        effect_army_gun_burst_start(effect, unit);
        return;
    case EFFECT_ARMY_GUN_SMOKE:
        effect_army_gun_smoke_start(effect, unit);
        return;
    }
    effect_release(effect);
}

#define EFFECT_UFO_BEAM_SOUND                                                  \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UFO, 5) | SOUND_CUT_BY_HIT)

void effect_ufo_start(Effect *effect, Unit *unit, const unsigned short *variant)
{
    unsigned short state = *variant;
    Unit *bearer = 0;
    if (unit->family == UNIT_ITEM) {
        bearer = item_unit_carrier_or_owner(unit);
    } else if (unit->family == UNIT_CHARACTER) {
        bearer = unit;
    }
    if (!bearer || bearer->family == UNIT_NO_FAMILY || !bearer->model) {
        effect_release(effect);
        return;
    }
    effect->ufo_words.state = state;
    effect->other = unit;
    effect->unit = bearer;
    effect->model = bearer->model;
    effect->animates = 0;
    effect->bound = 1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->ufo_words.state) {
    case EFFECT_UFO_BEAM: {
        // @hack redundant: unk_14c, which nothing reads, here and below
        effect->unk_14c = 1;
        effect->life = -1;
        vector_set_xyz(&effect->ufo.muzzle_offset, 0.0F, -0.02F, 0.63F);
        ModelNode *node = model_node_find(effect->model, 6);
        if (node) {
            matrix_load(node->matrix);
            matrix_current_transform_point(&effect->position.x,
                                           &effect->ufo.muzzle_offset.x);
        } else {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 6]);
            matrix_current_transform_point(&effect->position.x,
                                           &effect->ufo.muzzle_offset.x);
        }
        Vector ahead;
        vector_copy3(
            &ahead,
            (const Vector *)&effect->other->matrices[0].m[MATRIX_ROW_Z]);
        vector_set_length(&ahead, &ahead, EFFECT_UFO_BEAM_LENGTH);
        vector_add(&effect->ufo.heads[0], &effect->position, &ahead);
        for (int i = 1; i < EFFECT_UFO_STRIP_POINTS_MOST; i++) {
            vector_copy3(&effect->ufo.heads[i], &effect->ufo.heads[0]);
        }
        vector_set(&effect->ufo.muzzle_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->ufo.end_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->nodes[0] = model_node_add(effect->model, 0x1a);
        effect_sound(EFFECT_UFO, EFFECT_UFO_BEAM_SOUND, &effect->position,
                     bearer - units, 0);
        return;
    }
    case EFFECT_UFO_BEAM_HIT: {
        // the bearer check accepts a character. item_unit_carrier_or_owner then
        // returns null for that character and the beam hit ends
        Unit *carrier = item_unit_carrier_or_owner(unit);
        if (!carrier || carrier->family == UNIT_NO_FAMILY || !carrier->model) {
            break;
        }
        effect->unit = carrier;
        effect->other = unit;
        effect->model = carrier->model;
        effect->life = 20;
        effect->ufo_beam_hit_words.emit_steps = 20;
        vector_copy3(&effect->position, &units[0].points[0]);
        return;
    }
    case EFFECT_UFO_TURNING_PAIR:
        effect->model = effect->other->model;
        effect->unk_14c = 1;
        effect->life = -1;
        vector_set_xyz(&effect->ufo_turning_pair.offset, -0.23F, -0.1F, 0.0F);
        matrix_load_at(&effect->other->matrices[0], effect->other->position);
        matrix_multiply(&effect->other->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->ufo_turning_pair.offset.x);
        effect->ufo_turning_pair.facing_size = 1.0F;
        effect->ufo_turning_pair.unk_4 = 1.0F;
        effect->ufo_turning_pair.unk_8 = 1.0F;
        effect->ufo_turning_pair.turn_sine = 1.0F;
        effect->ufo_turning_pair.width = 1.0F;
        effect->ufo_turning_pair.length = 1.0F;
        effect->ufo_turning_pair.turn = 0.0F;
        effect->ufo_turning_pair.turn_cosine = 1.0F;
        effect->ufo_turning_pair.start_turn =
            random_fraction() * QUARTER_TURN_RADIANS;
        effect->ufo_turning_pair.turn_step = TURN_RADIANS / 40;
        effect->nodes[0] = model_node_add(effect->model, 0x20);
        effect->nodes[1] = model_node_add(effect->model, 0x20);
        effect->nodes[2] = model_node_add(effect->model, 0x1f);
        return;
    }
    effect_release(effect);
}

#define EFFECT_TANK_SHELL_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0xf)
#define EFFECT_TANK_MUZZLE_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0x12)

void effect_tank_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    effect->tank_words.state = *variant;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->tank_words.state) {
    case EFFECT_TANK_CHAIN_JETS:
        // @hack redundant: life set again to the -1 it holds, here and below
        effect->life = -1;
        return;
    case EFFECT_TANK_FRONT_JETS:
        effect->life = 40;
        return;
    case EFFECT_TANK_REAR_JETS:
    case EFFECT_TANK_THIN_REAR_JETS:
        effect->life = -1;
        effect->tank_words.jet_speed = variant[1];
        return;
    case EFFECT_TANK_MUZZLE_FLASH: {
        effect->life = 6;
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->unit = effect->other;
        effect->model = effect->other->model;
        vector_set(&effect->muzzle_flash.flash_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        // @hack redundant: the four initial vectors and the random angles
        // in the final unk_10 vector go unread
        vector_set(&effect->muzzle_flash.unk_10[0], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[1], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[2], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[3], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set_xyz(&effect->muzzle_flash.muzzle_offset, 0.0F, 0.1F, 1.6F);
        effect->muzzle_flash_words.flash_mesh =
            rand() % EFFECT_MUZZLE_FLASH_MESHES + 0xb;
        effect->muzzle_flash_words.glow_mesh = 0x12;
        effect->muzzle_flash.unk_10[6].x = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].y = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].z = random_fraction() * TURN_RADIANS;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->muzzle_flash.muzzle_offset.x);
        effect_sound(EFFECT_TANK, EFFECT_TANK_MUZZLE_SOUND,
                     &effect->other->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_TANK_SHELL: {
        // @hack spelling: found holds the result of the null test on other,
        // though other could be tested after its family
        int found = 1;
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other) {
            found = 0;
        }
        // @bug memory: item_unit_carrier_or_owner can return null. reading
        // other->family before checking found dereferences it
        if (effect->other->family == UNIT_CHARACTER && found) {
            effect_sound(EFFECT_TANK, EFFECT_TANK_SHELL_SOUND,
                         &effect->other->positions[0], effect->other - units,
                         0);
        } else {
            effect_sound(EFFECT_TANK, EFFECT_TANK_SHELL_SOUND,
                         &effect->unit->positions[0], effect->unit - units, 0);
        }
        effect->life = -1;
        effect->bound = 0;
        return;
    }
    case EFFECT_TANK_MUZZLE_FLARE: {
        Vector ahead;
        vector_set(&ahead, 0.0F, 0.0F, 4.8F, 1.0F);
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family != UNIT_CHARACTER) {
            break;
        }
        ModelNode *node = model_node_find(effect->other->model, 1);
        if (!node) {
            break;
        }
        matrix_load_at(node->matrix, effect->other->position);
        matrix_current_transform_point(&effect->position.x, &ahead.x);
        if (effect->other->carrier == UNIT_NONE) {
            break;
        }
        Unit *carrier = &units[effect->other->carrier];
        // @hack redundant: carrier's null test. the address of an element of
        // units is never null
        if (!carrier || carrier->family != UNIT_CHARACTER ||
            carrier->kind != CHAR_TANK) {
            break;
        }
        effect->model = carrier->model;
        effect->life = 24;
        effect->bound = 0;
        return;
    }
    }
    effect_release(effect);
}

// maximum simultaneous helicopter rocket bursts by load, including the new
// burst. each start can retire only the oldest, so a lower limit can leave too
// many active
#define EFFECT_HELI_ROCKET_BURST_MOST 6
#define EFFECT_HELI_ROCKET_BURST_MOST_AT_HIGH_LOAD 4
#define EFFECT_HELI_ROCKET_BURST_MOST_AT_TOP_LOAD 3
#define EFFECT_HELI_ROCKET_BURST_HIGH_LOAD 90.0F
#define EFFECT_HELI_ROCKET_BURST_TOP_LOAD 95.0F
#define EFFECT_HELI_BURST_MOVE 3
#define EFFECT_HELI_MUZZLE_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 3)
#define EFFECT_HELI_ROCKET_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 1)
#define EFFECT_HELI_ROCKET_BURST_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 2)
#define EFFECT_HELI_ROUND_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_HELI, 7)

void effect_heli_start(Effect *effect, Unit *unit,
                       const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    effect->heli_words.state = state;
    effect->model = effect->unit->model;
    effect->animates = 0;
    effect->life = -1;
    effect->bound = 1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->heli_words.state) {
    case EFFECT_HELI_DOWNWASH:
        effect->heli_words.emits_now = 1;
        if (effect->unit->model) {
            return;
        }
        break;
    case EFFECT_HELI_MUZZLE_FLASH: {
        effect->life = 6;
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->unit = effect->other;
        effect->model = effect->other->model;
        vector_set(&effect->muzzle_flash.flash_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        // @hack redundant: the four initial vectors and the random angles
        // in the final unk_10 vector go unread
        vector_set(&effect->muzzle_flash.unk_10[0], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[1], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[2], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[3], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set_xyz(&effect->muzzle_flash.muzzle_offset, 0.0F, 0.0F, 3.1F);
        effect->muzzle_flash_words.flash_mesh =
            rand() % EFFECT_MUZZLE_FLASH_MESHES + 0x2b;
        effect->muzzle_flash_words.glow_mesh = 0x32;
        effect->muzzle_flash.unk_10[6].x = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].y = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].z = random_fraction() * TURN_RADIANS;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->muzzle_flash.muzzle_offset.x);
        effect_sound(EFFECT_HELI, EFFECT_HELI_MUZZLE_SOUND,
                     &effect->other->positions[0], effect->unit - units, 0);
        return;
    }
    case EFFECT_HELI_ROCKET_FLIGHT: {
        // @hack redundant: life set again to the -1 it holds, here and below
        effect->life = -1;
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->unit = effect->other;
        effect->other = unit;
        effect->model = effect->unit->model;
        vector_set(&effect->heli_rocket_flight.facing_scale, 1.0F, 1.0F, 1.0F,
                   1.0F);
        vector_set(&effect->heli_rocket_flight.tail_scale, 1.0F, 1.0F, 2.0F,
                   1.0F);
        vector_set_xyz(&effect->heli_rocket_flight.nozzle_offset, 0.0F, 0.0F,
                       -1.0F);
        effect->nodes[0] =
            node_add(effect->model->file, &effect->model->nodes, 0x1e);
        effect_sound(EFFECT_HELI, EFFECT_HELI_ROCKET_SOUND, &unit->positions[0],
                     unit - units, 0);
        return;
    }
    case EFFECT_HELI_ROCKET_BURST: {
        int most;
        if (system_state.cpu_load < EFFECT_HELI_ROCKET_BURST_HIGH_LOAD &&
            system_state.gpu_load < EFFECT_HELI_ROCKET_BURST_HIGH_LOAD) {
            most = EFFECT_HELI_ROCKET_BURST_MOST;
        } else if (system_state.cpu_load < EFFECT_HELI_ROCKET_BURST_TOP_LOAD &&
                   system_state.gpu_load < EFFECT_HELI_ROCKET_BURST_TOP_LOAD) {
            most = EFFECT_HELI_ROCKET_BURST_MOST_AT_HIGH_LOAD;
        } else {
            most = EFFECT_HELI_ROCKET_BURST_MOST_AT_TOP_LOAD;
        }
        if (most < effects_count(EFFECT_HELI, EFFECT_HELI_ROCKET_BURST)) {
            Effect *oldest =
                effect_find_oldest(EFFECT_HELI, EFFECT_HELI_ROCKET_BURST);
            if (oldest) {
                actors_release_unit(oldest->unit);
                if (oldest != effect) {
                    effect_release(oldest);
                }
            }
        }
        // point aliases the unit position. a hit moves the unit just above the
        // surface and changes point with it
        const Vector *point = &unit->positions[0];
        Vector from;
        Vector hit;
        {
            Vector to;
            vector_copy3(&from, point);
            vector_copy3(&to, point);
            from.y += 0.5F;
            to.y -= 2.0F;
            if (probe_segment(0, &from.x, &to.x, &hit, 0, 0, 0)) {
                hit.y += 0.25F;
                vector_copy3(&unit->positions[0], &hit);
            }
        }
        effect_sound(EFFECT_HELI, EFFECT_HELI_ROCKET_BURST_SOUND, point,
                     unit - units, 0);
        if (unit->move == EFFECT_HELI_BURST_MOVE) {
            actor_start(unit, 0x8010, 0);
            effect_body_puffs_emit_burst(unit, &point->x, 1.2F, 45);
            for (int i = 0; i < 2; i++) {
                Vector at;
                at.x = (random_fraction() - 0.5F) * 3.0F;
                at.y = (random_fraction() - 0.5F) * 3.0F;
                at.z = (random_fraction() - 0.5F) * 3.0F;
                floats3_add_stepped(&at.x, &point->x, &at.x);
                effect_body_puffs_emit_burst(unit, &at.x, 1.2F, 40);
            }
        } else {
            actor_start(unit, 0x8000, 0);
        }
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->model = effect->other->model;
        effect->life = 36;
        return;
    }
    case EFFECT_HELI_ROUND:
        effect->life = -1;
        effect_sound(EFFECT_HELI, EFFECT_HELI_ROUND_SOUND, &unit->positions[0],
                     unit - units, 0);
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->model = effect->other->model;
        return;
    case EFFECT_HELI_REAR_JETS:
    case EFFECT_HELI_FRONT_JETS:
        effect->life = -1;
        return;
    }
    effect_release(effect);
}

#define EFFECT_TRUCK_SHOT_MUZZLE_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 3)
#define EFFECT_TRUCK_SHOT_TANK_LAUNCH_SOUND                                    \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TANK, 0x16)
#define EFFECT_TRUCK_SHOT_LAUNCH_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 0)

void effect_truck_shot_start(Effect *effect, Unit *unit,
                             const unsigned short *variant)
{
    effect->truck_shot_words.state = *variant;
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->truck_shot_words.state) {
    case 0:
        // @hack redundant: life set again to the -1 it holds, here and below
        effect->life = -1;
        effect_release(effect);
        return;
    case 4:
        effect->life = -1;
        // @hack redundant: burst_step set, which effect_release below clears
        effect->truck_shot_words.burst_step = variant[1];
        effect_release(effect);
        return;
    case EFFECT_TRUCK_SHOT_MUZZLE_FLASH: {
        effect->life = 6;
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        // without a carrier this pointer lies beyond units. only its index is
        // used
        Unit *carrier = &units[effect->other->carrier];
        effect->unit = effect->other;
        effect->model = effect->other->model;
        vector_set(&effect->muzzle_flash.flash_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        // @hack redundant: the four initial vectors and the random angles
        // in the final unk_10 vector go unread
        vector_set(&effect->muzzle_flash.unk_10[0], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[1], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[2], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->muzzle_flash.unk_10[3], 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set_xyz(&effect->muzzle_flash.muzzle_offset, 0.0F, 0.08F, 1.0F);
        effect->muzzle_flash_words.flash_mesh =
            rand() % EFFECT_MUZZLE_FLASH_MESHES + 4;
        effect->muzzle_flash_words.glow_mesh = 0xb;
        effect->muzzle_flash.unk_10[6].x = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].y = random_fraction() * TURN_RADIANS;
        effect->muzzle_flash.unk_10[6].z = random_fraction() * TURN_RADIANS;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_transform_point(&effect->position.x,
                                       &effect->muzzle_flash.muzzle_offset.x);
        if (rand() % 2 == 0) {
            effect_sound(EFFECT_TANK, EFFECT_TRUCK_SHOT_MUZZLE_SOUND,
                         &effect->other->positions[0], carrier - units, 0);
        }
        return;
    }
    case EFFECT_TRUCK_SHOT_FLIGHT:
        effect->other = item_unit_carrier_or_owner(unit);
        if (!effect->other || effect->other->family == UNIT_NO_FAMILY ||
            !effect->other->model) {
            break;
        }
        effect->model = effect->other->model;
        effect->life = -1;
        if (unit->kind == ITEM_BULLT_13) {
            effect_sound(EFFECT_SWAT, EFFECT_TRUCK_SHOT_TANK_LAUNCH_SOUND,
                         &effect->other->positions[0], effect->unit - units, 0);
        } else {
            effect_sound(EFFECT_SWAT, EFFECT_TRUCK_SHOT_LAUNCH_SOUND,
                         &effect->other->positions[0], effect->unit - units, 0);
        }
        return;
    case EFFECT_TRUCK_SHOT_BURST:
        // @hack redundant: unit stored as effect_start left it
        effect->unit = unit;
        effect->life = 120;
        effect->other = item_unit_carrier_or_owner(unit);
        if (effect->other) {
            return;
        }
        break;
    }
    effect_release(effect);
}

#define EFFECT_HITODAMA_FIRST_SCRIPT_MOVE 1

void effect_hitodama_start(Effect *effect, Unit *unit,
                           const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!unit->model) {
        effect_release(effect);
    } else {
        effect->hitodama_words.state = state;
        // @hack redundant: unit stored as effect_start left it
        effect->unit = unit;
        effect->model = unit->model;
        effect->animates = 0;
        effect->life = -1;
        effect->bound = 1;
        vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
        switch (effect->hitodama_words.state) {
        case EFFECT_HITODAMA_PULSE:
            if (unit->family == UNIT_ITEM && unit->kind == ITEM_HITODAMA) {
                effect->hitodama_words.followed_move = effect->unit->move;
                vector_set(&effect->hitodama.mesh_scales[0], 0.4F, 0.4F, 0.4F,
                           0.0F);
                vector_set(&effect->hitodama.mesh_scales[1], 0.4F, 0.4F, 0.4F,
                           0.0F);
                vector_set(&effect->hitodama.mesh_scales[2], 0.4F, 0.4F, 0.4F,
                           0.0F);
                if (unit->move == EFFECT_HITODAMA_FIRST_SCRIPT_MOVE) {
                    actor_start(unit, 0x8001, 0);
                }
                actor_start(unit, 0x8000, 0);
            } else {
                effect_release(effect);
            }
            break;
        // @hack redundant: cases 1 and 2, which the default's release covers
        case 1:
            effect_release(effect);
            break;
        case 2:
            effect_release(effect);
            break;
        default:
            effect_release(effect);
            break;
        }
    }
}

void effect_kotei_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    effect->kotei_words.state = state;
    // @hack redundant: unit stored as effect_start left it
    effect->unit = unit;
    effect->model = unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->kotei_words.state) {
    case EFFECT_KOTEI_SPIN:
        effect_kotei_spin_start(effect, unit);
        return;
    case 1:
        return;
    case 2:
        return;
    case 3:
        return;
    case 4:
        return;
    case 5:
        return;
    case 6:
        return;
    default:
        effect_release(effect);
        return;
    }
}
