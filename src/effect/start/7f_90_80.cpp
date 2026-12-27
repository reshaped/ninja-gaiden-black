// start functions for EFFECT_DEFEAT, EFFECT_KAGE_PUFFS and kind 0x80. the
// matrix stack takes part 0's own matrix through the unit matrix to find the
// world point of the part

#include <d3d8types.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/query.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "particle/emit.h"
#include "save/saved_game.h"
#include "screen/ripple.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_defeat_shapes_start(Effect *effect, Unit *unit);
void effect_defeat_mesh_runs_start(Effect *effect, Unit *unit);
void effect_defeat_bursts_start(Effect *effect, Unit *unit);
void effect_defeat_puffs_start(Effect *effect, Unit *unit);
void effect_defeat_spatter_start(Effect *effect, Unit *unit);
void effect_defeat_growing_shapes_start(Effect *effect, Unit *unit);
void effect_80_whirl_start(Effect *effect, Unit *unit);
void effect_flakes_start(Effect *effect, Unit *unit);
void effect_80_ripple_start(Effect *effect, Unit *unit);

// the camera shake that plays shake curve 15 upward
#define EFFECT_DEFEAT_SHAKE 24

int unit_held_effect_done[UNITS];

#define EFFECT_DEFEAT_LIFE 80 // where the caller gives none

// EFFECT_DEFEAT_BURSTS and EFFECT_DEFEAT_GROWING_SHAPES override the supplied
// lifetime for some unit kinds
void effect_defeat_start(Effect *effect, Unit *unit,
                         const EffectVariantOverride *params)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release_held(effect, unit);
        return;
    }
    if (unit->family != UNIT_CHARACTER) {
        effect_release_held(effect, unit);
        return;
    }
    if (unit->kind >= UNIT_KIND_END ||
        (!unit->second_model && unit->kind != CHAR_YOKU &&
         unit->kind != CHAR_DRAGN)) {
        effect_release_held(effect, unit);
        return;
    }
    unsigned short variant = effect_defeat_variant_find(unit->kind)->variant;
    if (!variant) {
        effect_release_held(effect, unit);
        return;
    }
    if (params) {
        if (params->variant) {
            effect->variant = params->variant;
        } else {
            effect->variant = variant;
        }
        if (params->life > 0) {
            effect->life = params->life;
        } else {
            effect->life = EFFECT_DEFEAT_LIFE;
        }
    } else {
        effect->variant = variant;
        effect->life = EFFECT_DEFEAT_LIFE;
    }
    // @hack redundant: variant initialisers also clear animates. only
    // EFFECT_DEFEAT_WRECK_SPARKS lacks its own initialiser
    effect->animates = 0;
    // @hack spelling: cases are unsorted. EFFECT_DEFEAT_DRAGN repeats the
    // release after the switch
    switch (effect->variant) {
    case EFFECT_DEFEAT_SHAPES:
        effect_defeat_shapes_start(effect, unit);
        return;
    case EFFECT_DEFEAT_MESH_RUNS:
        effect_defeat_mesh_runs_start(effect, unit);
        return;
    case EFFECT_DEFEAT_BURSTS:
        effect_defeat_bursts_start(effect, unit);
        return;
    case EFFECT_DEFEAT_PUFFS:
        effect_defeat_puffs_start(effect, unit);
        return;
    case EFFECT_DEFEAT_SPATTER:
        effect_defeat_spatter_start(effect, unit);
        return;
    case EFFECT_DEFEAT_WRECK_SPARKS:
        effect_start(EFFECT_WRECK_SPARKS, unit, 0, 1);
        return;
    case EFFECT_DEFEAT_FLAKES:
        effect_flakes_start(effect, unit);
        return;
    case EFFECT_DEFEAT_GROWING_SHAPES:
        effect_defeat_growing_shapes_start(effect, unit);
        return;
    case EFFECT_DEFEAT_DRAGN:
        effect_release_held(effect, unit);
        return;
    }
    effect_release_held(effect, unit);
}

void effect_defeat_shapes_start(Effect *effect, Unit *unit)
{
    EffectImpactStart start;
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    // of the vectors EFFECT_DEFEAT's starts set, only flake_scale is read
    effect->vectors[0].x = random_fraction() * 5.0F + 100.0F;
    effect->vectors[0].y = random_fraction() * TURN_DEGREES;
    effect->vectors[0].z = 0.0F;
    effect->vectors[0].w = 0.0F;
    effect->vectors[1].x = random_fraction() * 5.0F + 100.0F;
    effect->vectors[1].y = effect->vectors[0].y + TURN_DEGREES / 2;
    effect->vectors[1].z = 0.0F;
    effect->vectors[1].w = 0.0F;
    vector_set(&effect->vectors[2], 1.0F, 1.0F, 1.0F, 0.8F);
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    floats3_copy(&start.position.x, &matrix_current.m[12]);
    matrix_pop(1);
    // @hack redundant: start's direction and variant, which nothing reads
    start.direction.x = unit->velocity[0];
    start.direction.y = unit->velocity[1];
    start.direction.z = unit->velocity[2];
    start.variant = EFFECT_IMPACT_CHARGE_TILTED;
    effect_outward_puffs_emit_rings(3, unit, 0);
    Vector up = {0.0F, 1.0F, 0.0F};
    effect_streaks_emit(effect->unit, EFFECT_STREAKS_BLUE_BURST, 1,
                        &start.position, &up);
    camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                        unit->position);
    // @hack redundant: start.position could replace this second calculation of
    // the part 0 point
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector at;
    floats3_copy(&at.x, &matrix_current.m[12]);
    matrix_pop(1);
    PointLight light = {
        {1.0F, 2.0F, 5.0F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 2.0F, 0, 0};
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, effect->life);
    effect_sound(EFFECT_DEFEAT, 0x71, &unit->positions[0], unit - units, 0);
}

void effect_defeat_mesh_runs_start(Effect *effect, Unit *unit)
{
    EffectImpactStart start;
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    effect->vectors[2].x = 1.0F;
    effect->vectors[2].y = 1.0F;
    effect->vectors[2].z = 1.0F;
    effect->vectors[2].w = 0.8F;
    effect->defeat_words.next_pair_step = 0;
    effect->defeat_words.pair_interval = 8;
    Vector up = {0.0F, 1.0F, 0.0F};
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    floats3_copy(&start.position.x, &matrix_current.m[12]);
    matrix_pop(1);
    // @hack redundant: start's direction stored, which nothing reads
    start.direction.x = unit->velocity[0];
    start.direction.y = unit->velocity[1];
    start.direction.z = unit->velocity[2];
    effect_outward_puffs_emit_rings(3, unit, 0);
    effect_streaks_emit(effect->unit, EFFECT_STREAKS_YELLOW_BURST, 1,
                        &start.position, &up);
    camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                        unit->position);
    effect_sound(EFFECT_DEFEAT, 0x71, &unit->positions[0], unit - units, 0);
}

#define EFFECT_DEFEAT_BURSTS_UFO_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UFO, 3)
#define EFFECT_DEFEAT_BURSTS_TRU_K_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_TRUCK, 7)

void effect_defeat_bursts_start(Effect *effect, Unit *unit)
{
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    effect->vectors[2].x = 1.0F;
    effect->vectors[2].y = 1.0F;
    effect->vectors[2].z = 1.0F;
    effect->vectors[2].w = 0.8F;
    effect_emit(EFFECT_FLICKER_SPARKS, effect->unit, 1);
    camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                        unit->position);
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector at;
    floats3_copy(&at.x, &matrix_current.m[12]);
    matrix_pop(1);
    PointLight light = {
        {5.0F, 2.0F, 1.0F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 2.0F, 0, 0};
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, effect->life);
    switch (unit->kind) {
    case CHAR_UFO:
        effect->life = 20;
        effect_sound(EFFECT_DEFEAT, EFFECT_DEFEAT_BURSTS_UFO_SOUND,
                     &effect->position, unit - units, 0);
        break;
    case CHAR_TRU_K:
        effect->life = 24;
        effect_sound(EFFECT_DEFEAT, EFFECT_DEFEAT_BURSTS_TRU_K_SOUND,
                     &effect->position, unit - units, 0);
        break;
    }
}

void effect_defeat_puffs_start(Effect *effect, Unit *unit)
{
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->vectors[2].x = 1.0F;
    effect->vectors[2].y = 1.0F;
    effect->vectors[2].z = 1.0F;
    effect->vectors[2].w = 0.8F;
    // @hack redundant: part 0's point worked out and dropped, and worked out
    // again below
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_pop(1);
    effect_outward_puffs_emit_rings(3, unit, 0);
    camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                        unit->position);
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector at;
    floats3_copy(&at.x, &matrix_current.m[12]);
    matrix_pop(1);
    PointLight light = {
        {2.0F, 3.0F, 4.0F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 2.0F, 0, 0};
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, effect->life);
}

void effect_defeat_spatter_start(Effect *effect, Unit *unit)
{
    EffectImpactStart start;
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    effect->vectors[2].x = 1.0F;
    effect->vectors[2].y = 1.0F;
    effect->vectors[2].z = 1.0F;
    effect->vectors[2].w = 0.8F;
    effect->defeat_words.next_pair_step = 0;
    effect->defeat_words.pair_interval = 5;
    Vector up = {0.0F, 1.0F, 0.0F};
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    floats3_copy(&start.position.x, &matrix_current.m[12]);
    matrix_pop(1);
    // @hack redundant: start's direction stored, which nothing reads
    start.direction.x = unit->velocity[0];
    start.direction.y = unit->velocity[1];
    start.direction.z = unit->velocity[2];
    effect_outward_puffs_emit_rings(3, unit, 0);
    effect_streaks_emit(effect->unit, EFFECT_STREAKS_RED_BURST, 1,
                        &start.position, &up);
    camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                        unit->position);
    // @hack redundant: start.position could replace this second calculation of
    // the part 0 point
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector at;
    floats3_copy(&at.x, &matrix_current.m[12]);
    matrix_pop(1);
    PointLight light = {
        {5.0F, 2.0F, 1.0F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 2.0F, 0, 0};
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, effect->life);
    effect_sound(EFFECT_DEFEAT, 0x94, &unit->positions[0], unit - units, 0);
}

void effect_defeat_growing_shapes_start(Effect *effect, Unit *unit)
{
    if (unit->kind == CHAR_YOKU) {
        effect->life = 460;
        effect->bound = 1;
        effect->model = unit->model;
        effect->animates = 0;
        camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                            unit->position);
        return;
    }
    if (unit->kind == CHAR_ARUB || unit->kind == CHAR_WHIP ||
        unit->kind == CHAR_DOKU || unit->kind == CHAR_DAINA ||
        unit->kind == CHAR_ARUMA ||
        (unit->kind == CHAR_MARUB && saved_game.tournament > 2)) {
        effect->bound = 1;
        effect->model = unit->second_model;
        effect->animates = 0;
        if (unit->kind != CHAR_WHIP) {
            camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                                unit->position);
        }
    } else {
        effect->life = 330;
        effect->bound = 1;
        effect->model = unit->second_model;
        effect->animates = 0;
        camera_rig_shake_at(camera_system.current, EFFECT_DEFEAT_SHAKE,
                            unit->position);
    }
}

void effect_kage_puffs_start(Effect *effect, Unit *unit)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    bool unfit = !unit || unit->family == UNIT_NO_FAMILY || !unit->model ||
                 (unit->kind != CHAR_KAGE && unit->kind != CHAR_KAGEX &&
                  unit->kind != CHAR_S_KAG && unit->kind != CHAR_ARIO);
    if (unfit) {
        effect_release(effect);
    } else {
        effect->bound = 1;
        effect->model = unit->model;
        effect->animates = 0;
        effect->life = -1;
        effect->kage_puffs.scale = 0.0F;
        effect->kage_puffs.turn = (random_fraction() - 0.5F) * TURN_RADIANS;
        effect->kage_puffs.turn_step =
            (random_fraction() - 0.5F) * (TURN_RADIANS / 120);
        effect->kage_puffs.alpha = 0.0F;
    }
}

#define EFFECT_80_LIFE 25 // where the caller gives none

// non-null params overrides the variant even when zero, which releases the
// effect. only the whirl and puffs always keep the supplied life. flakes keep
// it on CHAR_DINO
void effect_80_start(Effect *effect, Unit *unit,
                     const EffectVariantOverride *params)
{
    // @hack redundant: the test of unit, which effect_start never hands null
    if (unit && unit->family == UNIT_CHARACTER && unit->kind < UNIT_KIND_END) {
        if (!unit->second_model && unit->kind != CHAR_DRAGN) {
            effect_release_held(effect, unit);
            return;
        }
        unsigned short variant = effect_80_variant_find(unit->kind)->variant;
        if (variant) {
            if (params) {
                effect->variant = params->variant;
                if (params->life > 0) {
                    effect->life = params->life;
                } else {
                    effect->life = EFFECT_80_LIFE;
                }
            } else {
                effect->variant = variant;
                effect->life = EFFECT_80_LIFE;
            }
            // @hack redundant: animates, which each variant's start clears
            effect->animates = 0;
            // @hack spelling: the EFFECT_80_RIPPLE case comes before
            // EFFECT_80_PILLAR. swapping them puts the cases in order
            switch (effect->variant) {
            case EFFECT_80_WHIRL:
                effect_80_whirl_start(effect, unit);
                return;
            case EFFECT_80_FLAKES:
                // @hack redundant: the family, which the first test settles
                if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_DINO) {
                    effect->life = 45;
                }
                effect_flakes_start(effect, unit);
                return;
            case EFFECT_80_RIPPLE:
                effect_80_ripple_start(effect, unit);
                return;
            case EFFECT_80_PILLAR: {
                unsigned short kind_variant = EFFECT_MARUB_PILLAR;
                effect->kind = EFFECT_MARUB;
                effect_marub_start(effect, unit, &kind_variant);
                return;
            }
            case EFFECT_80_PUFFS:
                effect_defeat_puffs_start(effect, unit);
                return;
            case EFFECT_80_DRAGN: {
                int kind_variant = EFFECT_DRAGN_PLUME;
                effect->kind = EFFECT_DRAGN;
                effect_dragn_start(effect, &kind_variant);
                return;
            }
            }
        }
    }
    effect_release(effect);
}

void effect_80_whirl_start(Effect *effect, Unit *unit)
{
    if (!unit->second_model) {
        effect_release(effect);
        unit_held_effect_done[unit - units] = HELD_EFFECT_DONE;
        return;
    }
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    effect->kind_80_whirl.upright_copy.x = 0.0F;
    effect->kind_80_whirl.upright_copy.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.upright_copy.z = 0.0F;
    effect->kind_80_whirl.upright_copy.w = 1.0F;
    effect->kind_80_whirl.opposite_upright_copy.x = 0.0F;
    effect->kind_80_whirl.opposite_upright_copy.y =
        effect->kind_80_whirl.upright_copy.y + TURN_DEGREES / 2;
    effect->kind_80_whirl.opposite_upright_copy.z = 0.0F;
    effect->kind_80_whirl.opposite_upright_copy.w = 1.0F;
    // @hack spelling: the code clears the alpha of each copy right after its
    // turns and size. all six clears could follow the last copy
    effect->kind_80_whirl.slow_copy.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy.w = random_fraction() * 0.2F + 0.52F;
    effect->kind_80_whirl.slow_copy_alpha = 0.0F;
    effect->kind_80_whirl.slow_copy_back.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy_back.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy_back.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.slow_copy_back.w = random_fraction() * 0.2F + 0.52F;
    effect->kind_80_whirl.slow_copy_back_alpha = 0.0F;
    effect->kind_80_whirl.middle_copy.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy.w =
        random_fraction() * 0.16000001F + 0.4F;
    effect->kind_80_whirl.middle_copy_alpha = 0.0F;
    effect->kind_80_whirl.middle_copy_back.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy_back.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy_back.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.middle_copy_back.w =
        random_fraction() * 0.16000001F + 0.4F;
    effect->kind_80_whirl.middle_copy_back_alpha = 0.0F;
    effect->kind_80_whirl.fast_copy.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy.w =
        random_fraction() * 0.16000001F + 0.48000002F;
    effect->kind_80_whirl.fast_copy_alpha = 0.0F;
    effect->kind_80_whirl.fast_copy_back.x = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy_back.y = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy_back.z = random_fraction() * TURN_DEGREES;
    effect->kind_80_whirl.fast_copy_back.w =
        random_fraction() * 0.16000001F + 0.48000002F;
    effect->kind_80_whirl.fast_copy_back_alpha = 0.0F;
    effect->kind_80_whirl.mesh_1_late_turn = 0.0F;
    effect->kind_80_whirl.mesh_1_late_size = 0.8F;
    matrix_stack_push();
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector at;
    floats3_copy(&at.x, &matrix_current.m[12]);
    matrix_pop(1);
    // @hack redundant: the light's colour copied from effect_light_colors, and
    // replaced at once
    PointLight light;
    light.color_vector = effect_light_colors[1];
    light.color[0] = 4.0F;
    light.color[1] = 4.0F;
    light.color[2] = 5.0F;
    light.position[0] = at.x;
    light.position[1] = at.y;
    light.position[2] = at.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 0;
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, EFFECT_80_WHIRL_LIGHT_STEPS);
    Vector sphere;
    vector_copy3(&sphere, &unit->positions[0]);
    sphere.w = 0.5F;
    sphere.y += 1.0F;
    // play the sound only if a sphere above the unit is visible and
    // unobstructed
    //
    // @hack spelling: compare the result to true and copy both segment
    // endpoints
    if (camera_sphere_visible(&sphere) == true) {
        Vector from;
        vector_copy3(&from, &camera.position);
        Vector to;
        vector_copy3(&to, &sphere);
        if (!probe_segment(0, &from.x, &to.x, 0, 0, 0, 0)) {
            effect_sound(0x80, 0x70, &unit->positions[0], unit - units, 0);
        }
    }
}

// a kind effect_80_variants lacks takes the scale of the table's end entry
void effect_flakes_start(Effect *effect, Unit *unit)
{
    UnitKindVariantScale *found = effect_80_variant_find(unit->kind);
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->animates = 0;
    effect->defeat.flake_scale = found->scale;
    Vector sphere;
    vector_copy3(&sphere, &unit->positions[0]);
    sphere.w = 0.5F;
    sphere.y += 1.0F;
    // @hack spelling: the test compared with true and both ends copied, as in
    // effect_80_whirl_start
    if (camera_sphere_visible(&sphere) == true) {
        Vector from;
        vector_copy3(&from, &camera.position);
        Vector to;
        vector_copy3(&to, &sphere);
        if (!probe_segment(0, &from.x, &to.x, 0, 0, 0, 0)) {
            effect_sound(0x80, 0x62, &unit->positions[0], unit - units, 0);
        }
    }
}

// offset the light 0.5 from the effect along the normal of the last supporting
// surface
void effect_80_ripple_start(Effect *effect, Unit *unit)
{
    // @hack redundant: position and unit set as effect_start left them
    floats3_copy(&effect->position.x, effect->unit->position);
    effect->bound = 1;
    effect->model = unit->second_model;
    effect->unit = unit;
    effect->animates = 0;
    effect->life = 60;
    // each of these sets a scale and the alpha that follows it
    floats4_set(effect->kind_80_ripple.meshes_2_5_scale, 0.35F, 1.0F, 0.35F,
                1.0F);
    floats4_set(effect->kind_80_ripple.meshes_1_4_8_9_scale, 0.35F, 0.35F,
                0.35F, 1.0F);
    floats4_set(effect->kind_80_ripple.meshes_0_3_scale, 0.35F, 0.2F, 0.35F,
                1.0F);
    for (int i = 3; i < 6; i++) { // the three copies of mesh 6
        vector_set(&effect->vectors[i], 0.2F, 0.2F, 0.2F, 1.0F);
    }
    effect->kind_80_ripple_words.first_growth_end_age = 6;
    effect->kind_80_ripple_words.later_growth_steps = 6;
    effect->kind_80_ripple_words.first_copy_after_age = 5;
    effect->kind_80_ripple_words.second_copy_after_age = 8;
    effect->kind_80_ripple_words.third_copy_after_age = 10;
    effect->kind_80_ripple_words.ripple_mesh = EFFECT_80_RIPPLE_FIRST_MESH;
    // @hack redundant: has_ripple_textures, which nothing reads
    effect->kind_80_ripple_words.has_ripple_textures = 1;
    unit_ground_normals_get(0, &effect->kind_80_ripple.rest_normal.x,
                            unit - units);
    for (int i = 0; i < RIPPLE_TEXTURES; i++) {
        Mesh *mesh = model_mesh(effect->model, EFFECT_80_RIPPLE_FIRST_MESH + i);
        TextureStage *stage = material_stage_inline(mesh->parts[0].material, 0);
        D3DTexture *texture = ripple_textures[i];
        stage->texture = texture;
        if (!texture) {
            effect->kind_80_ripple_words.has_ripple_textures = 0;
            break;
        }
    }
    Vector at;
    vector_copy3(&at, &effect->position);
    Vector along;
    vector_set_length(&along, &effect->kind_80_ripple.rest_normal, 0.5F);
    vector_add(&at, &along, &at);
    vector_set(&effect->color, 2.0F, 2.0F, 1.0F, 1.0F);
    PointLight light = {
        {1.0F, 1.0F, 1.5F}, {at.x, at.y, at.z}, {0.0F, 0.3F, 0.1F}, 2.0F, 1, 1};
    effect->size = 2.0F;
    effect->light = effect_light_take(&light, effect->life);
    vector_copy3(&along, &unit->positions[0]);
    along.w = 0.5F;
    along.y += 1.0F;
    // @hack spelling: the test compared with true and both ends copied, as in
    // effect_80_whirl_start
    if (camera_sphere_visible(&along) == true) {
        Vector from;
        vector_copy3(&from, &camera.position);
        Vector to;
        vector_copy3(&to, &along);
        if (!probe_segment(0, &from.x, &to.x, 0, 0, 0, 0)) {
            effect_sound(0x80, 0x70, &unit->positions[0], unit - units, 0);
        }
    }
}
