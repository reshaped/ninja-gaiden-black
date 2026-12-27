// a piece that moves the fog's end while its node draws, then puts it back

#include "camera/view.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/fog_thin.h"
#include "unit/unit.h"

float fog_thin_level;

unsigned int fog_end_saved; // D3DRS_FOGEND, a float's bits

void fog_end_thin(void);
void fog_end_restore(void);

// player x coordinates in map space for full and zero intensity
#define FOG_THIN_FULL_X 2.5F
#define FOG_THIN_NONE_X 17.5F
// only queue the fog override in this room for headings past a half-turn
#define FOG_THIN_HEADING_ROOM 0x17

void piece_fog_thin(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    const float *position = units[0].position;
    if (!piece->used) {
        return;
    }
    Vector player;
    point_transform_inline(&player.x, position,
                           &map_frames[map_frame_current].from_world);
    float level;
    if (player.x < FOG_THIN_FULL_X) {
        level = 1.0F;
    } else if (player.x < FOG_THIN_NONE_X) {
        level = 1.0F - (player.x - FOG_THIN_FULL_X) *
                           (1.0F / (FOG_THIN_NONE_X - FOG_THIN_FULL_X));
    } else {
        level = 0.0F;
    }
    fog_thin_level = level;
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    if (piece->mesh == 0) {
        if (level == 1.0F) {
            if (piece->node) {
                piece->node->shown = 0;
            }
        } else if (piece->node) {
            piece->node->shown = 1;
        }
    }
    if (units[0].room == FOG_THIN_HEADING_ROOM) {
        int heading = camera.angle_y & (ANGLE_TURN - 1);
        // @bug logic: ANGLE_TURN - 1 is past half a turn, but is left out
        if (heading <= ANGLE_HALF_TURN || heading >= ANGLE_TURN - 1) {
            return;
        }
    }
    // @bug memory: node goes untested here. a piece in use has none where
    // stage_piece_use couldn't make it
    ModelNode *node = piece->node;
    PassStates *mesh_states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!mesh_states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->before, command, STATE_CALL,
                       STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(fog_end_thin), 0);
    command++;
    // @bug memory: state_command_next checks for just one slot. with one left
    // the second command overwrites the first PassStates
    STATE_COMMAND_PUSH(mesh_states->after, command, STATE_CALL,
                       STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(fog_end_restore), 0);
    command++;
    state_command_count = command - state_commands;
}

#define FOG_THIN_END 27.5F // the fog's end at a level of 1

void fog_end_thin(void)
{
    unsigned int end = state_cache.render_states[D3DRS_FOGEND];
    // @hack spelling: end read as a float by *(float *)&end, not
    // bits_float(end)
    float thinned = (1.0F - fog_thin_level) * *(float *)&end +
                    fog_thin_level * FOG_THIN_END;
    fog_end_saved = end;
    render_state_set_cached_inline(D3DRS_FOGEND, float_bits(thinned));
}

void fog_end_restore(void)
{
    render_state_set_cached_inline(D3DRS_FOGEND, fog_end_saved);
}
