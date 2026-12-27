// a node or queued draw stores state changes in a list. one entry applies to
// the whole mesh. parts with their own commands get separate entries
#ifndef RENDER_PASS_STATES_H
#define RENDER_PASS_STATES_H

struct Distortion;
struct Model;
struct ModelNode;

// handles, shader pointers and function addresses live in command words
#ifdef NGB_ARM64
typedef __INTPTR_TYPE__ StateWord;
#else
typedef int StateWord;
#endif

typedef void (*StateCommandCall)(StateWord argument);
typedef void (*StateCommandMaterialCall)(StateWord argument, void *material);

#ifdef NGB_ARM64
#include "arm_state.h"
typedef StateCommandCall StateCall;
#define STATE_CALLBACK(function) state_callback<function>
#define STATE_MATERIAL_CALLBACK(function) state_material_callback<function>
#define STATE_OBJECT_CALLBACK(function) state_callback<function>
#else
typedef void (*StateCall)(void *object);
#define STATE_CALLBACK(function) (StateCommandCall) function
#define STATE_MATERIAL_CALLBACK(function) (StateCommandMaterialCall) function
#define STATE_OBJECT_CALLBACK(function) (StateCall) function
#endif

// StateCommandKind determines the meaning of first and second
enum StateCommandKind {
    STATE_TRANSFORM, // a D3DTRANSFORMSTATETYPE, and a Matrix *
    STATE_RENDER_TARGET, // render target and depth surface pointers
    STATE_VIEWPORT, // a D3DVIEWPORT8 *
    STATE_RENDER_STATE, // a D3DRENDERSTATETYPE, and its value
    STATE_VERTEX_SHADER, // a handle
    STATE_PIXEL_SHADER, // a PixelShader *
    STATE_MATERIAL, // a D3DMATERIAL8 *
    STATE_TEXTURE_STAGE_STATE, // a D3DTEXTURESTAGESTATETYPE, and its value
    STATE_TEXTURE_TRANSFORM, // first is unused. second is a Matrix *
    STATE_TEXTURE, // a D3DTexture *
    STATE_CALL, // a StateCommandCall, and its argument
    STATE_CALL_WITH_MATERIAL // a StateCommandMaterialCall, and its argument
};

// sentinel for commands without a texture stage
#define STATE_STAGE_NONE (-1)
#define STATE_STAGE_MATERIAL (-2) // for STATE_CALL_WITH_MATERIAL

// a frame's pools
#define PASS_STATES 0x200
#define STATE_COMMANDS 0x400

struct StateCommand {
    signed char stage; // a texture stage, or a STATE_STAGE_
    signed char kind; // a StateCommandKind
    char pad_2[2];
    StateWord first;
    StateWord second;
    StateCommand *next;
};

// fill command, and put it at the head of chain
#define STATE_COMMAND_PUSH(chain, command, its_kind, its_stage, its_first,     \
                           its_second)                                         \
    do {                                                                       \
        (command)->kind = its_kind;                                            \
        (command)->stage = its_stage;                                          \
        (command)->first = its_first;                                          \
        (command)->second = its_second;                                        \
        (command)->next = chain;                                               \
        chain = command;                                                       \
    } while (0)

#define PASS_STATES_MESH (-1) // the key of the whole mesh's PassStates

// sort by key so the mesh comes first. its before and after commands bracket
// the full draw. each part runs the mesh's draw commands before its own
struct PassStates {
    int key; // the part's index in its mesh, or PASS_STATES_MESH
    StateCommand *before; // ahead of the material's states
    StateCommand *draw; // between the material's states and the strip
    StateCommand *after; // after the strip
    PassStates *next;
};

// the entries asked of each pool this frame, those refused included. a pool
// that has refused one refuses the rest, until draw_task empties it
extern unsigned int pass_states_count;
extern unsigned int state_command_count;
extern StateCommand state_commands[STATE_COMMANDS];

// find the PassStates for key in *list, or add an empty one. it returns null
// when the pool is spent
PassStates *pass_states_find_or_add(PassStates **list, int key);
// take count commands that lie one after another, for the caller to fill and
// link. it returns null when the pool is spent. a count of 0 gives the next
// command without taking it, and only that one is sure to be free
StateCommand *state_commands_take(int count);
// state_commands_take(0) in line: the pool's next command, or null. the caller
// then adds the commands it fills to state_command_count
inline StateCommand *state_command_next(void)
{
    StateCommand *command = &state_commands[state_command_count];
    if (state_command_count >= STATE_COMMANDS) {
        command = 0;
    }
    return command;
}
// run a chain. a STATE_CALL_WITH_MATERIAL is passed over
void state_commands_apply(StateCommand *command);
// run a chain, with material for each STATE_CALL_WITH_MATERIAL
void state_commands_apply_with(StateCommand *command, void *material);

// add commands to the mesh's PassStates. a full pool normally drops the command
//
// list overloads return the head. model overloads return the first node of mesh
// index or null. callers must supply a node for every mesh

// draw with color, a FloatColor's floats, for the diffuse colour of stage 0
ModelNode *model_node_color_queue(Model *model, unsigned int index,
                                  const float *color);
// multiply the colour and alpha by factor, a D3DCOLOR, in stage 1
PassStates *pass_states_factor_queue(PassStates *list, int factor);
// call during per part and after once at the end. either callback can be null.
// existing mesh states still accept commands with a full PassStates pool.
// adding both callbacks with one command slot left overruns state_commands
PassStates *pass_states_calls_queue(PassStates *list, StateCall during,
                                    StateCall after, void *object);
// null distortion skips the draw and returns null
ModelNode *model_node_distortion_queue(Model *model, unsigned int index,
                                       Distortion *distortion);
// take the source from the destination, in the parts whose material blends
ModelNode *model_node_subtractive_queue(Model *model, unsigned int index);
// add the source times its alpha, in the parts whose material blends. the blend
// factors aren't put back
ModelNode *model_node_additive_queue(Model *model, unsigned int index);
// draw at a z bias, and put the old one back after
PassStates *pass_states_z_bias_queue(PassStates *list, char bias);
// the calls that keep the z bias in *saved, and put it back
void z_bias_save(int *saved);
void z_bias_restore(int *saved);
// add the mesh to the frame with only light 1 enabled. multiply its colour by
// twice alpha up to 0.5 and by 0.7 above that. ambient uses the same grey with
// full blue. these states persist after the draw
PassStates *pass_states_afterimage_queue(PassStates *list, float alpha);

#endif
