#include <math.h>
#include <stdlib.h>
#include "game/frame.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "unit/unit.h"

// rotate rows a and b by angle, in radians, a toward b
#define MATRIX_ROWS_TURN(angle, ax, ay, az, bx, by, bz)                        \
    do {                                                                       \
        float s, c;                                                            \
        sin_cos_single((angle), &s, &c);                                       \
        float x = (ax);                                                        \
        float y = (ay);                                                        \
        float z = (az);                                                        \
        (ax) = ((bx) * s) + (x * c);                                           \
        (ay) = ((by) * s) + (y * c);                                           \
        (az) = ((bz) * s) + (z * c);                                           \
        (bx) = ((-s) * x) + ((bx) * c);                                        \
        (by) = ((-s) * y) + ((by) * c);                                        \
        (bz) = ((-s) * z) + ((bz) * c);                                        \
    } while (0)

#define TILT_TARGET (TURN_RADIANS / 12)
// a tilt at rest turns the other way after about this long
#define TILT_REST_SECONDS 10
// reverse for 5 to 14 steps
#define TILT_REVERSE_STEPS_LEAST 5
#define TILT_REVERSE_STEPS_SPREAD 10

#define SPIN_Y_SLOW_STEP (ANGLE_TURN / 360)
#define SPIN_Y_FAST_STEP (13 * ANGLE_TURN / 360)
#define SPIN_X_FAST_STEP (19 * ANGLE_TURN / 360)

NodeTilt node_tilts[NODE_TILTS];

// the most that unit_node_tilts_steps_left's walk has found so far
int tilt_steps_left_max;

void node_tilt_start(NodeTilt *tilt, ModelNode *node, void *unused);
void tilt_steps_left_max_raise(NodeTilt *tilt, int unused);
void node_tilt_step(NodeTilt *tilt);

static inline void point_transform_from(const float *from, const Matrix *matrix,
                                        float *to)
{
    // @asm operand: from, matrix and to are each stored to the stack and
    // loaded from it into the register the block names
#ifdef NGB_ARM64
    point_transform_inline(to, from, matrix);
#else
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, matrix
        movss xmm2, [eax]
        shufps xmm2, xmm2, 0
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0
        mulps xmm1, [ecx + 0x10]
        movss xmm3, [eax + 8]
        shufps xmm3, xmm3, 0
        mulps xmm3, [ecx + 0x20]
        addps xmm2, [ecx + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        movups [eax], xmm2
    }
    // clang-format on
#endif
}

// return the node's tilt, or null. a null node finds a free tilt
static inline NodeTilt *node_tilt_find(ModelNode *node)
{
    NodeTilt *tilt = node_tilts;
    for (int i = NODE_TILTS; i; i--, tilt++) {
        if (tilt->node == node) {
            return tilt;
        }
    }
    return 0;
}

// @hack link: node_tilt_add passes unused to node_tilt_start, which can drop
// that parameter. passing it keeps node_command_start passing the command value
int node_tilt_add(ModelNode *node, void *unused)
{
    NodeTilt *tilt = node_tilt_find(0);
    if (!tilt) {
        return 0;
    }
    node_tilt_start(tilt, node, unused);
    return 1;
}

int node_tilt_free(ModelNode *node)
{
    NodeTilt *tilt = node_tilt_find(node);
    if (!tilt) {
        return 0;
    }
    tilt->node = 0;
    return 1;
}

void node_tilt_apply(ModelNode *node)
{
    NodeTilt *tilt = node_tilt_find(node);
    if (!tilt) {
        return;
    }
    if (!world_paused) {
        node_tilt_step(tilt);
    }
    matrix_rotate_axis_in(&matrix_current, &tilt->axis.x, sin(tilt->angle),
                          cos(tilt->angle));
}

int unit_node_tilts_steps_left(Unit *unit)
{
    tilt_steps_left_max = 0;
    unit_node_tilts_each(unit, tilt_steps_left_max_raise, 0);
    return tilt_steps_left_max;
}

void node_tilt_start(NodeTilt *tilt, ModelNode *node, void *unused)
{
    Matrix turn;
    tilt->node = node;
    matrix_copy_inline(&turn, &matrix_base);
    float *angles = node->mesh->angles;
    float *elements = turn.m;
    MATRIX_ROWS_TURN(angles[AXIS_Z], turn.m[0], turn.m[1], elements[2],
                     elements[4], elements[5], elements[6]);
    MATRIX_ROWS_TURN(angles[AXIS_Y], elements[8], elements[9], elements[10],
                     turn.m[0], turn.m[1], elements[2]);
    MATRIX_ROWS_TURN(angles[AXIS_X], elements[4], elements[5], elements[6],
                     elements[8], elements[9], elements[10]);
    Vector axis = {1.0F, 0.0F, 0.0F};
    point_transform_from(&axis.x, &turn, &tilt->axis.x);
    int odd = (tilt - node_tilts) & 1;
    // @bug uninitialized: a reused tilt inherits left, total, from and to from
    // its last owner or partner and continues any remaining steps
    tilt->angle = 0.0F;
    // @hack spelling: compute the target with arithmetic on odd. odd ?
    // -TILT_TARGET : TILT_TARGET states both values directly
    tilt->target = (odd * 2 - 1) * -TILT_TARGET;
    tilt->partner = odd ? tilt - 1 : tilt + 1;
    tilt->flags = odd ? 0 : NODE_TILT_FALLING;
}

static inline void node_tilt_ease(NodeTilt *tilt, int steps, float to)
{
    tilt->total = steps;
    tilt->left = steps;
    tilt->from = tilt->angle;
    tilt->to = to;
}

// ease tilt and its partner to their targets. the partner keeps its flags
void node_tilt_rise(NodeTilt *tilt, int steps, int bounce)
{
    node_tilt_ease(tilt, steps, tilt->target);
    tilt->flags = NODE_TILT_RISING;
    // @hack redundant: the else's clear of NODE_TILT_BOUNCE, already clear
    if (bounce) {
        tilt->flags |= NODE_TILT_BOUNCE;
    } else {
        tilt->flags &= ~NODE_TILT_BOUNCE;
    }
    NodeTilt *partner = tilt->partner;
    if (partner) {
        node_tilt_ease(partner, steps, partner->target);
    }
}

// ease the tilt and its partner the other way. a tilt on its way with
// NODE_TILT_BOUNCE is left alone, as is one with no flags
void node_tilt_reverse(NodeTilt *tilt, int steps, int bounce)
{
    if (tilt->left && (tilt->flags & NODE_TILT_BOUNCE)) {
        return;
    }
    if (tilt->flags & NODE_TILT_RISING) {
        node_tilt_ease(tilt, steps, 0.0F);
        tilt->flags = NODE_TILT_FALLING;
        // @hack redundant: the else clears NODE_TILT_BOUNCE, already clear
        if (bounce) {
            tilt->flags |= NODE_TILT_BOUNCE;
        } else {
            tilt->flags &= ~NODE_TILT_BOUNCE;
        }
        NodeTilt *partner = tilt->partner;
        if (partner) {
            node_tilt_ease(partner, steps, 0.0F);
        }
    } else if (tilt->flags & NODE_TILT_FALLING) {
        node_tilt_rise(tilt, steps, bounce);
    }
}

void unit_node_tilts_each(Unit *unit, NodeTiltVisitor visitor, int argument)
{
    Model *model = unit->model;
    ModelFileInfo *info = model_file_info(model->file);
    int first = info->tilt_mesh_first;
    unsigned int end = first + info->tilt_mesh_count;
    for (ModelNode *node = model_node_first(model, first);
         node->mesh_index < end; node = node->first_of_next_mesh) {
        if (node->mesh->command.kind == MESH_COMMAND_TILT) {
            NodeTilt *tilt = node_tilt_find(node);
            if (tilt) {
                visitor(tilt, argument);
            }
        }
    }
}

void node_tilt_reverse_bouncing(NodeTilt *tilt, int steps)
{
    node_tilt_reverse(tilt, steps, 1);
}

void node_tilt_rise_once(NodeTilt *tilt, int steps)
{
    node_tilt_rise(tilt, steps, 0);
}

void node_tilt_fall_once(NodeTilt *tilt, int steps)
{
    node_tilt_ease(tilt, steps, 0.0F);
    tilt->flags = NODE_TILT_FALLING;
    NodeTilt *partner = tilt->partner;
    if (partner) {
        node_tilt_ease(partner, steps, 0.0F);
    }
}

void tilt_steps_left_max_raise(NodeTilt *tilt, int unused)
{
    if (tilt->left > tilt_steps_left_max) {
        tilt_steps_left_max = tilt->left;
    }
}

void node_tilt_step(NodeTilt *tilt)
{
    if (tilt->flags != 0 && tilt->left == 0 &&
        rand() % (steps_per_second * TILT_REST_SECONDS) ==
            tilt->node->mesh_index) {
        node_tilt_reverse(
            tilt, rand() % TILT_REVERSE_STEPS_SPREAD + TILT_REVERSE_STEPS_LEAST,
            1);
    }
    if (tilt->left != 0) {
        tilt->left--;
        tilt->angle =
            (float)tilt->left / tilt->total * (tilt->from - tilt->to) +
            tilt->to;
        if (tilt->left == 0 && (tilt->flags & NODE_TILT_BOUNCE)) {
            node_tilt_reverse(tilt, tilt->total, 0);
        }
    }
}

int node_spin_apply(MeshCommand *command)
{
    switch (command->variant) {
    case MESH_SPIN_Y_SLOW:
        if (!world_paused) {
            command->angle += SPIN_Y_SLOW_STEP;
        }
        matrix_rotate_y(command->angle);
        break;
    case MESH_SPIN_Y_FAST:
        if (!world_paused) {
            command->angle += SPIN_Y_FAST_STEP;
        }
        matrix_rotate_y(command->angle);
        break;
    case MESH_SPIN_X_FAST_A:
        if (!world_paused) {
            command->angle += SPIN_X_FAST_STEP;
        }
        matrix_rotate_x(command->angle);
        break;
    // @hack redundant: MESH_SPIN_X_FAST_B repeats the case body of
    // MESH_SPIN_X_FAST_A. the two labels can share one body
    case MESH_SPIN_X_FAST_B:
        if (!world_paused) {
            command->angle += SPIN_X_FAST_STEP;
        }
        matrix_rotate_x(command->angle);
        break;
    case MESH_SPIN_STILL_XYZ:
        matrix_rotate_x(command->angles[AXIS_X]);
        matrix_rotate_y(command->angles[AXIS_Y]);
        matrix_rotate_z(command->angles[AXIS_Z]);
        break;
    case MESH_SPIN_STILL_ZYX:
        matrix_rotate_z(command->angles[AXIS_Z]);
        matrix_rotate_y(command->angles[AXIS_Y]);
        matrix_rotate_x(command->angles[AXIS_X]);
        break;
    case MESH_SPIN_Y:
        if (!world_paused) {
            command->angle += command->speed;
        }
        matrix_rotate_y(command->angle);
        break;
    case MESH_SPIN_X:
        if (!world_paused) {
            command->angle += command->speed;
        }
        matrix_rotate_x(command->angle);
        break;
    case MESH_SPIN_Z:
        if (!world_paused) {
            command->angle += command->speed;
        }
        matrix_rotate_z(command->angle);
        break;
    }
    return 0;
}
