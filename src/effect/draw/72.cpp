// the draw of EFFECT_SOHEI_SCATTER

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

#define EFFECT_SOHEI_SCATTER_PART 15

// the position is in the space of the unit's part EFFECT_SOHEI_SCATTER_PART
void effect_sohei_scatter_draw(Effect *effect)
{
    float alpha = effect->unit->alpha * effect->fade;
    matrix_load(&camera_matrices.rotation);
    matrix_scale_by(&effect->sohei_scatter.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_SOHEI_SCATTER_PART]);
    matrix_translate_xyz_z_first(effect->position.x, effect->position.y,
                                 effect->position.z);
    floats3_copy(&matrix.m[12], &matrix_current.m[12]);
    mesh_queue(effect->model, 0, effect->frame, &matrix, alpha,
               DRAW_GROUP_FRAME);
}
