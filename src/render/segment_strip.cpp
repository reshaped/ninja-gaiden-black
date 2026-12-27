#include <d3d8types.h>
#include "camera/view.h"
#include "d3d8/device.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/segment_strip.h"
#include "render/state_cache.h"

// scale across the strip. the segment length sets the longitudinal scale
#define PIECE_WIDTH 0.1F

// place a piece midway from start to end, its y axis from one to the other
Matrix *segment_strip_matrix(Matrix *matrix, const Vector *end,
                             const Vector *start)
{
    Vector across;
    Vector along;
    Vector middle;
    Vector side;
    matrix_base_get(matrix);
    vector_set(&across, 1.0F, 0.0F, 0.0F, 0.0F);
    vector_subtract(&along, end, start);
    vector_add(&middle, end, start);
    vector_scale(&middle, &middle, 0.5F);
    vector_cross_inline(&side, &across, &along);
    vector_cross_inline(&across, &along, &side);
    vector_set_length(&across, &across, PIECE_WIDTH);
    vector_set_length(&side, &side, PIECE_WIDTH);
    matrix_set_axes(matrix, &across, &along, &side);
    floats3_copy(&matrix->m[12], &middle.x);
    return matrix;
}

#define PIECE_LENGTH 0.5F // only the last piece may be shorter
#define PIECE_RADIUS 0.5F // of the sphere tested for view

// a StateCommandMaterialCall. it draws from the segment's end to its start
void segment_strip_draw(const SegmentStrip *strip, Material *material)
{
    int more = 1;
    Vector at;
    vector_copy3(&at, &strip->end);
    do {
        Vector next;
        vector_copy3(&next, &strip->start);
        Vector step;
        vector_subtract(&step, &next, &at);
        if (vector_length(&step) <= PIECE_LENGTH) {
            more = 0;
        } else {
            vector_set_length(&step, &step, PIECE_LENGTH);
            vector_add(&next, &step, &at);
        }
        __declspec(align(16)) Matrix matrix;
        segment_strip_matrix(&matrix, &at, &next);
        Vector sphere;
        floats3_copy(&sphere.x, &matrix.m[12]);
        sphere.w = PIECE_RADIUS;
        if (camera_sphere_visible(&sphere)) {
            // set past the cache, which would take every piece's matrix for the
            // same one, as they share an address
            //
            // @bug memory: the cache retains this local address and skips later
            // transforms at the same address
            transform_set(D3DTS_WORLD, &matrix);
            material_strip_draw(material);
        }
        vector_copy3(&at, &next);
    } while (more);
}

// the node's scale. it only widens the sphere node_mesh_queue tests for view
#define STRIP_SPHERE_SCALE 150.0F

void segment_strip_queue(SegmentStrip *strip)
{
    matrix_stack_push();
    ModelNode *node = strip->node;
    node->scale = STRIP_SPHERE_SCALE;
    PassStates *entry =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (entry) {
        // @bug logic: the last command slot goes unused, as in
        // state_commands_take
        StateCommand *command = &state_commands[state_command_count];
        state_command_count += 1;
        if (state_command_count < STATE_COMMANDS) {
            command->next = 0;
            command->kind = STATE_CALL_WITH_MATERIAL;
            command->stage = STATE_STAGE_MATERIAL;
            command->first =
                (StateWord)STATE_MATERIAL_CALLBACK(segment_strip_draw);
            command->second = (StateWord)strip;
            command->next = entry->draw;
            entry->draw = command;
            matrix_load_base();
            matrix_translate(&strip->start.x);
            // @hack redundant: keep the aligned local copy of matrix_current
            __declspec(align(16)) Matrix matrix;
            matrix_current_get(&matrix);
            node->states = entry;
            // @bug memory: node_mesh_queue dereferences a null matrix if the
            // pool is full
            node->matrix = matrix_pool_add(&matrix);
            node->alpha = 1.0F;
            if (!world_paused) {
                model_node_light(strip->model, node);
            }
            node_mesh_queue(strip->model, node, DRAW_GROUP_FRAME);
        }
    }
    matrix_pop(1);
}
