#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/color.h"
#include "render/distortion.h"
#include "render/pass_states.h"

ModelNode *node_subtractive_queue(ModelNode *node);

// @hack link: force these helpers inline while keeping node_subtractive_queue
// out of line

static __forceinline PassStates *color_states_add(PassStates **list,
                                                  unsigned int factor)
{
    PassStates *head = *list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (!states) {
        return *list;
    }
    StateCommand *command = state_commands_take(2);
    if (!command) {
        return *list;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE, 0,
                       D3DTSS_COLORARG2, D3DTA_TFACTOR);
    command++;
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_TEXTUREFACTOR, factor);
    return head;
}

static __forceinline PassStates *distortion_states_add(PassStates **list,
                                                       Distortion *distortion)
{
    PassStates *head = *list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (!states) {
        return *list;
    }
    StateCommand *command;
    if (!distortion->two_stages) {
        command = state_commands_take(3);
    } else {
        command = state_commands_take(2);
    }
    if (command) {
        STATE_COMMAND_PUSH(states->draw, command, STATE_CALL_WITH_MATERIAL,
                           STATE_STAGE_MATERIAL,
                           (StateWord)STATE_MATERIAL_CALLBACK(distortion_draw),
                           (StateWord)distortion);
        command++;
        STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                           (StateWord)STATE_CALLBACK(distortion_end), 0);
        if (!distortion->two_stages) {
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        }
        return head;
    }
    return *list;
}

static __forceinline PassStates *subtractive_states_add(PassStates **list)
{
    PassStates *head = *list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (!states) {
        return *list;
    }
    StateCommand *command = state_commands_take(2);
    if (!command) {
        return *list;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    return head;
}

static __forceinline PassStates *additive_states_add(PassStates **list)
{
    PassStates *head = *list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (!states) {
        return *list;
    }
    StateCommand *command = state_commands_take(2);
    if (!command) {
        return *list;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    command++;
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_DESTBLEND, D3DBLEND_ONE);
    return head;
}

// @hack link: spelling out model_node_find_inline preserves inlining in effect
// draws
ModelNode *model_node_find(Model *model, unsigned int mesh_index)
{
    if (!model) {
        return 0;
    }
    ModelNode *node = model->nodes.first;
    if (mesh_index > model_file_info(model->file)->mesh_count) {
        return 0;
    }
    for (; node; node = node->first_of_next_mesh) {
        if (node->mesh_index == mesh_index) {
            return node;
        }
    }
    return 0;
}

ModelNode *model_node_color_queue(Model *model, unsigned int index,
                                  const float *color)
{
    unsigned int factor = color_pack(color);
    ModelNode *node = model->nodes.first;
    int count = model_file_info(model->file)->mesh_count;
    int i;
    for (i = 0; i < count; i++) {
        if (node->mesh_index == index) {
            break;
        }
        node = node->first_of_next_mesh;
    }
    if (i >= count) {
        return 0;
    }
    node->states = color_states_add(&node->states, factor);
    return node;
}

PassStates *pass_states_factor_queue(PassStates *list, int factor)
{
    PassStates *result;
    PassStates *head = list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (states) {
        StateCommand *command = state_commands_take(7);
        if (command) {
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_COLORARG1, D3DTA_TFACTOR);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_COLORARG2, D3DTA_CURRENT);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_COLOROP, D3DTOP_MODULATE);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_TEXTURE_STAGE_STATE,
                               1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
            command++;
            STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                               STATE_STAGE_NONE, D3DRS_TEXTUREFACTOR, factor);
            result = head;
        } else {
            result = list;
        }
    } else {
        result = list;
    }
    return result;
}

PassStates *pass_states_calls_queue(PassStates *list, StateCall during,
                                    StateCall after, void *object)
{
    bool added = false;
    PassStates *head = list;
    PassStates *states = pass_states_find_or_add(&head, PASS_STATES_MESH);
    if (states) {
        StateCommand *command = state_commands_take(0);
        if (command) {
            if (during) {
                STATE_COMMAND_PUSH(states->draw, command, STATE_CALL,
                                   STATE_STAGE_NONE, (StateWord)during,
                                   (StateWord)object);
                command++;
            }
            // @bug memory: the bounds check follows both writes. if during
            // takes the final slot, after overwrites the start of
            // pass_states_pool
            if (after) {
                STATE_COMMAND_PUSH(states->after, command, STATE_CALL,
                                   STATE_STAGE_NONE, (StateWord)after,
                                   (StateWord)object);
                command++;
            }
            state_command_count = command - state_commands;
            if (state_command_count < STATE_COMMANDS) {
                added = true;
            }
        }
    }
    if (!added) {
        return list;
    }
    return head;
}

ModelNode *model_node_distortion_queue(Model *model, unsigned int index,
                                       Distortion *distortion)
{
    if (!distortion) {
        return 0;
    }
    ModelNode *node = model->nodes.first;
    int count = model_file_info(model->file)->mesh_count;
    int i;
    for (i = 0; i < count; i++) {
        if (node->mesh_index == index) {
            break;
        }
        node = node->first_of_next_mesh;
    }
    if (i >= count) {
        return 0;
    }
    node->states = distortion_states_add(&node->states, distortion);
    return node;
}

ModelNode *model_node_subtractive_queue(Model *model, unsigned int index)
{
    ModelNode *node = model->nodes.first;
    int count = model_file_info(model->file)->mesh_count;
    int i = 0;
    for (; node; node = node->first_of_next_mesh, i++) {
        if (node->mesh_index == index) {
            break;
        }
    }
    if (!node) {
        return 0;
    }
    if (i >= count) {
        return 0;
    }
    node_subtractive_queue(node);
    return node;
}

ModelNode *node_subtractive_queue(ModelNode *node)
{
    if (!node) {
        return 0;
    }
    node->states = subtractive_states_add(&node->states);
    return node;
}

ModelNode *model_node_additive_queue(Model *model, unsigned int index)
{
    ModelNode *node = model->nodes.first;
    int count = model_file_info(model->file)->mesh_count;
    int i;
    for (i = 0; i < count; i++) {
        if (node->mesh_index == index) {
            break;
        }
        node = node->first_of_next_mesh;
    }
    if (i >= count) {
        return 0;
    }
    node->states = additive_states_add(&node->states);
    return node;
}
