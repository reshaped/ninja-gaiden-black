// the draws of EFFECT_MARUB_FLASH and EFFECT_MARUB_SHRINKING_BURST

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

// mesh 0x65 turns with the unit, and two copies of 0x5e face the camera
void effect_marub_flash_draw(Effect *effect)
{
    __declspec(align(16)) Matrix matrix;
    if (effect->nodes[0]) {
        if (effect->nodes[0]->animations && !world_paused) {
            texture_animations_tick(effect->nodes[0]->animations);
        }
        texture_animations_queue(&effect->nodes[0]->states,
                                 effect->nodes[0]->animations);
        matrix_load_at(&effect->unit->matrices[0],
                       &effect->marub_flash.burst_point.x);
        matrix_rotate_x_radians(TURN_RADIANS * 3 / 8);
        matrix_scale_by(&effect->marub_flash.widening_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, effect->nodes[0]->states, 0x65, &matrix,
                   effect->marub_flash.widening_scale.w, DRAW_GROUP_FRAME);
    }
    matrix_load(&matrix_base);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->marub_flash.near_point.x);
    matrix_scale_by(&effect->marub_flash.facing_copy_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x5e, &matrix,
               effect->marub_flash.facing_copy_scale.w, DRAW_GROUP_FRAME);
    matrix_load(&matrix_base);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->marub_flash.near_point.x);
    const float *scale = &effect->marub_flash.widening_facing_copy_scale.x;
    matrix_scale_by(scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x5e, &matrix,
               effect->marub_flash.widening_facing_copy_scale.w,
               DRAW_GROUP_FRAME);
}

// mesh 0x67, turned with the unit
void effect_marub_shrinking_burst_draw(Effect *effect)
{
    matrix_load_at(&effect->unit->matrices[0],
                   &effect->marub_shrinking_burst.burst_point.x);
    matrix_scale_by(&effect->marub_shrinking_burst.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x67, &matrix,
               effect->marub_shrinking_burst.mesh_scale.w, DRAW_GROUP_FRAME);
}
