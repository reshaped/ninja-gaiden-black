// each elevator kind has its own gate. the move changes the spacing of the
// posts and the angles of the crossed bars between them

#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include <math.h>
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define GATE_WIDTH_MAX 2.225F
#define GATE_WIDTH_MIN 0.7F

#define GATE_POST_MESH 1
#define GATE_TOP_MESH 2
#define GATE_BAR_0_MESH 3
#define GATE_BAR_1_MESH 4

#define ELEVATOR_GATE_POSTS 6
#define ELEVATOR_GATE_GAPS (ELEVATOR_GATE_POSTS - 1)
#define ELEVATOR_GATE_BAR_ROWS 3
#define ELEVATOR_GATE_BARS (ELEVATOR_GATE_GAPS * ELEVATOR_GATE_BAR_ROWS)

struct ElevatorGate {
    ModelNode *posts[ELEVATOR_GATE_POSTS];
    ModelNode *tops[ELEVATOR_GATE_GAPS];
    // one bar per gap and row in each direction. the index is
    // gap + row * ELEVATOR_GATE_GAPS
    ModelNode *bars_0[ELEVATOR_GATE_BARS];
    ModelNode *bars_1[ELEVATOR_GATE_BARS];
    float width; // from the first post to the last
};

void elevator_gate_queue(Model *model, const Matrix *matrix,
                         ElevatorGate *gate);
float elevator_gate_width(unsigned short move, float steps, float narrow_end,
                          float widen_steps);
void elevator_gate_nodes_make(Model *model, ElevatorGate *gate);
void elevator_gate_nodes_remove(ModelNodeList *list, ElevatorGate *gate);

ElevatorGate elevator_gate_b;
ElevatorGate elevator_gate_a;

static inline ElevatorGate *elevator_gate_for(unsigned short kind)
{
    // @bug uninitialized: other object kinds leave gate unset. the caller reads
    // and writes through it
    ElevatorGate *gate;
    if (kind == SOBJ_ZP_ELEVATOR001_A) {
        gate = &elevator_gate_a;
    } else if (kind == SOBJ_ZP_ELEVATOR001_B) {
        gate = &elevator_gate_b;
    }
#ifdef NGB_ARM64
    else {
        fprintf(stderr, "elevator_gate_for: object kind %u has no gate\n",
                kind);
        abort();
    }
#endif
    return gate;
}

int *elevator_gate_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    float narrow_end = (float)(unsigned int)feature[1];
    float widen_steps = (float)(unsigned int)feature[2];
    if (!world_paused) {
        elevator_gate_for(units[index].kind)->width =
            elevator_gate_width(units[index].move, (float)state->move_steps,
                                narrow_end, widen_steps);
    }
    return feature + FEATURE_WORDS;
}

// first post in local coordinates. part 0 sets the height
#define GATE_PLACE_X (-1.075F)
#define GATE_PLACE_Z 1.37F
#define GATE_PLACE_Z_SHIFT (-0.3F)

int *elevator_gate_feature_queue(int index, int *feature)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    matrix_stack_push();
    matrix_translate_xyz_in(GATE_PLACE_X, 0.0F, GATE_PLACE_Z, &matrix);
    ElevatorGate *gate = elevator_gate_for(unit->kind);
    matrix_translate_xyz_in(0.0F, unit->matrices[UNIT_OWN_MATRICES]._42,
                            GATE_PLACE_Z_SHIFT, &matrix);
    elevator_gate_queue(unit->model, &matrix, gate);
    matrix_pop(1);
    return feature + FEATURE_WORDS;
}

int *elevator_gate_feature_take(int index, int *feature)
{
    Unit *unit = &units[index];
    Model *model = unit->model;
    elevator_gate_nodes_make(model, elevator_gate_for(unit->kind));
    return feature + FEATURE_WORDS;
}

int *elevator_gate_feature_release(int index, int *feature)
{
    Unit *unit = &units[index];
    Model *model = unit->model;
    elevator_gate_nodes_remove(&model->nodes, elevator_gate_for(unit->kind));
    return feature + FEATURE_WORDS;
}

// offset each top and bar from the centre of its gap by half the inset
#define GATE_TOP_INSET 0.0325F
#define GATE_BAR_INSET 0.075F
// clamp offset / length to [-1, 1] before taking asin. subtract an eighth
// turn from that angle in radians for one bar and negate it for the other
#define GATE_BAR_LENGTH 0.26F
// lowest row height. each row rises one unit
#define GATE_BAR_ROW_Y 0.4356F

static inline void matrix_rotate_z_radians_by_rows(float radians)
{
    float c = cos(radians);
    float s = sin(radians);
    matrix_rows_rotate(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y, s, c);
}

// draw the gate along the matrix's x axis. reuse the first post's lighting
// across the gate and freeze it while paused
void elevator_gate_queue(Model *model, const Matrix *matrix, ElevatorGate *gate)
{
    float gap = gate->width * (1.0F / ELEVATOR_GATE_GAPS);
    const NodeLighting *lighting;
    if (!world_paused) {
        lighting = &gate->posts[0]->lighting;
    }
    unsigned int i;
    for (i = 0; i < ELEVATOR_GATE_POSTS; i++) {
        matrix_load(matrix);
        matrix_translate_xyz((float)i * gap, 0.0F, 0.0F);
        gate->posts[i]->matrix = matrix_pool_add(&matrix_current);
        if (!world_paused) {
            if (i == 0) {
                model_node_light_at_mesh(model, gate->posts[0]);
            } else {
                gate->posts[i]->lighting = *lighting;
            }
        }
        node_mesh_queue(model, gate->posts[i], DRAW_GROUP_FRAME);
    }
    float offset = (gap - GATE_TOP_INSET) * 0.5F;
    for (i = 0; i < ELEVATOR_GATE_GAPS; i++) {
        matrix_load(matrix);
        matrix_translate_xyz((float)i * gap + offset, 0.0F, 0.0F);
        ModelNode *top = gate->tops[i];
        top->matrix = matrix_pool_add(&matrix_current);
        if (!world_paused) {
            top->lighting = *lighting;
        }
        node_mesh_queue(model, top, DRAW_GROUP_FRAME);
    }
    offset = (gap - GATE_BAR_INSET) * 0.5F;
    float sine = offset * (1.0F / GATE_BAR_LENGTH);
    float arc;
    if (sine >= 1.0F) {
        arc = QUARTER_TURN_RADIANS;
    } else if (sine <= -1.0F) {
        arc = -QUARTER_TURN_RADIANS;
    } else {
        arc = asin(sine);
    }
    float turn = arc - TURN_RADIANS / 8;
    for (i = 0; i < ELEVATOR_GATE_GAPS; i++) {
        for (unsigned int j = 0; j < ELEVATOR_GATE_BAR_ROWS; j++) {
            matrix_load(matrix);
            float x = (float)i * gap;
            float y = (float)j;
            x += offset;
            y += GATE_BAR_ROW_Y;
            matrix_translate_xyz(x, y, 0.0F);
            matrix_rotate_z_radians_by_rows(-turn);
            ModelNode *bar = gate->bars_0[i + j * ELEVATOR_GATE_GAPS];
            bar->matrix = matrix_pool_add(&matrix_current);
            if (!world_paused) {
                bar->lighting = *lighting;
            }
            node_mesh_queue(model, bar, DRAW_GROUP_FRAME);
            matrix_rotate_z_radians_by_rows(turn * 2.0F);
            bar = gate->bars_1[i + j * ELEVATOR_GATE_GAPS];
            bar->matrix = matrix_pool_add(&matrix_current);
            if (!world_paused) {
                bar->lighting = *lighting;
            }
            node_mesh_queue(model, bar, DRAW_GROUP_FRAME);
        }
    }
}

// the elevators use different moves for the same gate widths. the suffix
// identifies the move in the object file
#define GATE_MOVE_MIN_1 1
#define GATE_MOVE_MIN_2 2
#define GATE_MOVE_MAX_3 3
#define GATE_MOVE_MAX_4 4
#define GATE_MOVE_MAX_6 6
#define GATE_MOVE_MAX_9 9
#define GATE_MOVE_NARROW_5 5
#define GATE_MOVE_NARROW_8 8
#define GATE_MOVE_NARROW_15 15
#define GATE_MOVE_WIDEN_7 7
#define GATE_MOVE_WIDEN_10 10
#define GATE_MOVE_WIDEN_16 16

#define GATE_NARROW_START 45.0F // start closing on this step

// ease between the two gate widths
static inline float elevator_gate_ease(float time, float length)
{
    return (sin(time / length * HALF_TURN_RADIANS - QUARTER_TURN_RADIANS) +
            1.0F) *
           ((GATE_WIDTH_MAX - GATE_WIDTH_MIN) * 0.5F);
}

// the gate closes by step narrow_end or opens by step widen_steps, then
// reverses direction
float elevator_gate_width(unsigned short move, float steps, float narrow_end,
                          float widen_steps)
{
    // @bug uninitialized: unhandled moves leave width unset before the caller
    // copies it into the gate
#ifdef NGB_ARM64
    // the xbox's slot holds the unit's offset in units, next to 0 as a float
    float width = 0.0F;
#else
    float width;
#endif
    switch (move) {
    case GATE_MOVE_NARROW_5:
    case GATE_MOVE_NARROW_8:
    case GATE_MOVE_NARROW_15: {
        float time = steps - GATE_NARROW_START;
        time = time > 0.0F ? time : 0.0F;
        time = time / (narrow_end - GATE_NARROW_START) * narrow_end;
        width = GATE_WIDTH_MAX - elevator_gate_ease(time, narrow_end);
        break;
    }
    case GATE_MOVE_WIDEN_7:
    case GATE_MOVE_WIDEN_10:
    case GATE_MOVE_WIDEN_16:
        width = GATE_WIDTH_MIN + elevator_gate_ease(steps, widen_steps);
        break;
    case GATE_MOVE_MIN_1:
    case GATE_MOVE_MIN_2:
        width = GATE_WIDTH_MIN;
        break;
    case GATE_MOVE_MAX_3:
    case GATE_MOVE_MAX_4:
    case GATE_MOVE_MAX_6:
    case GATE_MOVE_MAX_9:
        width = GATE_WIDTH_MAX;
        break;
    }
    return width;
}

// @bug memory: an unavailable mesh or full node pool leaves the following
// stores writing through null
void elevator_gate_nodes_make(Model *model, ElevatorGate *gate)
{
    int i;
    ModelNode **node;
    for (i = 0, node = gate->posts; i < ELEVATOR_GATE_POSTS; i++, node++) {
        *node = model_node_add(model, GATE_POST_MESH);
        (*node)->states = 0;
        (*node)->alpha = 1.0F;
    }
    for (i = 0, node = gate->tops; i < ELEVATOR_GATE_GAPS; i++, node++) {
        *node = model_node_add(model, GATE_TOP_MESH);
        (*node)->states = 0;
        (*node)->alpha = 1.0F;
    }
    for (i = 0, node = gate->bars_0; i < ELEVATOR_GATE_BARS; i++, node++) {
        *node = model_node_add(model, GATE_BAR_0_MESH);
        (*node)->states = 0;
        (*node)->alpha = 1.0F;
    }
    for (i = 0, node = gate->bars_1; i < ELEVATOR_GATE_BARS; i++, node++) {
        *node = model_node_add(model, GATE_BAR_1_MESH);
        (*node)->states = 0;
        (*node)->alpha = 1.0F;
    }
}

void elevator_gate_nodes_remove(ModelNodeList *list, ElevatorGate *gate)
{
    int i;
    ModelNode **node;
    for (i = 0, node = gate->posts; i < ELEVATOR_GATE_POSTS; i++, node++) {
        node_remove(list, *node);
    }
    for (i = 0, node = gate->tops; i < ELEVATOR_GATE_GAPS; i++, node++) {
        node_remove(list, *node);
    }
    for (i = 0, node = gate->bars_0; i < ELEVATOR_GATE_BARS; i++, node++) {
        node_remove(list, *node);
    }
    for (i = 0, node = gate->bars_1; i < ELEVATOR_GATE_BARS; i++, node++) {
        node_remove(list, *node);
    }
}
