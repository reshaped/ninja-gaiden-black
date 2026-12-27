#include <d3d8.h>
#include <xbox.h>
#include "d3d8/pixel_shader.h"
#include "d3d8/resource.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/shader.h"

ShaderPair shader_pairs[SHADER_PAIRS] = {0};

ShaderPair *shader_pair_acquire(const unsigned int *declaration,
                                const unsigned int *function,
                                const D3DPIXELSHADERDEF *pixel_definition)
{
    unsigned int i;
    ShaderPair *pair;
    for (pair = shader_pairs, i = 0; i < SHADER_PAIRS; i++, pair++) {
        if (pair->references > 0 && pair->declaration == declaration &&
            pair->function == function &&
            pair->pixel_definition == pixel_definition) {
            pair->references++;
            return pair;
        }
    }
    for (pair = shader_pairs, i = 0; i < SHADER_PAIRS; i++, pair++) {
        if (pair->references == 0) {
            break;
        }
    }
    if (i == SHADER_PAIRS) {
        return 0;
    }
    pair->references++;
    pair->declaration = declaration;
    pair->function = function;
    pair->vertex_shader = 0;
    pair->pixel_definition = pixel_definition;
    pair->pixel_shader = 0;
    if (declaration && function) {
        if (D3DDevice_CreateVertexShader(declaration, function,
                                         &pair->vertex_shader, 0) != 0) {
            pair->vertex_shader = 0;
        }
    }
    if (pixel_definition) {
        pixel_shader_create(pixel_definition, &pair->pixel_shader);
    }
    return pair;
}

// the attributes D3DDevice_CreateVertexShader allocates with
#define SHADER_ALLOC D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE)

int shader_pair_release(ShaderPair *pair)
{
    if (!pair) {
        return -1;
    }
    if (pair->references <= 0) {
        return -1;
    }
    if (--pair->references == 0) {
        if (pair->vertex_shader) {
            // a vertex shader's handle is its address plus 1, and the shader
            // begins with its count of references
            int *vertex_shader = (int *)(pair->vertex_shader - 1);
            if (--*vertex_shader == 0) {
                XMemFreeDefault(vertex_shader, SHADER_ALLOC);
            }
        }
        if (pair->pixel_shader) {
            D3DDevice_DeletePixelShader(pair->pixel_shader);
        }
    }
    return 0;
}

int shader_pair_queue(ShaderPair *pair, ModelNode *node, int key,
                      StateCommandCall before, StateWord before_argument,
                      StateCommandMaterialCall draw, StateWord draw_argument,
                      StateCommandCall after, StateWord after_argument)
{
    if (!pair) {
        return -1;
    }
    if (!node) {
        return -1;
    }
    PassStates *entry = pass_states_find_or_add(&node->states, key);
    if (!entry) {
        return -1;
    }
    // @bug memory: this checks for one free command but writes up to five
    // before checking again. excess commands overwrite pass_states_pool
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return -1;
    }
    StateWord shader = pair->vertex_shader;
    if (shader) {
        command->kind = STATE_VERTEX_SHADER;
        command->stage = STATE_STAGE_NONE;
        command->first = shader;
        command->next = entry->draw;
        entry->draw = command;
        command++;
    }
    shader = (StateWord)pair->pixel_shader;
    if (shader) {
        command->kind = STATE_PIXEL_SHADER;
        command->stage = STATE_STAGE_NONE;
        command->first = shader;
        command->next = entry->draw;
        entry->draw = command;
        command++;
    }
    if (before) {
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)before;
        command->second = before_argument;
        command->next = entry->before;
        entry->before = command;
        command++;
    }
    if (draw) {
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first = (StateWord)draw;
        command->second = draw_argument;
        command->next = entry->draw;
        entry->draw = command;
        command++;
    }
    if (after) {
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)after;
        command->second = after_argument;
        command->next = entry->after;
        entry->after = command;
        command++;
    }
    state_command_count = command - state_commands;
    if (state_command_count >= STATE_COMMANDS) {
        return -1;
    }
    return 0;
}
