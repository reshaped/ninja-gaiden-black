// the draws of EFFECT_GROUND_IMPACT and EFFECT_WEAPON_FLASH

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

void effect_ground_impact_rise_draw(Effect *effect);

void effect_ground_impact_draw(Effect *effect)
{
    // @hack redundant: volumes_kind_at, whose answer nothing reads
    volumes_kind_at(&effect->position.x, 0, 0, 0, 0);
    if (effect->ground_impact_words.variant == EFFECT_GROUND_IMPACT_RISE) {
        effect_ground_impact_rise_draw(effect);
    }
}

void effect_ground_impact_rise_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    // @bug logic: only the last step of each frame draws. skip both age 0 and
    // age 1 and effect_burst_point keeps its old value. EFFECT_BURST_FLARE then
    // aims at the previous burst
    if (effect->age <= 1) {
        effect_burst_point.x = effect->position.x;
        effect_burst_point.y = effect->position.y;
        effect_burst_point.z = effect->position.z;
    }
    // @hack redundant: away, which nothing reads
    Vector away;
    away.x = camera.position.x - camera.target.x;
    away.y = camera.position.y - camera.target.y;
    away.z = camera.position.z - camera.target.z;
    vector_set_length(&away, &away, 0.1F);
    matrix_load_at(&camera_matrices.rotation,
                   &effect->ground_impact.mesh_point.x);
    matrix_scale_by(&effect->ground_impact.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, 1.0F, DRAW_GROUP_FRAME);
}

// the steps through which meshes 0xb7 and 0xba hold their alpha
#define EFFECT_WEAPON_FLASH_FAINT_STEPS 5
// the steps through which meshes 0xbb and 0xb8 are opaque
#define EFFECT_WEAPON_FLASH_OPAQUE_STEPS 3

// meshes 0xb7, 0xba, 0xbb and 0xb8 at the effect's point, turned as the camera
// is, growing over the life
void effect_weapon_flash_draw(Effect *effect)
{
    switch (effect->weapon_flash_words.state) {
    case EFFECT_WEAPON_FLASH_GROW: {
        float size = effect->age * (1.0F / effect->life) * 0.7F + 0.5F;
        float alpha;
        if (effect->age > EFFECT_WEAPON_FLASH_FAINT_STEPS) {
            alpha = 0.35F -
                    (effect->age - EFFECT_WEAPON_FLASH_FAINT_STEPS) * 0.0875F;
        } else {
            alpha = 0.35F;
        }
        float scale[4] = {size, size, 1.0F, 1.0F};
        matrix_load_base();
        matrix_multiply(&camera_matrices.rotation);
        matrix_move(&effect->position.x);
        matrix_scale_by(scale);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0xb7, &matrix, alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0xba, &matrix, alpha, DRAW_GROUP_FRAME);
        if (effect->age > EFFECT_WEAPON_FLASH_OPAQUE_STEPS) {
            alpha =
                1.0F - (effect->age - EFFECT_WEAPON_FLASH_OPAQUE_STEPS) * 0.25F;
            // @hack redundant: the clamp at 1, which the alpha never passes
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        } else {
            alpha = 1.0F;
        }
        mesh_queue(effect->model, 0, 0xbb, &matrix, alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0xb8, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    }
    }
}
