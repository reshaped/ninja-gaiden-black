// the draw of EFFECT_DOKU_HOMING

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"

// the meshes stand 0.01 nearer the camera than the effect's point
void effect_doku_homing_draw(Effect *effect)
{
    int tilt;
    int turn;
    Vector toward;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    Vector nearer;
    vector_set_length(&nearer, &toward, 0.01F);
    Vector point;
    // @hack redundant: the same point and matrix made for each mesh
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->doku_homing.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 9, &matrix, effect->doku_homing.mesh_scale.w,
               DRAW_GROUP_FRAME);
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->doku_homing.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 8, &matrix, effect->doku_homing.mesh_scale.w,
               DRAW_GROUP_FRAME);
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->doku_homing.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 6, &matrix, effect->doku_homing.mesh_scale.w,
               DRAW_GROUP_FRAME);
}
