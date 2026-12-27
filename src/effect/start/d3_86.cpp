// the starts of EFFECT_MSQUARE and EFFECT_WARP. each adds the nodes its draw
// uses, in the order the draw reads them

#include "effect/effect.h"
#include "effect/start.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "scene/scene.h"
#include "unit/unit.h"

void effect_msquare_full_start(Effect *effect, Unit *unit);
void effect_msquare_rising_start(Effect *effect, Unit *unit);

void effect_msquare_start(Effect *effect, Unit *unit,
                          const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit || unit->family == UNIT_NO_FAMILY || !unit->model) {
        effect_release(effect);
        return;
    }
    effect->msquare_words.state = state;
    effect->animates = 0;
    switch (state) {
    case EFFECT_MSQUARE_FULL:
    case EFFECT_MSQUARE_FULL_ALT:
    case EFFECT_MSQUARE_HALF_MOVE_2:
    case EFFECT_MSQUARE_HALF_MOVE_3:
    case EFFECT_MSQUARE_HALF_MOVE_4:
    case EFFECT_MSQUARE_WIDE_MOVE_5:
    case EFFECT_MSQUARE_HALF_MOVE_6:
    case EFFECT_MSQUARE_WIDE_MOVE_7:
        effect_msquare_full_start(effect, unit);
        break;
    case EFFECT_MSQUARE_RISING:
        effect_msquare_rising_start(effect, unit);
        break;
    case EFFECT_MSQUARE_STRETCHED:
        effect_msquare_full_start(effect, unit);
        effect->life *= 8;
        effect->msquare_words.rise_end_age *= 2;
        effect->msquare_words.hold_steps *= 8;
        // @hack redundant: fall_steps, which the update never reads
        effect->msquare_words.fall_steps *= 2;
        break;
    default:
        effect_release(effect);
        break;
    }
}

// in this scene all but EFFECT_MSQUARE_RISING stand lower and live longer
#define EFFECT_MSQUARE_LOW_SCENE 0x4d

void effect_msquare_full_start(Effect *effect, Unit *unit)
{
    short meshes[7] = {0, 1, 2, 8, 9, 6, 7};
    Vector offset;
    if (scene_is_playing() && scene_current == EFFECT_MSQUARE_LOW_SCENE) {
        vector_scale(&offset, &axis_y, 0.1F);
        floats3_add(&effect->position.x, unit->position, &offset.x);
        effect->life = 310;
        effect->msquare_words.rise_end_age = 110;
    } else {
        vector_scale(&offset, &axis_y, 0.3F);
        floats3_add(&effect->position.x, unit->position, &offset.x);
        effect->life = 220;
        effect->msquare_words.rise_end_age = 20;
    }
    effect->msquare_words.hold_steps = 140;
    // @hack redundant: fall_steps, which the update never reads
    effect->msquare_words.fall_steps = 60;
    // no turn and alphas of 1, and then no height and alphas of 0
    floats4_set(&effect->msquare.first_turn, 0.0F, 0.0F, 1.0F, 1.0F);
    floats4_set(&effect->msquare.first_height, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->msquare.facing_alpha = 0.0F;
    for (unsigned int i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
}

void effect_msquare_rising_start(Effect *effect, Unit *unit)
{
    short meshes[9] = {0, 1, 0xe, 0xf, 0x10, 0x12, 0x13, 0xc, 0xd};
    effect->life = 170;
    Vector offset;
    vector_scale(&offset, &axis_y, 0.3F);
    floats3_add(&effect->position.x, unit->position, &offset.x);
    floats4_set(&effect->msquare.first_turn, 0.0F, 0.0F, 1.0F, 1.0F);
    floats4_set(&effect->msquare.first_height, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->msquare.facing_alpha = 0.0F;
    effect->msquare.fixed_height_alpha = 0.0F;
    for (unsigned int i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
}

void effect_warp_start(Effect *effect, const short *variant)
{
    if (!variant) {
        effect->variant = EFFECT_WARP_OPENING;
    } else {
        effect->variant = *variant;
    }
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->warp.mesh_5_scale, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&effect->warp.mesh_0_culling_scale, 1.0F, 1.0F, 1.0F, 0.0F);
    vector_set(&effect->warp.mesh_1_scale, 1.0F, 1.0F, 1.0F, 0.0F);
    vector_set(&effect->warp.meshes_2_3_scale, 1.0F, 1.0F, 1.0F, 0.0F);
    vector_set(&effect->warp.mesh_4_scale, 1.0F, 1.0F, 1.0F, 0.0F);
    effect->warp.mesh_6_fast_copy.x = 1.0F;
    effect->warp.mesh_6_fast_copy.y = 1.0F;
    effect->warp.mesh_6_fast_copy.z = (random_fraction() + 1.0F) * 4.0F;
    effect->warp.mesh_6_fast_copy.w = 0.0F;
    effect->warp.mesh_7_fast_copy.x = 1.0F;
    effect->warp.mesh_7_fast_copy.y = 1.0F;
    effect->warp.mesh_7_fast_copy.z = (random_fraction() + 1.0F) * 4.0F;
    effect->warp.mesh_7_fast_copy.w = 0.0F;
    effect->warp.mesh_6_slow_copy.x = 1.0F;
    effect->warp.mesh_6_slow_copy.y = 1.0F;
    effect->warp.mesh_6_slow_copy.z = 4.0F - random_fraction() * 4.0F;
    effect->warp.mesh_6_slow_copy.w = 0.0F;
    effect->warp.mesh_7_slow_copy.x = 1.0F;
    effect->warp.mesh_7_slow_copy.y = 1.0F;
    effect->warp.mesh_7_slow_copy.z = 4.0F - random_fraction() * 4.0F;
    effect->warp.mesh_7_slow_copy.w = 0.0F;
    // @hack redundant: surge_steps cleared, as effect_reset left it
    if (effect->variant == EFFECT_WARP_OPENING ||
        effect->variant == EFFECT_WARP_OPEN) {
        effect->warp_words.surge_steps = 0;
    }
    // meshes 6 and 7 twice, for the fast copies and then the slow
    short meshes[12] = {0, 1, 2, 3, 4, 5, 6, 7, 6, 7, 8, 9};
    for (unsigned int i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++) {
        effect->nodes[i] =
            node_add(effect->model->file, &effect->model->nodes, meshes[i]);
    }
}
