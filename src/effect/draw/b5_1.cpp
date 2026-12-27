// the draw of EFFECT_BOKU_LOW_HEALTH on an ITEM_BOKUX or ITEM_E_BOKUX

#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "screen/spin.h"
#include "unit/unit.h"

void effect_boku_low_health_draw(Effect *effect)
{
    float alpha = effect->unit->alpha;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, 0, 0x21, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, 0, 0x22, &matrix, alpha, DRAW_GROUP_FRAME);
    // no screen spin runs, so the meshes go into screen buffer 1 too
    if (screen_spin_ticks < 0) {
        mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_BUFFER);
        mesh_queue(effect->model, 0, 0x21, &matrix, alpha, DRAW_GROUP_BUFFER);
        mesh_queue(effect->model, 0, 0x22, &matrix, alpha, DRAW_GROUP_BUFFER);
    }
}
