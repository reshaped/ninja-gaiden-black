// gunfire effects and kind 0x5d. EFFECT_GUNSHOT, EFFECT_GUN_BLAST and
// EFFECT_BLAST_SCATTER require an item whose carrier, or else owner, is a
// CHAR_ARMY or a CHAR_M_ARM

#include <stdlib.h>
#include "effect/effect.h"
#include "effect/start.h"
#include "item/unit.h"
#include "lighting/effect_light.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// where kind 0x5d stands in its unit's space
Vector effect_5d_offset = {
#include "effect/start/5d_to_ab/effect_5d_offset.inc"
};

Vector unread_423950 = {
#include "effect/start/5d_to_ab/unread_423950.inc"
};

// the low 16 bits of frame_count when EFFECT_GUNSHOT last started
unsigned short effect_gunshot_started_at = 0;

static inline bool unit_is_army(const Unit *unit)
{
    return unit->family == UNIT_CHARACTER &&
           (unit->kind == CHAR_ARMY || unit->kind == CHAR_M_ARM);
}

// here and in the next two starts, light arrives with attenuation and priority
// already set. the start sets the other fields
void effect_5d_start(Effect *effect, Unit *unit, PointLight *light)
{
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    matrix.m[12] = unit->position[0];
    matrix.m[13] = unit->position[1];
    matrix.m[14] = unit->position[2];
    matrix_transform_point(&matrix, &effect->position.x, &effect_5d_offset.x);
    for (int i = 0; i < 4; i++) {
        vector_copy(&effect->kind_5d.space_rows[i], (Vector *)&matrix.m[i * 4]);
    }
    light->color_vector = effect_light_colors[2];
    light->position[0] = effect->position.x;
    light->position[1] = effect->position.y;
    light->position[2] = effect->position.z;
    light->range = 4.0F;
    light->group = 0;
    point_set(&effect->color, light->color[0], light->color[1],
              light->color[2]);
    effect->size = light->range;
    effect->light = effect_light_take(light, effect->life);
}

void effect_gunshot_start(Effect *effect, Unit *unit, PointLight *light)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    // @bug arithmetic: effect_gunshot_started_at keeps frame_count's low 16
    // bits, and the test compares them with all of frame_count. from frame
    // 0x10000 on the test never holds, and EFFECT_GUNSHOT starts any number of
    // times a frame
    if (!carrier || !unit_is_army(carrier) ||
        effect_gunshot_started_at == system_state.frame_count) {
        effect_release(effect);
        return;
    }
    effect_gunshot_started_at = system_state.frame_count;
    effect->model = carrier->model;
    effect->animates = 0;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    matrix.m[12] = unit->position[0];
    matrix.m[13] = unit->position[1];
    matrix.m[14] = unit->position[2];
    matrix_transform_point(&matrix, &effect->position.x,
                           &effect_muzzle_point.x);
    effect->gunshot_words.flash_mesh = rand() % 7 + 0x32;
    effect->gunshot.growing_turn = random_fraction() * TURN_RADIANS;
    effect->gunshot.shrinking_turn = random_fraction() * TURN_RADIANS;
    effect->gunshot.steady_turn = random_fraction() * TURN_RADIANS;
    light->color_vector = effect_light_colors[2];
    light->position[0] = effect->position.x;
    light->position[1] = effect->position.y;
    light->position[2] = effect->position.z;
    light->range = 4.0F;
    light->group = 0;
    point_set(&effect->color, light->color[0], light->color[1],
              light->color[2]);
    effect->size = light->range;
    effect->light = effect_light_take(light, effect->life);
}

void effect_gun_blast_start(Effect *effect, Unit *unit, PointLight *light)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    // @hack link: the army test is written out and the effect filled inside the
    // if, though unit_is_army and an early return could replace them. each
    // choice holds the effect_start copy of point_transform in place
    if (carrier && carrier->family == UNIT_CHARACTER &&
        (carrier->kind == CHAR_ARMY || carrier->kind == CHAR_M_ARM)) {
        effect->model = carrier->model;
        effect->at_end = EFFECT_HOLD_AT_END;
        vector_copy3(&effect->gun_blast.muzzle_offset, &effect_muzzle_point);
        __declspec(align(16)) Matrix matrix;
        matrix_copy_inline(&matrix, &unit->matrices[0]);
        matrix.m[12] = unit->position[0];
        matrix.m[13] = unit->position[1];
        matrix.m[14] = unit->position[2];
        point_transform(&effect->position.x, &effect->gun_blast.muzzle_offset.x,
                        &matrix);
        point_transform(&effect->gun_blast.aim.x, &axis_x.x,
                        &unit->matrices[0]);
        vector_set_length(&effect->gun_blast.aim, &effect->gun_blast.aim,
                          -1.0F);
        for (int i = 0; i < 4; i++) {
            vector_copy(&effect->gun_blast.space_rows[i],
                        (Vector *)&matrix.m[i * 4]);
        }
        float *turns = &effect->gun_blast.copy_turns[0];
        for (int i = 0; i < EFFECT_GUN_BLAST_COPIES; i++) {
            turns[0] = random_around(TURN_RADIANS / 4, TURN_RADIANS / 8);
            turns[1] = (random_fraction() - 0.5F) * (TURN_RADIANS / 8);
            turns += 2;
        }
        light->color_vector = effect_light_colors[2];
        light->position[0] = effect->position.x;
        light->position[1] = effect->position.y;
        light->position[2] = effect->position.z;
        light->range = 4.0F;
        light->group = 0;
        point_set(&effect->color, light->color[0], light->color[1],
                  light->color[2]);
        effect->size = light->range;
        effect->light = effect_light_take(light, 28);
    } else {
        effect_release(effect);
    }
}

void effect_blast_scatter_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    if (!carrier || !unit_is_army(carrier)) {
        effect_release(effect);
        return;
    }
    effect->at_end = EFFECT_HOLD_AT_END;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &unit->matrices[0]);
    matrix.m[12] = unit->position[0];
    matrix.m[13] = unit->position[1];
    matrix.m[14] = unit->position[2];
    matrix_transform_point(&matrix, &effect->position.x,
                           &effect_muzzle_point.x);
    Vector back;
    matrix_transform_point(&unit->matrices[0], &back.x, &axis_x.x);
    vector_set_length(&back, &back, -0.5F);
    for (int i = 0; i < EFFECT_BLAST_SCATTER_POINTS; i++) {
        float *turn = &effect->blast_scatter.point_turns[i];
        Vector *point = &effect->blast_scatter.points[i];
        Vector from;
        vector_copy3(&from, &effect->position);
        from.x += (random_fraction() - 0.5F) * 0.6F;
        from.y += (random_fraction() - 0.5F) * 0.6F;
        from.z += (random_fraction() - 0.5F) * 0.6F;
        Vector offset;
        vector_random_cone(&offset, &back, 0.5F, TURN_RADIANS / 8);
        // @hack redundant: the point goes into sum and then gets copied.
        // vector_add can write to point directly
        Vector sum;
        vector_add(&sum, &offset, &from);
        vector_copy3(point, &sum);
        float size = random_fraction() * 0.6F + 1.2F;
        // @bug logic: effect_gun_blast_draw reads gun_blast.copy_turns where
        // blast_scatter stores sizes 1 through 3. sizes drive the rotation. the
        // draw ignores point_turns, the points and size 0
        Vector *point_size = &effect->blast_scatter.point_sizes[i];
        point_size->x = size;
        point_size->y = size;
        point_size->z = 1.0F;
        *turn = (random_fraction() - 0.5F) * (TURN_RADIANS / 8);
    }
}

void effect_army_gun_burst_start(Effect *effect, Unit *unit)
{
    Unit *gun = 0;
    effect->other = unit;
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_S_ARM) {
        effect_release(effect);
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_SAMY_GUN &&
            item_unit_carrier_or_owner(&units[i]) == unit) {
            gun = &units[i];
            break;
        }
    }
    effect->unit = gun;
    // @bug memory: where no ITEM_SAMY_GUN has unit as its carrier or owner,
    // gun stays null and its model is read through it
    effect->model = gun->model;
    effect->life = 28;
    effect->at_end = EFFECT_HOLD_AT_END;
    vector_set_xyz(&effect->army_gun_burst.muzzle_offset,
                   EFFECT_ARMY_GUN_POINT_X, EFFECT_ARMY_GUN_POINT_Y,
                   EFFECT_ARMY_GUN_POINT_Z);
    matrix_load_at(&gun->matrices[0], gun->position);
    matrix_product(&matrix_current, &gun->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_transform_point(&matrix_current, &effect->position.x,
                           &effect->army_gun_burst.muzzle_offset.x);
    matrix_transform_point(&matrix_current, &effect->army_gun_burst.unk_0[4].x,
                           &axis_y.x);
    vector_set_length(&effect->army_gun_burst.unk_0[4],
                      &effect->army_gun_burst.unk_0[4], -1.0F);
    Vector spots[4];
    for (int i = 0; i < 4; i++) {
        // @bug uninitialized: spots copies stale stack data into unk_0.
        // EFFECT_ARMY_GUN_BURST never reads it
        vector_copy(&effect->army_gun_burst.unk_0[i], &spots[i]);
    }
    float *turns = &effect->army_gun_burst.copy_turns[0];
    for (int i = 0; i < EFFECT_GUN_BLAST_COPIES; i++) {
        turns[0] = random_around(TURN_RADIANS / 4, TURN_RADIANS / 8);
        turns[1] = (random_fraction() - 0.5F) * (TURN_RADIANS / 8);
        turns += 2;
    }
    effect_blast_sparks_emit_from_effect(effect);
}

void effect_army_gun_smoke_start(Effect *effect, Unit *unit)
{
    Unit *gun = 0;
    effect->other = unit;
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_S_ARM) {
        effect_release(effect);
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_SAMY_GUN &&
            item_unit_carrier_or_owner(&units[i]) == unit) {
            gun = &units[i];
            break;
        }
    }
    effect->unit = gun;
    // @bug memory: where no ITEM_SAMY_GUN has unit as its carrier or owner,
    // gun stays null and its model is read through it
    effect->model = gun->model;
    effect->life = 34;
    effect->at_end = EFFECT_HOLD_AT_END;
    vector_set_xyz(&effect->army_gun_puffs.muzzle_offset,
                   EFFECT_ARMY_GUN_POINT_X, EFFECT_ARMY_GUN_POINT_Y,
                   EFFECT_ARMY_GUN_POINT_Z);
    matrix_load_at(&gun->matrices[0], gun->position);
    matrix_product(&matrix_current, &gun->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_transform_point(&matrix_current, &effect->position.x,
                           &effect->army_gun_puffs.muzzle_offset.x);
    Vector back;
    matrix_transform_point(&gun->matrices[0], &back.x, &axis_x.x);
    vector_set_length(&back, &back, -0.5F);
    for (int i = 0; i < EFFECT_ARMY_GUN_SMOKE_PUFFS; i++) {
        float *turn = &effect->army_gun_puffs.puff_turns[i];
        Vector *point = &effect->army_gun_puffs.puff_points[i];
        Vector from;
        vector_copy3(&from, &effect->position);
        from.x += (random_fraction() - 0.5F) * 0.6F;
        from.y += (random_fraction() - 0.5F) * 0.6F;
        from.z += (random_fraction() - 0.5F) * 0.6F;
        Vector offset;
        vector_random_cone(&offset, &back, 0.5F, TURN_RADIANS / 8);
        // @hack redundant: the point goes into sum and then gets copied.
        // vector_add can write to point directly
        Vector sum;
        vector_add(&sum, &offset, &from);
        vector_copy3(point, &sum);
        float size = random_fraction() * 0.6F + 1.2F;
        Vector *puff_size = &effect->army_gun_puffs.puff_sizes[i];
        puff_size->x = size;
        puff_size->y = size;
        puff_size->z = 1.0F;
        *turn = (random_fraction() - 0.5F) * (TURN_RADIANS / 8);
        effect->army_gun_puffs_words.puff_meshes[i] = 5;
    }
}
