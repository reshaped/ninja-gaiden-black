#include "character/look.h"
#include "effect/afterimage.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/morph.h"
#include "model/node.h"
#include "model/node_command.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

int node_command_start(ModelNode *node)
{
    MeshCommand *command = &node->mesh->command;
    switch (command->kind) {
    case MESH_COMMAND_SHOW:
        node->shown = command->value;
        break;
    case MESH_COMMAND_HIDE:
        node->shown = 0;
        break;
    case MESH_COMMAND_SWING:
        node_swing_add(node, &command->value);
        break;
    case MESH_COMMAND_TILT:
        node_tilt_add(node, &command->value);
        break;
    // @hack redundant: a case that returns 0, as the switch's end does
    case MESH_COMMAND_EXTRA_NODES:
        return 0;
    }
    return 0;
}

void node_command_release(ModelNode *node)
{
    MeshCommand *command = &node->mesh->command;
    switch (command->kind) {
    case MESH_COMMAND_AIM:
        node_aim_command_release(node, command);
        break;
    case MESH_COMMAND_SWING:
        node_swing_free(node);
        break;
    case MESH_COMMAND_TILT:
        node_tilt_free(node);
        break;
    case MESH_COMMAND_EXTRA_NODES:
        node_extra_release(command, node);
        break;
    }
}

void node_command_step(Unit *unit, ModelNode *node)
{
    MeshCommand *command = &node->mesh->command;
    switch (command->kind) {
    case MESH_COMMAND_LOOK:
        part_look_step(unit, node->mesh_index, command->variant);
        break;
    case MESH_COMMAND_SPIN:
        node_spin_apply(command);
        break;
    case MESH_COMMAND_AIM:
        node_aim_command_step(unit, node, command);
        break;
    case MESH_COMMAND_SWING:
        node_swing_apply(node, unit);
        break;
    case MESH_COMMAND_TILT:
        node_tilt_apply(node);
        break;
    case MESH_COMMAND_EXTRA_NODES:
        node_extra_step(command, unit, node);
        break;
    case MESH_COMMAND_ROTATE: {
        float *angles = node->mesh->angles;
        matrix_rotate_z_radians(angles[AXIS_Z]);
        matrix_rotate_y_radians(angles[AXIS_Y]);
        matrix_rotate_x_radians(angles[AXIS_X]);
        break;
    }
    }
}

void node_command_queue(Unit *unit, ModelNode *node)
{
    MeshCommand *command = &node->mesh->command;
    bool queue_node = true;
    switch (command->kind) {
    case MESH_COMMAND_AFTERIMAGES:
        afterimages_queue(unit, node->mesh_index, command->variant);
        queue_node = false;
        break;
    case MESH_COMMAND_AIM:
        switch (command->variant) {
        case MESH_AIM_GLARE:
            node_aim_glare_queue(unit, node);
            break;
        case MESH_AIM_PAIR:
            node_aim_pair_queue(unit, node);
            break;
        }
        break;
    case MESH_COMMAND_EXTRA_NODES:
        node_extra_queue(unit, node, command);
        queue_node = false;
        break;
    }
    if (queue_node) {
        node->states = node_morphs_queue(node, node->states);
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
}

int node_command_start_if_any(ModelNode *node)
{
    int result = 0;
    if (node->mesh->kind == MESH_KIND_COMMAND) {
        result = node_command_start(node);
    }
    return result;
}

void node_command_release_if_any(ModelNode *node)
{
    if (node->mesh->kind == MESH_KIND_COMMAND) {
        node_command_release(node);
    }
}
