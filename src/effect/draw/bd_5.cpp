// the draw of EFFECT_SUMAU_PULSE

#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// nodes are effect_sumau_pulse_start's, of meshes 0x61 and 0x62
void effect_sumau_pulse_draw(Effect *effect)
{
    ModelNode **nodes = &effect->nodes[0];
    ModelNode **at = nodes;
    int i = 0;
    do {
        ModelNode *node = *at;
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
        i++, at++;
    } while (i < 2);
    Unit *unit = effect->unit;
    Vector position;
    vector_copy3(&position, &unit->positions[0]);
    position.y += 0.3F;
    matrix_load_at(&unit->matrices[0], &position.x);
    matrix_scale_by(&effect->sumau_pulse.mesh_scales[0].x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @bug memory: where no node was free for effect_sumau_pulse_start, a node
    // is null. the queue here or below reads its states through it. the loop
    // above tests each node
    mesh_queue(effect->model, nodes[0]->states, 0x61, &matrix,
               effect->sumau_pulse.mesh_scales[0].w, DRAW_GROUP_FRAME);
    // @hack redundant: unit is unchanged
    unit = effect->unit;
    vector_copy3(&position, &unit->positions[0]);
    position.y += 0.2F;
    matrix_load_at(&unit->matrices[0], &position.x);
    matrix_scale_by(&effect->sumau_pulse.mesh_scales[1].x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[1]->states, 0x62, &matrix,
               effect->sumau_pulse.mesh_scales[1].w, DRAW_GROUP_FRAME);
}
