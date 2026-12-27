// the move controls row spacing and tilt. all objects share the same rows

#include <math.h>
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// only the last row uses SPREAD_END_MESH and SPREAD_END_NODES
#define SPREAD_ROWS 5
#define SPREAD_ROW_NODES 4
#define SPREAD_NODES ((SPREAD_ROWS - 1) * SPREAD_ROW_NODES)
#define SPREAD_END_NODES 2
#define SPREAD_MESH 1
#define SPREAD_END_MESH 2

ModelNode *spread_nodes[SPREAD_NODES];

// row distances on either side of the object's xy plane
float spread_row_distances[SPREAD_ROWS];

ModelNode *spread_end_nodes[SPREAD_END_NODES];

// tilt around x in radians. reverse the tilt on the negative z side. the last
// row stays upright
float spread_tilt;

#define LEVEL_HIGH 1.6F
#define LEVEL_LOW 0.4F
#define EASE_STEPS 90.0F // from one level to the other
#define ROWS_START 1.75F // the first row's distance at a level of 0
#define TILT_SINE_PER_LEVEL 0.08741259F

// the sine repeats every 180 steps, reversing direction halfway through
//
// @hack link: plain inline leaves spread_ease out of line in
// spread_feature_step
static __forceinline float spread_ease(float steps)
{
    return ((sin(FLOAT_QUOTIENT(steps, EASE_STEPS) * HALF_TURN_RADIANS -
                 QUARTER_TURN_RADIANS) +
             1.0F) *
            0.5F) *
           (LEVEL_HIGH - LEVEL_LOW);
}

int *spread_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    if (world_paused) {
        return feature + FEATURE_WORDS;
    }
    // @bug uninitialized: only moves 1 through 12 set the level
#ifdef NGB_ARM64
    // the xbox's slot still holds index, which is next to 0 as a float
    float level = 0.0F;
#else
    float level;
#endif
    // moves 7 through 12 repeat the spacing and tilt of moves 1 through 6.
    // higher levels pull the rows toward the centre plane and tilt them more
    switch (units[index].move) {
    case 1:
    case 7:
        level = LEVEL_LOW;
        break;
    case 3:
    case 5:
    case 6:
    case 9:
    case 11:
    case 12:
        level = LEVEL_HIGH;
        break;
    case 2:
    case 8: // unfold
        level = LEVEL_HIGH - spread_ease(state->move_steps);
        break;
    case 4:
    case 10: // fold inward
        level = LEVEL_LOW + spread_ease(state->move_steps);
        break;
    }
    spread_row_distances[0] = ROWS_START - level * 0.125F;
    spread_row_distances[1] = spread_row_distances[0] - level * 0.25F;
    spread_row_distances[2] = spread_row_distances[1] - level * 0.25F;
    spread_row_distances[3] = spread_row_distances[2] - level * 0.25F;
    spread_row_distances[4] = spread_row_distances[3] - level * 0.125F;
    float sine = level * TILT_SINE_PER_LEVEL;
    float tilt;
    if (sine >= 1.0F) {
        tilt = QUARTER_TURN_RADIANS;
    } else if (sine <= -1.0F) {
        tilt = -QUARTER_TURN_RADIANS;
    } else {
        tilt = asin(sine);
    }
    spread_tilt = tilt;
    return feature + FEATURE_WORDS;
}

#define ROW_X 1.85F
#define ROW_Y 1.5F
// each tilted row has two back-to-back nodes on each side of the plane. shift
// each along its own x axis
#define NODE_SHIFT -0.025F
#define TURNED_NODE_SHIFT 0.075F // node turned 180 degrees around y

// all nodes share the lighting of the first
int *spread_feature_queue(int index, int *feature)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    ModelNode **nodes = spread_nodes;
    for (unsigned int i = 0; i < SPREAD_ROWS - 1;
         nodes += SPREAD_ROW_NODES, i++) {
        matrix_translate_xyz(ROW_X, ROW_Y, spread_row_distances[i]);
        matrix_rotate_x_radians(spread_tilt);
        matrix_translate_xyz(NODE_SHIFT, 0.0F, 0.0F);
        // @bug memory: if matrix_pool is full, matrix_pool_add returns null.
        // lighting and node_mesh_queue dereference the result for each node
        nodes[0]->matrix = matrix_pool_add(&matrix_current);
        if (i == 0) {
            model_node_light_at_mesh(unit->model, nodes[0]);
        } else {
            nodes[0]->lighting = spread_nodes[0]->lighting;
        }
        node_mesh_queue(unit->model, nodes[0], DRAW_GROUP_FRAME);
        matrix_load(&saved);

        matrix_translate_xyz(ROW_X, ROW_Y, spread_row_distances[i]);
        matrix_rotate_y(ANGLE_HALF_TURN);
        matrix_rotate_x_radians(spread_tilt);
        matrix_translate_xyz(TURNED_NODE_SHIFT, 0.0F, 0.0F);
        nodes[1]->matrix = matrix_pool_add(&matrix_current);
        nodes[1]->lighting = spread_nodes[0]->lighting;
        node_mesh_queue(unit->model, nodes[1], DRAW_GROUP_FRAME);
        matrix_load(&saved);

        matrix_translate_xyz(ROW_X, ROW_Y, -spread_row_distances[i]);
        matrix_rotate_x_radians(-spread_tilt);
        matrix_translate_xyz(NODE_SHIFT, 0.0F, 0.0F);
        nodes[2]->matrix = matrix_pool_add(&matrix_current);
        nodes[2]->lighting = spread_nodes[0]->lighting;
        node_mesh_queue(unit->model, nodes[2], DRAW_GROUP_FRAME);
        matrix_load(&saved);

        matrix_translate_xyz(ROW_X, ROW_Y, -spread_row_distances[i]);
        matrix_rotate_y(ANGLE_HALF_TURN);
        matrix_rotate_x_radians(-spread_tilt);
        matrix_translate_xyz(TURNED_NODE_SHIFT, 0.0F, 0.0F);
        nodes[3]->matrix = matrix_pool_add(&matrix_current);
        nodes[3]->lighting = spread_nodes[0]->lighting;
        node_mesh_queue(unit->model, nodes[3], DRAW_GROUP_FRAME);
        matrix_load(&saved);
    }
    matrix_translate_xyz(ROW_X, ROW_Y, spread_row_distances[4]);
    spread_end_nodes[0]->matrix = matrix_pool_add(&matrix_current);
    spread_end_nodes[0]->lighting = spread_nodes[0]->lighting;
    node_mesh_queue(unit->model, spread_end_nodes[0], DRAW_GROUP_FRAME);
    matrix_load(&saved);
    matrix_translate_xyz(ROW_X, ROW_Y, -spread_row_distances[4]);
    rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                              &matrix_current.m[MATRIX_ROW_X],
                              (sinf(ANGLE_RADIANS(ANGLE_HALF_TURN))),
                              cosf(ANGLE_RADIANS(ANGLE_HALF_TURN)));
    spread_end_nodes[1]->matrix = matrix_pool_add(&matrix_current);
    spread_end_nodes[1]->lighting = spread_nodes[0]->lighting;
    node_mesh_queue(unit->model, spread_end_nodes[1], DRAW_GROUP_FRAME);
    matrix_load(&saved);
    return feature + FEATURE_WORDS;
}

int *spread_feature_take(int index, int *feature)
{
    Model *model = units[index].model;
    ModelNode **slot = spread_nodes;
    // @bug memory: both loops write through null for a missing mesh or a full
    // node pool
    for (unsigned int i = 0; i < SPREAD_NODES; i++, slot++) {
        *slot = node_add(model->file, &model->nodes, SPREAD_MESH);
        (*slot)->states = 0;
        (*slot)->alpha = 1.0F;
    }
    slot = spread_end_nodes;
    for (unsigned int i = 0; i < SPREAD_END_NODES; i++, slot++) {
        *slot = node_add(model->file, &model->nodes, SPREAD_END_MESH);
        (*slot)->states = 0;
        (*slot)->alpha = 1.0F;
    }
    return feature + FEATURE_WORDS;
}

int *spread_feature_release(int index, int *feature)
{
    Model *model = units[index].model;
    ModelNode **slot = spread_nodes;
    for (unsigned int i = 0; i < SPREAD_NODES; i++, slot++) {
        node_remove(&model->nodes, *slot);
    }
    slot = spread_end_nodes;
    for (unsigned int i = 0; i < SPREAD_END_NODES; i++, slot++) {
        node_remove(&model->nodes, *slot);
    }
    return feature + FEATURE_WORDS;
}
