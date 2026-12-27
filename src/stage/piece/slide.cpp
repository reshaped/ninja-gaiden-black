// the pieces that slide along x, and stage_fog_queue (lighting/fog.h), which
// draws them in their fog

#include <d3d8types.h>
#include "game/play.h"
#include "lighting/fog.h"
#include "map/file.h"
#include "math/matrix.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/slide.h"
#include "stage/piece/store.h"

// a PIECE_SLIDE piece's data
struct Slide {
    int fog_index; // the fog it is drawn in, in the map's fog file
    float speed; // added to x each step
    float low; // the bounds of x, in the world
    float high;
};

// the fog states that stage_fog_apply replaced
unsigned int stage_fog_kept_color;

unsigned int stage_fog_kept_start;

unsigned int stage_fog_kept_density;

unsigned int stage_fog_kept_end;

unsigned int stage_fog_kept_mode;

void piece_slide_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_store(pieces, stage_index, index);
        piece->kind = PIECE_SLIDE;
    }
}

void piece_slide_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Slide *slide = piece->slide;
        if (!world_paused) {
            Matrix *kept = &piece_matrices[stage_index * STAGE_PIECES + index];
            kept->m[12] += slide->speed;
            if (kept->m[12] < slide->low) {
                kept->m[12] = slide->high;
            } else if (kept->m[12] > slide->high) {
                kept->m[12] = slide->low;
            }
        }
        stage_fog_queue(&piece->node->states, slide->fog_index);
    }
}

// save the fog states and apply the indexed fog before drawing
void stage_fog_apply(int index)
{
    if (!map_sections[MAP_SECTION_FOG]) {
        return;
    }
    Fog *fog = &((FogFile *)map_sections[MAP_SECTION_FOG])->fogs[index];
    render_state_get(D3DRS_FOGTABLEMODE, &stage_fog_kept_mode);
    render_state_get(D3DRS_FOGCOLOR, &stage_fog_kept_color);
    render_state_get(D3DRS_FOGSTART, &stage_fog_kept_start);
    render_state_get(D3DRS_FOGEND, &stage_fog_kept_end);
    render_state_get(D3DRS_FOGDENSITY, &stage_fog_kept_density);
    fog_states_set(fog);
}

// as each part draws, since its material may have turned fog off
void stage_fog_enable(void)
{
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
}

// after the draw. the kept states leave out D3DRS_FOGENABLE, so fog stays on
void stage_fog_restore(void)
{
    if (!map_sections[MAP_SECTION_FOG]) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE, stage_fog_kept_mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, stage_fog_kept_color);
    render_state_set_cached_inline(D3DRS_FOGSTART, stage_fog_kept_start);
    render_state_set_cached_inline(D3DRS_FOGEND, stage_fog_kept_end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY, stage_fog_kept_density);
}

void stage_fog_queue(PassStates **list, int index)
{
    PassStates *states = pass_states_find_or_add(list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: three commands are written from here, but one is all that is
    // sure to be left. the rest can go past the pool's end, over the first
    // PassStates of the frame's pool
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stage_fog_apply), index);
    command++;
    STATE_COMMAND_PUSH(states->draw, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stage_fog_enable), 0);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(stage_fog_restore), index);
    command++;
    state_command_count = command - state_commands;
}
