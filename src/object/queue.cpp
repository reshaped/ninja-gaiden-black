// what object parts need to draw: the states that the drive kind gives them,
// and the z bias of each part

#include <d3d8types.h>
#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/drive.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "unit/unit.h"

#define BOX_CORNERS 8
// the box's own 12 edges, and one across each of its 6 faces
#define BOX_EDGES 18

void object_box_0_edges(int index);
void object_box_1_edges(int index);
void object_box_2_edges(int index);
void object_view_texcoords_prepare(int index);

// @hack redundant: an empty function, for the kinds that need nothing
static inline void object_prepare_nothing(void)
{
}

// three boxes in the object's space, and the two corners each edge joins
Vector box_0_corners[BOX_CORNERS] = {
#include "object/queue/box_0_corners.inc"
};

int box_0_edges[BOX_EDGES][2] = {
#include "object/queue/box_0_edges.inc"
};

Vector box_1_corners[BOX_CORNERS] = {
#include "object/queue/box_1_corners.inc"
};

int box_1_edges[BOX_EDGES][2] = {
#include "object/queue/box_1_edges.inc"
};

Vector box_2_corners[BOX_CORNERS] = {
#include "object/queue/box_2_corners.inc"
};

int box_2_edges[BOX_EDGES][2] = {
#include "object/queue/box_2_edges.inc"
};

int part_z_bias_saved; // the z bias to put back once a part has drawn

void object_draw_prepare(int index)
{
    ObjectState *state = &object_states[units[index].record];
    switch (state->drive->kind) {
    case DRIVE_BILLBOARD:
        object_billboard_place(index);
        break;
    case DRIVE_STILL_BOX_EDGES_0:
        object_box_0_edges(index);
        break;
    case DRIVE_STILL_BOX_EDGES_1:
        object_box_1_edges(index);
        break;
    case DRIVE_STILL_BOX_EDGES_2:
        object_box_2_edges(index);
        break;
    case DRIVE_VIEW_TEXCOORDS:
        object_view_texcoords_prepare(index);
        break;
    case DRIVE_STILL_SKINNED:
        object_skinned_prepare(index);
        break;
    case DRIVE_CROSSFADE_SLOW:
    case DRIVE_CROSSFADE_FAST:
        object_crossfade_prepare(index);
        break;
    case DRIVE_STILL_0E:
    case DRIVE_COAST_10:
    case DRIVE_COAST_11:
    case DRIVE_COAST_13:
        object_prepare_nothing();
        break;
    }
    for (int i = 0; i < state->part_count; i++) {
        ObjectPart *part = &state->parts[i];
        ModelNode **slot = &units[index].part_nodes[i];
        if (part->used && *slot && part->z_bias) {
            PassStates *list = (*slot)->states;
            PassStates *entry =
                pass_states_find_or_add(&list, PASS_STATES_MESH);
            if (entry) {
                StateCommand *command = state_commands_take(3);
                if (command) {
                    // @hack link: sharing these three commands in an inline
                    // helper with pass_states_z_bias_queue changes that
                    // function's code
                    //
                    // @hack spelling: store the bias before D3DRS_ZBIAS even
                    // though the stores can be reversed
                    command->second = part->z_bias;
                    command->kind = STATE_RENDER_STATE;
                    command->stage = STATE_STAGE_NONE;
                    command->first = D3DRS_ZBIAS;
                    command->next = entry->draw;
                    entry->draw = command;
                    command++;
                    command->kind = STATE_CALL;
                    command->stage = STATE_STAGE_NONE;
                    command->first = (StateWord)STATE_CALLBACK(z_bias_save);
                    command->second = (StateWord)&part_z_bias_saved;
                    command->next = entry->before;
                    entry->before = command;
                    command++;
                    command->kind = STATE_CALL;
                    command->stage = STATE_STAGE_NONE;
                    command->first = (StateWord)STATE_CALLBACK(z_bias_restore);
                    command->second = (StateWord)&part_z_bias_saved;
                    command->next = entry->after;
                    entry->after = command;
                    (*slot)->states = entry;
                }
            }
        }
    }
}

// these three handlers transform box edges to world coordinates and discard the
// results. all leave the object's matrix current instead of restoring the saved
// matrix
void object_box_0_edges(int index)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    Vector first;
    Vector second;
    first.x = 0.0F;
    first.y = 0.0F;
    first.z = 0.0F;
    matrix_transform_point(&matrix_current, &first.x, &first.x);
    for (unsigned int i = 0; i < BOX_EDGES; i++) {
        matrix_transform_point(&matrix_current, &first.x,
                               &box_0_corners[box_0_edges[i][0]].x);
        matrix_transform_point(&matrix_current, &second.x,
                               &box_0_corners[box_0_edges[i][1]].x);
    }
}

void object_box_1_edges(int index)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    Vector first;
    Vector second;
    for (unsigned int i = 0; i < BOX_EDGES; i++) {
        matrix_transform_point(&matrix_current, &first.x,
                               &box_1_corners[box_1_edges[i][0]].x);
        matrix_transform_point(&matrix_current, &second.x,
                               &box_1_corners[box_1_edges[i][1]].x);
    }
}

void object_box_2_edges(int index)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    Vector first;
    Vector second;
    for (unsigned int i = 0; i < BOX_EDGES; i++) {
        matrix_transform_point(&matrix_current, &first.x,
                               &box_2_corners[box_2_edges[i][0]].x);
        matrix_transform_point(&matrix_current, &second.x,
                               &box_2_corners[box_2_edges[i][1]].x);
    }
}

#define VIEW_TEXTURE_SCALE 0.1F

// a STATE_CALL_WITH_MATERIAL function. matrix_invert_rigid only transposes the
// turn, so the texture matrix scales by VIEW_TEXTURE_SCALE, not by its
// inverse
void texture_matrix_set_from_view(int argument, void *material)
{
    matrix_stack_push();
    matrix_copy_inline(&matrix_current, &camera_matrices.view);
    matrix_rotate_x(ANGLE_TURN / 4);
    matrix_scale(VIEW_TEXTURE_SCALE, VIEW_TEXTURE_SCALE, VIEW_TEXTURE_SCALE);
    matrix_invert_rigid();
    transform_set_cached(D3DTS_TEXTURE0, matrix_pool_add(&matrix_current));
    matrix_pop(1);
}

// have part 0 take its texture coordinates from its position in the view
void object_view_texcoords_prepare(int index)
{
    ModelNode *node = units[index].part_nodes[0];
    PassStates *list = node->states;
    PassStates *added = 0;
    PassStates *entry = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (entry) {
        StateCommand *command = state_commands_take(3);
        if (command) {
            command->kind = STATE_TEXTURE_STAGE_STATE;
            command->stage = 0;
            command->first = D3DTSS_TEXCOORDINDEX;
            command->second = D3DTSS_TCI_CAMERASPACEPOSITION;
            command->next = entry->draw;
            entry->draw = command;
            command++;
            command->kind = STATE_TEXTURE_STAGE_STATE;
            command->stage = 0;
            command->first = D3DTSS_TEXTURETRANSFORMFLAGS;
            command->second = D3DTTFF_COUNT3;
            command->next = entry->draw;
            entry->draw = command;
            command++;
            command->kind = STATE_CALL_WITH_MATERIAL;
            command->stage = STATE_STAGE_MATERIAL;
            command->first = (StateWord)STATE_MATERIAL_CALLBACK(
                texture_matrix_set_from_view);
            command->second = 0;
            command->next = entry->draw;
            entry->draw = command;
            added = entry;
        }
    }
    node->states = added ? added : node->states;
}
