// stencil writers and pieces visible only outside the marked area

#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/stencil.h"

#define STENCIL_PIECE_BIT 0x80

struct StencilStates {
    unsigned int z_write_enable;
    unsigned int stencil_mask;
    unsigned int stencil_write_mask;
    unsigned int stencil_enable;
    unsigned int stencil_fail;
    unsigned int stencil_z_fail;
    unsigned int stencil_pass;
    unsigned int stencil_func;
    unsigned int stencil_ref;
    unsigned int color_write_enable;
};

// the states from before a stencil piece's draw
StencilStates stencil_states_saved;

void stencil_states_save(StencilStates *saved)
{
    saved->z_write_enable = state_cache.render_states[D3DRS_ZWRITEENABLE];
    saved->stencil_mask = state_cache.render_states[D3DRS_STENCILMASK];
    saved->stencil_write_mask =
        state_cache.render_states[D3DRS_STENCILWRITEMASK];
    saved->stencil_enable = state_cache.render_states[D3DRS_STENCILENABLE];
    saved->stencil_fail = state_cache.render_states[D3DRS_STENCILFAIL];
    saved->stencil_z_fail = state_cache.render_states[D3DRS_STENCILZFAIL];
    saved->stencil_pass = state_cache.render_states[D3DRS_STENCILPASS];
    saved->stencil_func = state_cache.render_states[D3DRS_STENCILFUNC];
    saved->stencil_ref = state_cache.render_states[D3DRS_STENCILREF];
    saved->color_write_enable =
        state_cache.render_states[D3DRS_COLORWRITEENABLE];
}

void stencil_states_restore(const StencilStates *saved)
{
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, saved->z_write_enable);
    render_state_set_cached_inline(D3DRS_STENCILMASK, saved->stencil_mask);
    render_state_set_cached_inline(D3DRS_STENCILWRITEMASK,
                                   saved->stencil_write_mask);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, saved->stencil_enable);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, saved->stencil_fail);
    render_state_set_cached_inline(D3DRS_STENCILZFAIL, saved->stencil_z_fail);
    render_state_set_cached_inline(D3DRS_STENCILPASS, saved->stencil_pass);
    render_state_set_cached_inline(D3DRS_STENCILFUNC, saved->stencil_func);
    render_state_set_cached_inline(D3DRS_STENCILREF, saved->stencil_ref);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   saved->color_write_enable);
}

// fill command to set state as each part draws, and return the next
inline StateCommand *render_state_queue(PassStates *states,
                                        StateCommand *command, int state,
                                        int value)
{
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, state, value);
    return command + 1;
}

#define STENCIL_MARK_COMMANDS 12

void piece_stencil_mark(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    PassStates *list = piece->node->states;
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(STENCIL_MARK_COMMANDS);
    if (!command) {
        return;
    }
    command = render_state_queue(states, command, D3DRS_COLORWRITEENABLE, 0);
    command = render_state_queue(states, command, D3DRS_ZWRITEENABLE, 0);
    command = render_state_queue(states, command, D3DRS_STENCILMASK,
                                 STENCIL_PIECE_BIT);
    command = render_state_queue(states, command, D3DRS_STENCILWRITEMASK,
                                 STENCIL_PIECE_BIT);
    command = render_state_queue(states, command, D3DRS_STENCILENABLE, 1);
    command = render_state_queue(states, command, D3DRS_STENCILFAIL,
                                 D3DSTENCILOP_KEEP);
    command = render_state_queue(states, command, D3DRS_STENCILZFAIL,
                                 D3DSTENCILOP_KEEP);
    command = render_state_queue(states, command, D3DRS_STENCILPASS,
                                 D3DSTENCILOP_REPLACE);
    // @hack link: 0x207, not D3DCMP_ALWAYS, holds results_draw in place
    command = render_state_queue(states, command, D3DRS_STENCILFUNC, 0x207);
    command = render_state_queue(states, command, D3DRS_STENCILREF,
                                 STENCIL_PIECE_BIT);
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stencil_states_save),
                       (StateWord)&stencil_states_saved);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stencil_states_restore),
                       (StateWord)&stencil_states_saved);
    piece->node->states = states;
}

#define STENCIL_MASKED_COMMANDS 10

void piece_stencil_masked(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    PassStates *list = piece->node->states;
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(STENCIL_MASKED_COMMANDS);
    if (!command) {
        return;
    }
    command = render_state_queue(states, command, D3DRS_STENCILMASK,
                                 STENCIL_PIECE_BIT);
    command = render_state_queue(states, command, D3DRS_STENCILWRITEMASK,
                                 STENCIL_PIECE_BIT);
    command = render_state_queue(states, command, D3DRS_STENCILENABLE, 1);
    command = render_state_queue(states, command, D3DRS_STENCILFAIL,
                                 D3DSTENCILOP_KEEP);
    command = render_state_queue(states, command, D3DRS_STENCILZFAIL,
                                 D3DSTENCILOP_KEEP);
    command = render_state_queue(states, command, D3DRS_STENCILPASS,
                                 D3DSTENCILOP_KEEP);
    command =
        render_state_queue(states, command, D3DRS_STENCILFUNC, D3DCMP_NOTEQUAL);
    command = render_state_queue(states, command, D3DRS_STENCILREF,
                                 STENCIL_PIECE_BIT);
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stencil_states_save),
                       (StateWord)&stencil_states_saved);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stencil_states_restore),
                       (StateWord)&stencil_states_saved);
    piece->node->states = states;
}
