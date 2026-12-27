// the draw of EFFECT_MARUB_BEAM_Y and EFFECT_MARUB_BEAM_X

#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// the beam from its first end, and two copies of mesh 0x5a at each end. the
// model needs nodes for mesh 0x64 and for the two meshes the start picked from
// 0x5f to 0x63
void effect_marub_beam_draw(Effect *effect)
{
    short meshes[6] = {0x5f, 0x60, 0x61, 0x62, 0x63, 0x64};
    ModelNode *nodes[6];
    for (int i = 0; i < 6; i++) {
        nodes[i] = model_node_find(effect->model, meshes[i]);
    }
    matrix_load_at(&effect->unit->matrices[0], &effect->marub_beam.ends[0].x);
    if (effect->variant == EFFECT_MARUB_BEAM_X) {
        matrix_rotate_z_radians(QUARTER_TURN_RADIANS);
    }
    matrix_rotate_y_radians(effect->marub_beam.beam_turn);
    matrix_scale_by(&effect->marub_beam.beam_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[effect->frame]->states,
               meshes[effect->frame], &matrix, 1.0F, DRAW_GROUP_FRAME);
    // @bug logic: second_frame selects the node states but frame still selects
    // the mesh. the first mesh draws twice and the second never appears
    mesh_queue(effect->model, nodes[effect->second_frame]->states,
               meshes[effect->frame], &matrix, 1.0F, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, nodes[5]->states, meshes[5], &matrix, 1.0F,
               DRAW_GROUP_FRAME);
    for (int i = 0; i < 2; i++) {
        Vector *point = &effect->marub_beam.ends[i];
        for (int copy = 0; copy < 2; copy++) {
            matrix_load_base();
            matrix_move(&point->x);
            matrix_rotate_z_radians(effect->marub_beam.end_copy_turns[copy]);
            matrix_rotate_y_radians(effect->marub_beam.end_copy_turns[copy]);
            matrix_rotate_x_radians(effect->marub_beam.end_copy_turns[copy]);
            matrix_scale(2.0F, 2.0F, 2.0F);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x5a, &matrix, 1.0F, DRAW_GROUP_FRAME);
        }
    }
}
