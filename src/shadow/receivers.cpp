#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include "camera/view.h"
#include "d3d8/device.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "model/node_command.h"
#include "object/object.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/stencil.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "shadow/volume.h"
#include "stage/stage.h"
#include "unit/part.h"
#include "unit/unit.h"

// the receivers' vertex shader constants. a matrix goes in transposed, a
// constant for each of its columns
#define MATRIX_CONSTANTS 4
#define RECEIVER_CONSTANT_CAMERA 0x60 // onto the screen
#define RECEIVER_CONSTANT_TEXELS 0x64 // onto the buffer's texels
// world matrices for blended vertices. other runs use the two matrices above
#define RECEIVER_CONSTANT_WORLDS 0x68
// how far a point is lifted along its normal, or an offset added to a point
// without one. a blended run takes its last weight from x, which is 1
#define RECEIVER_CONSTANT_LIFT 0x74
// direction to the buffer's light in receiver space
#define RECEIVER_CONSTANT_LIGHT 0x75
// how much further a point goes along a normal facing away from the light
#define RECEIVER_CONSTANT_LIFT_AWAY 0x76

void focus_receivers_queue(void);
void caster_receivers_queue(void);
void focus_receiver_states(const VertexRun *run);
void caster_receiver_states(const VertexRun *run);
void receiver_states_restore(int argument);
void receiver_buffer_set(int buffer);
void receiver_light_set(const Matrix *matrix);

// put item first in group->draw, as a STATE_CALL of function with argument
static inline void state_command_call_add(PassStates *group, StateCommand *item,
                                          StateCommandCall function,
                                          StateWord argument)
{
    item->kind = STATE_CALL;
    item->stage = STATE_STAGE_NONE;
    item->first = (StateWord)function;
    item->second = argument;
    item->next = group->draw;
    group->draw = item;
}

// the focus buffer's receivers' RECEIVER_CONSTANT_LIFT, with normals and
// without, and RECEIVER_CONSTANT_LIFT_AWAY
float focus_lift_normals[4] = {
#include "shadow/receivers/focus_lift_normals.inc"
};
float focus_lift_no_normals[4] = {
#include "shadow/receivers/focus_lift_no_normals.inc"
};
float focus_lift_away[4] = {
#include "shadow/receivers/focus_lift_away.inc"
};

// the focus buffer's level in red, green and blue, made from shadow_fade_level
// at each draw
float focus_pixel_level[4] = {
#include "shadow/receivers/focus_pixel_level.inc"
};

// RECEIVER_PIXEL_SHADED and RECEIVER_PIXEL_LIT
float receiver_pixel_shaded[4] = {
#include "shadow/receivers/receiver_pixel_shaded.inc"
};
float receiver_pixel_lit[4] = {
#include "shadow/receivers/receiver_pixel_lit.inc"
};

float unread_42d31c[4] = {
#include "shadow/receivers/unread_42d31c.inc"
};

ModelNode *unit_shadow_receivers[UNITS][UNIT_RECEIVER_MESHES][SHADOW_BUFFERS];

// the buffer of the receiver part that drew last
int receiver_buffer;

ModelNode *stage_shadow_receivers[STAGES][STAGE_PIECES][SHADOW_BUFFERS];

// all callers select the draw's matrices instead of the buffer's transposed
// copies
int receiver_draw_matrices_used = 0;

D3DXMATRIX world_2_transposed;

// the matrices made for each draw. a caster's run of D3DFVF_XYZ takes
// caster_world_view_projection_transposed, and a blended one
// camera_view_projection_transposed with the device's worlds
D3DXMATRIX focus_world_view_projection_transposed;

D3DXMATRIX world_1_transposed;

D3DXMATRIX caster_world_view_projection_transposed;

D3DXMATRIX focus_draw_texture_transposed;

D3DXMATRIX camera_view_projection_transposed;

D3DXMATRIX caster_draw_texture_transposed;

D3DXMATRIX world_transposed;

void stage_shadow_receivers_take(Stage *stage)
{
    int index = stage - stages;
    for (unsigned int i = 0; i < stage->count; i++) {
        StagePiece *piece = &stage->pieces[i];
        if (!piece->used) {
            continue;
        }
        for (int buffer = 0; buffer < SHADOW_BUFFERS; buffer++) {
            ModelNode *node = model_node_add(stage->model, piece->mesh);
            stage_shadow_receivers[index][i][buffer] = node;
            if (node && node->morphs) {
                morphs_clear(node->morphs);
                node->morphs = 0;
            }
        }
    }
}

void stage_shadow_receivers_release(Stage *stage)
{
    int index = stage - stages;
    for (unsigned int i = 0; i < stage->count; i++) {
        for (int buffer = 0; buffer < SHADOW_BUFFERS; buffer++) {
            ModelNode **receiver = &stage_shadow_receivers[index][i][buffer];
            if (*receiver) {
                model_node_remove(stage->model, *receiver);
                *receiver = 0;
            }
        }
    }
}

void unit_shadow_receivers_take(int index, int all)
{
    Unit *unit = &units[index];
    Model *model = unit->model;
    int count;
    int extra_count;
    int extra_first;
    if (unit->family == UNIT_CHARACTER) {
        count = model_file_info(model->file)->part_count;
        extra_count = model_file_info(model->file)->extra_mesh_count;
        extra_first = model_file_info(model->file)->extra_mesh_first;
    } else {
        count = unit_part_count(unit);
    }
    if (unit->family != UNIT_CHARACTER) {
        for (int i = 0; i < count; i++) {
            unit_shadow_receivers[index][i][SHADOW_BUFFER_CASTER] =
                model_node_add(model, unit->part_entries[i]);
        }
    } else {
        for (int i = 0; i < count; i++) {
            unit_shadow_receivers[index][i][SHADOW_BUFFER_CASTER] =
                model_node_add(model, i);
        }
        for (int i = 0; i < extra_count; i++) {
            unit_shadow_receivers[index][count + i][SHADOW_BUFFER_CASTER] =
                model_node_add(model, extra_first + i);
        }
    }
    if (unit->family == UNIT_OBJECT || all) {
        for (int i = 0; i < count; i++) {
            if (unit->part_nodes[i]) {
                unit_shadow_receivers[index][i][SHADOW_BUFFER_FOCUS] =
                    model_node_add(model, unit->part_entries[i]);
            }
        }
    }
}

void unit_shadow_receivers_release(int index, int release)
{
    Model *model = units[index].model;
    if (release) {
        for (int i = 0; i < UNIT_RECEIVER_MESHES; i++) {
            for (int buffer = 0; buffer < SHADOW_BUFFERS; buffer++) {
                ModelNode **receiver = &unit_shadow_receivers[index][i][buffer];
                if (*receiver) {
                    model_node_remove(model, *receiver);
                    *receiver = 0;
                }
            }
        }
    } else {
        for (int i = 0; i < UNIT_RECEIVER_MESHES; i++) {
            for (int buffer = 0; buffer < SHADOW_BUFFERS; buffer++) {
                unit_shadow_receivers[index][i][buffer] = 0;
            }
        }
    }
}

void shadow_receivers_queue(void)
{
    if (steps_left().count) {
        return;
    }
    if (units[focus_unit].shown && units[focus_unit].alpha > 0.0F &&
        units[focus_unit].casts_shadow && focus_receivers_enabled &&
        shadow_load_level < 0) {
        focus_receivers_queue();
    }
    if (shadow_casters_on) {
        caster_receivers_queue();
    }
    focus_receivers_enabled = 1;
    player_shadow_volumes_on = 0;
}

void focus_receivers_queue(void)
{
    if (focus_shadow_off) {
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        if (unit->family == UNIT_OBJECT && !object_receives_shadows(i)) {
            continue;
        }
        for (int part = 0; part < UNIT_PARTS; part++) {
            if (!unit->shown) {
                continue;
            }
            ModelNode *node =
                unit_shadow_receivers[i][part][SHADOW_BUFFER_FOCUS];
            if (!node) {
                continue;
            }
            if (!unit->part_used[part]) {
                continue;
            }
            node->states = 0;
            node->mesh_index = unit->part_nodes[part]->mesh_index;
            node->matrix = unit->part_nodes[part]->matrix;
            node->alpha = RECEIVER_ALPHA;
            shadow_receiver_queue(node, unit->model, 0, SHADOW_BUFFER_FOCUS);
        }
    }
    for (int s = 0; s < STAGES; s++) {
        Stage *stage = &stages[s];
        if (stage->used != 1) {
            continue;
        }
        for (int i = 0; i < stage->count; i++) {
            StagePiece *piece = &stage->pieces[i];
            if (!piece->used || !piece->shown) {
                continue;
            }
            if (!piece->node || !piece->node->shown) {
                continue;
            }
            ModelNode *node = stage_shadow_receivers[s][i][SHADOW_BUFFER_FOCUS];
            if (!node) {
                continue;
            }
            if (!shadow_rule_allows(SHADOW_BUFFER_FOCUS, stage->id,
                                    node->mesh_index)) {
                continue;
            }
            node->states = 0;
            node->matrix = piece->node->matrix;
            node->alpha = RECEIVER_ALPHA;
            shadow_receiver_queue(node, stage->model, 1, SHADOW_BUFFER_FOCUS);
        }
    }
}

void caster_receivers_queue(void)
{
    if (shadow_receive_flags & SHADOW_RECEIVE_UNITS) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_NO_FAMILY) {
                continue;
            }
            if (caster_unit_filter && !caster_unit_filter(unit)) {
                continue;
            }
            if (unit->family == UNIT_OBJECT) {
                if (!unit->shown) {
                    continue;
                }
                if (!object_receives_shadows(i)) {
                    continue;
                }
                for (int part = 0; part < UNIT_PARTS; part++) {
                    ModelNode *node =
                        unit_shadow_receivers[i][part][SHADOW_BUFFER_CASTER];
                    if (node && unit->part_used[part]) {
                        node->states = 0;
                        node->mesh_index = unit->part_nodes[part]->mesh_index;
                        node->matrix = unit->part_nodes[part]->matrix;
                        node->alpha = RECEIVER_ALPHA;
                        shadow_receiver_queue(node, unit->model, 0,
                                              SHADOW_BUFFER_CASTER);
                    }
                }
            } else if (unit->family == UNIT_ITEM) {
                if (!unit->shown) {
                    continue;
                }
                if (!unit->model) {
                    continue;
                }
                // drawn is the model's node of each part queued, in turn
                ModelNode *drawn = unit->model->nodes.first;
                for (int part = 0; part < UNIT_PARTS; part++) {
                    ModelNode *node =
                        unit_shadow_receivers[i][part][SHADOW_BUFFER_CASTER];
                    if (node && unit->part_used[part]) {
                        node->states = 0;
                        node->mesh_index = drawn->mesh_index;
                        node->matrix = drawn->matrix;
                        node->alpha = RECEIVER_ALPHA;
                        shadow_receiver_queue(node, unit->model, 0,
                                              SHADOW_BUFFER_CASTER);
                        drawn = drawn->first_of_next_mesh;
                    }
                }
            } else {
                if (!unit->shown) {
                    continue;
                }
                if (!unit->model) {
                    continue;
                }
                int count = model_file_info(unit->model->file)->mesh_count;
                int part_count = model_file_info(unit->model->file)->part_count;
                int extra_first =
                    model_file_info(unit->model->file)->extra_mesh_first;
                // drawn is the model's node of each mesh, in turn
                ModelNode *drawn = unit->model->nodes.first;
                for (int mesh = 0; mesh < count; mesh++) {
                    int kind = model_file_mesh(unit->model->file, mesh)->kind;
                    if (kind == MESH_KIND_PLACED_PART) {
                        ModelNode *node =
                            unit_shadow_receivers[i][mesh]
                                                 [SHADOW_BUFFER_CASTER];
                        if (node && unit->part_used[mesh]) {
                            node->states = 0;
                            node->mesh_index = drawn->mesh_index;
                            node->matrix = drawn->matrix;
                            node->alpha = RECEIVER_ALPHA;
                            shadow_receiver_queue(node, unit->model, 0,
                                                  SHADOW_BUFFER_CASTER);
                        }
                    } else if (kind == MESH_KIND_JOINT) {
                        // unit_shadow_receivers_take places extra meshes after
                        // the parts
                        ModelNode *node =
                            unit_shadow_receivers[i][part_count + mesh -
                                                     extra_first]
                                                 [SHADOW_BUFFER_CASTER];
                        if (node) {
                            node->states = 0;
                            node->mesh_index = drawn->mesh_index;
                            node->matrix = drawn->matrix;
                            node->alpha = RECEIVER_ALPHA;
                            matrix_load_at(&unit->matrices[0], unit->position);
                            node_joint_place(unit, node, node->alpha);
                            shadow_receiver_queue(node, unit->model, 0,
                                                  SHADOW_BUFFER_CASTER);
                        }
                    }
                    drawn = drawn->first_of_next_mesh;
                }
            }
        }
    }
    if (shadow_receive_flags & SHADOW_RECEIVE_STAGES) {
        for (int s = 0; s < STAGES; s++) {
            Stage *stage = &stages[s];
            if (stage->used != 1) {
                continue;
            }
            for (int i = 0; i < stage->count; i++) {
                StagePiece *piece = &stage->pieces[i];
                if (!piece->used || !piece->shown) {
                    continue;
                }
                if (!piece->node || !piece->node->shown) {
                    continue;
                }
                ModelNode *node =
                    stage_shadow_receivers[s][i][SHADOW_BUFFER_CASTER];
                if (!node) {
                    continue;
                }
                if (!shadow_rule_allows(SHADOW_BUFFER_CASTER, stage->id,
                                        node->mesh_index)) {
                    continue;
                }
                node->states = 0;
                node->matrix = piece->node->matrix;
                node->alpha = RECEIVER_ALPHA;
                shadow_receiver_queue(node, stage->model, 1,
                                      SHADOW_BUFFER_CASTER);
            }
        }
    }
}

// set the buffer and light once per mesh, then queue each visible part
// with its own material state
#define RECEIVER_PARTS_QUEUE()                                                 \
    {                                                                          \
        int started = 0;                                                       \
        MeshPart *part = mesh->parts;                                          \
        for (i = 0; i < mesh->part_count; part++, i++) {                       \
            if (!(part->material->stencil_ref & STENCIL_SHADOW_BITS)) {        \
                continue;                                                      \
            }                                                                  \
            if (!part->material->z_write) {                                    \
                continue;                                                      \
            }                                                                  \
            if (!shadow_view_has_sphere(node->matrix, view, &part->sphere)) {  \
                continue;                                                      \
            }                                                                  \
            if (!started) {                                                    \
                /* @bug memory: state_commands_take(0) checks for one slot     \
                 * but this writes two commands. with one slot left, the       \
                 * second write runs past the pool */                          \
                StateCommand *item = state_commands_take(0);                   \
                if (!item) {                                                   \
                    return;                                                    \
                }                                                              \
                PassStates *group =                                            \
                    pass_states_find_or_add(&node->states, PASS_STATES_MESH);  \
                if (!group) {                                                  \
                    return;                                                    \
                }                                                              \
                state_command_call_add(                                        \
                    group, item, STATE_CALLBACK(receiver_buffer_set), buffer); \
                item++;                                                        \
                /* @bug logic: receiver_light_set runs first because each      \
                 * command goes at the head. on a buffer change it uses the    \
                 * old light before receiver_buffer_set selects the new one */ \
                state_command_call_add(group, item,                            \
                                       STATE_CALLBACK(receiver_light_set),     \
                                       (StateWord)node->matrix);               \
                item++;                                                        \
                state_command_count = item - state_commands;                   \
                if (state_command_count >= STATE_COMMANDS) {                   \
                    return;                                                    \
                }                                                              \
                started = 1;                                                   \
            }                                                                  \
            /* @bug logic: returning here skips the restore after the          \
             * loop. parts already queued leave depth writes off and           \
             * their other render states in effect */                          \
            StateCommand *item = state_commands_take(0);                       \
            if (!item) {                                                       \
                return;                                                        \
            }                                                                  \
            PassStates *group = pass_states_find_or_add(&node->states, i);     \
            if (!group) {                                                      \
                return;                                                        \
            }                                                                  \
            state_command_call_add(group, item, setters[buffer],               \
                                   (StateWord)part->material->run);            \
            receiver_index_count += part->material->index_bytes >> 1;          \
            item++;                                                            \
            state_command_count = item - state_commands;                       \
            if (state_command_count >= STATE_COMMANDS) {                       \
                return;                                                        \
            }                                                                  \
            queued |= 1;                                                       \
            DrawItem draw;                                                     \
            int bucket;                                                        \
            if (node_part_item_make(model, node, &draw, &bucket, i)) {         \
                draw.key.order = node->mesh_index + SHADOW_RECEIVER_ORDER;     \
                draw_queue_add(DRAW_GROUP_FRAME, &draw, DRAW_MIDDLE);          \
            }                                                                  \
        }                                                                      \
    }

void shadow_receiver_queue(ModelNode *node, Model *model, int from_stage,
                           int buffer)
{
    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
    ShadowView *views[SHADOW_BUFFERS] = {&focus_view, &caster_view};
    StateCommandCall setters[SHADOW_BUFFERS] = {
        STATE_CALLBACK(focus_receiver_states),
        STATE_CALLBACK(caster_receiver_states)};
    ShadowView *view = views[buffer];
    if (!shadow_view_has_sphere(node->matrix, view, &mesh->sphere)) {
        return;
    }
    int queued = 0;
    unsigned int i;
    // @hack link: duplicate the walk in both arms of the from_stage test,
    // although one copy is enough. the test keeps callers passing from_stage
    if (from_stage) {
        RECEIVER_PARTS_QUEUE()
    } else {
        RECEIVER_PARTS_QUEUE()
    }
    if (queued) {
        PassStates *group =
            pass_states_find_or_add(&node->states, PASS_STATES_MESH);
        if (!group) {
            return;
        }
        StateCommand *item = &state_commands[state_command_count];
        if (++state_command_count >= STATE_COMMANDS) {
            return;
        }
        item->next = 0;
        item->kind = STATE_CALL;
        item->stage = STATE_STAGE_NONE;
        item->first = (StateWord)STATE_CALLBACK(receiver_states_restore);
        item->second = 0;
        item->next = group->after;
        group->after = item;
    }
}

#define FOCUS_RECEIVER_DEPTH_BIAS 3

// for a run without texture coordinates it only turns both shaders off
void focus_states_set(const VertexRun *run)
{
    unsigned int fvf = run->vertex_shader;
    VertexShaderHandle shader;
    unsigned int address;
    if (fvf & D3DFVF_NORMAL) {
        if (fvf & D3DFVF_DIFFUSE) {
            if (!(fvf & D3DFVF_TEXCOUNT_MASK)) {
                vertex_shader_set_cached_inline(0);
                pixel_shader_set_cached(0);
                return;
            }
            shader = shadow_vertex_shaders[RECEIVER_SHADER_NORMAL_DIFFUSE];
            address = shadow_program_slots[RECEIVER_SHADER_NORMAL_DIFFUSE];
        } else {
            if (!(fvf & D3DFVF_TEXCOUNT_MASK)) {
                vertex_shader_set_cached_inline(0);
                pixel_shader_set_cached(0);
                return;
            }
            shader = shadow_vertex_shaders[RECEIVER_SHADER_NORMAL];
            address = shadow_program_slots[RECEIVER_SHADER_NORMAL];
        }
        D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIFT,
                                           focus_lift_normals);
        D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIFT_AWAY,
                                           focus_lift_away);
    } else if (fvf & D3DFVF_TEXCOUNT_MASK) {
        shader = shadow_vertex_shaders[RECEIVER_SHADER_DIFFUSE];
        address = shadow_program_slots[RECEIVER_SHADER_DIFFUSE];
        D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIFT,
                                           focus_lift_no_normals);
    } else {
        vertex_shader_set_cached_inline(0);
        pixel_shader_set_cached(0);
        return;
    }
    render_state_set_cached_inline(D3DRS_SHADOWFUNC, D3DCMP_GREATEREQUAL);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_INVSRCCOLOR);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    render_state_set_cached_inline(D3DRS_ZBIAS, FOCUS_RECEIVER_DEPTH_BIAS);
    texture_set_cached(0, focus_shadow_texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_BORDER);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_BORDER);
    texture_stage_state_set_cached_inline(0, D3DTSS_BORDERCOLOR, 0xffffffff);
    D3DDevice_SelectVertexShader(shader, address);
    pixel_shader_set_cached(shadow_pixel_shader);
    if (receiver_draw_matrices_used) {
        D3DDevice_SetVertexShaderConstant4(
            RECEIVER_CONSTANT_CAMERA, focus_world_view_projection_transposed.m);
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_TEXELS,
                                           focus_draw_texture_transposed.m);
    } else {
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_CAMERA,
                                           focus_to_screen_transposed.m);
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_TEXELS,
                                           focus_texture_transposed.m);
    }
    float level =
        (1.0F - focus_pixel_floor) * shadow_fade_level + focus_pixel_floor;
    focus_pixel_level[0] = focus_pixel_level[1] = focus_pixel_level[2] = level;
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_LEVEL, focus_pixel_level,
                                     1);
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_SHADED,
                                     receiver_pixel_shaded, 1);
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_LIT, receiver_pixel_lit, 1);
}

void focus_receiver_states(const VertexRun *run)
{
    receiver_draw_matrices_used = 1;
    focus_states_set(run);
    receiver_draw_matrices_used = 0;
}

static __forceinline void caster_vertex_constants_set(unsigned int fvf)
{
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ:
        if (receiver_draw_matrices_used) {
            D3DDevice_SetVertexShaderConstant4(
                RECEIVER_CONSTANT_CAMERA,
                caster_world_view_projection_transposed.m);
            D3DDevice_SetVertexShaderConstant4(
                RECEIVER_CONSTANT_TEXELS, caster_draw_texture_transposed.m);
        } else {
            D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_CAMERA,
                                               caster_to_screen_transposed.m);
            D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_TEXELS,
                                               caster_texture_transposed.m);
        }
        break;
    case D3DFVF_XYZB1: {
        Vector one = {1.0F, 1.0F, 1.0F, 1.0F};
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_WORLDS,
                                           world_transposed.m);
        D3DDevice_SetVertexShaderConstant4(
            RECEIVER_CONSTANT_WORLDS + MATRIX_CONSTANTS, world_1_transposed.m);
        // @bug memory: this path and D3DFVF_XYZB2 load four constants from one
        // four-float vector. the final three come from adjacent stack memory.
        // blended shaders ignore them. receiver_light_set restores
        // RECEIVER_CONSTANT_LIGHT for the next part, but no caster run sets
        // RECEIVER_CONSTANT_LIFT_AWAY again. a later one with normals reads it
        // if it isn't blended
#ifdef NGB_ARM64
        // only the lift vector exists, so load no more. a later run that reads
        // RECEIVER_CONSTANT_LIFT_AWAY gets the value already set, not the
        // xbox's stack memory
        D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIFT, &one.x);
#else
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_LIFT, &one.x);
#endif
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_CAMERA,
                                           camera_view_projection_transposed.m);
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_TEXELS,
                                           caster_draw_texture_transposed.m);
        break;
    }
    case D3DFVF_XYZB2: {
        Vector one = {1.0F, 1.0F, 1.0F, 1.0F};
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_WORLDS,
                                           world_transposed.m);
        D3DDevice_SetVertexShaderConstant4(
            RECEIVER_CONSTANT_WORLDS + MATRIX_CONSTANTS, world_1_transposed.m);
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_WORLDS +
                                               2 * MATRIX_CONSTANTS,
                                           world_2_transposed.m);
#ifdef NGB_ARM64
        // only the lift vector exists, so load no more. a later run that reads
        // RECEIVER_CONSTANT_LIFT_AWAY gets the value already set, not the
        // xbox's stack memory
        D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIFT, &one.x);
#else
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_LIFT, &one.x);
#endif
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_CAMERA,
                                           camera_view_projection_transposed.m);
        D3DDevice_SetVertexShaderConstant4(RECEIVER_CONSTANT_TEXELS,
                                           caster_draw_texture_transposed.m);
        break;
    }
    }
}

#define CASTER_RECEIVER_DEPTH_BIAS 4

// @bug uninitialized: a run that isn't blended is given no
// RECEIVER_CONSTANT_LIFT or RECEIVER_CONSTANT_LIFT_AWAY. it is moved by
// whatever an earlier draw left there
void caster_states_set(const VertexRun *run)
{
    unsigned int fvf = run->vertex_shader;
    VertexShaderHandle shader;
    unsigned int address;
    // @hack spelling: D3DFVF_TEXCOUNT_MASK tested in each arm, as in
    // focus_states_set
    if (fvf & D3DFVF_NORMAL) {
        if (fvf & D3DFVF_DIFFUSE) {
            if (!(fvf & D3DFVF_TEXCOUNT_MASK)) {
                vertex_shader_set_cached_inline(0);
                pixel_shader_set_cached(0);
                return;
            }
            shader = shadow_vertex_shaders[RECEIVER_SHADER_NORMAL_DIFFUSE];
            address = shadow_program_slots[RECEIVER_SHADER_NORMAL_DIFFUSE];
        } else {
            if (!(fvf & D3DFVF_TEXCOUNT_MASK)) {
                vertex_shader_set_cached_inline(0);
                pixel_shader_set_cached(0);
                return;
            }
            switch (fvf & D3DFVF_POSITION_MASK) {
            case D3DFVF_XYZ:
                shader = shadow_vertex_shaders[RECEIVER_SHADER_NORMAL];
                address = shadow_program_slots[RECEIVER_SHADER_NORMAL];
                break;
            case D3DFVF_XYZB1:
                shader = shadow_vertex_shaders[RECEIVER_SHADER_BLEND_1];
                address = shadow_program_slots[RECEIVER_SHADER_BLEND_1];
                break;
            case D3DFVF_XYZB2:
                shader = shadow_vertex_shaders[RECEIVER_SHADER_BLEND_2];
                address = shadow_program_slots[RECEIVER_SHADER_BLEND_2];
                break;
            default:
                shader = shadow_vertex_shaders[RECEIVER_SHADER_NORMAL];
                address = shadow_program_slots[RECEIVER_SHADER_NORMAL];
                break;
            }
        }
    } else if (fvf & D3DFVF_TEXCOUNT_MASK) {
        shader = shadow_vertex_shaders[RECEIVER_SHADER_DIFFUSE];
        address = shadow_program_slots[RECEIVER_SHADER_DIFFUSE];
    } else {
        vertex_shader_set_cached_inline(0);
        pixel_shader_set_cached(0);
        return;
    }
    render_state_set_cached_inline(D3DRS_SHADOWFUNC, D3DCMP_GREATEREQUAL);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_INVSRCCOLOR);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    render_state_set_cached_inline(D3DRS_ZBIAS, CASTER_RECEIVER_DEPTH_BIAS);
    texture_set_cached(0, caster_shadow_texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_BORDER);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_BORDER);
    texture_stage_state_set_cached_inline(0, D3DTSS_BORDERCOLOR, 0xffffffff);
    D3DDevice_SelectVertexShader(shader, address);
    pixel_shader_set_cached(shadow_pixel_shader);
    caster_vertex_constants_set(fvf);
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_LEVEL, caster_pixel_level,
                                     1);
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_SHADED,
                                     receiver_pixel_shaded, 1);
    D3DDevice_SetPixelShaderConstant(RECEIVER_PIXEL_LIT, receiver_pixel_lit, 1);
}

void caster_receiver_states(const VertexRun *run)
{
    __declspec(align(16)) Matrix world = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix view_world;
    switch (run->vertex_shader & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ:
        D3DXMatrixMultiply(&view_world, &world, &camera_matrices.view);
        D3DXMatrixMultiply(&caster_world_view_projection_transposed,
                           &view_world, &camera_matrices.projection);
        D3DXMatrixTranspose(&caster_world_view_projection_transposed,
                            &caster_world_view_projection_transposed);
        D3DXMatrixMultiply(&caster_draw_texture_transposed, &world,
                           &caster_texture_matrix);
        D3DXMatrixTranspose(&caster_draw_texture_transposed,
                            &caster_draw_texture_transposed);
        break;
    case D3DFVF_XYZB1: {
        // @hack redundant: here and for D3DFVF_XYZB2, the code copies each
        // world matrix through a cast, then transposes it in place. transposing
        // straight from the device matrix drops the copy
        *(D3DMATRIX *)&world_transposed = D3D__pDevice->transforms[D3DTS_WORLD];
        *(D3DMATRIX *)&world_1_transposed =
            D3D__pDevice->transforms[D3DTS_WORLD + 1];
        D3DXMatrixTranspose(&world_transposed, &world_transposed);
        D3DXMatrixTranspose(&world_1_transposed, &world_1_transposed);
        D3DXMatrixMultiply(&camera_view_projection_transposed,
                           &camera_matrices.view, &camera_matrices.projection);
        D3DXMatrixTranspose(&camera_view_projection_transposed,
                            &camera_view_projection_transposed);
        D3DXMatrixTranspose(&caster_draw_texture_transposed,
                            &caster_texture_matrix);
        break;
    }
    case D3DFVF_XYZB2: {
        *(D3DMATRIX *)&world_transposed = D3D__pDevice->transforms[D3DTS_WORLD];
        *(D3DMATRIX *)&world_1_transposed =
            D3D__pDevice->transforms[D3DTS_WORLD + 1];
        *(D3DMATRIX *)&world_2_transposed =
            D3D__pDevice->transforms[D3DTS_WORLD + 2];
        D3DXMatrixTranspose(&world_transposed, &world_transposed);
        D3DXMatrixTranspose(&world_1_transposed, &world_1_transposed);
        D3DXMatrixTranspose(&world_2_transposed, &world_2_transposed);
        D3DXMatrixMultiply(&camera_view_projection_transposed,
                           &camera_matrices.view, &camera_matrices.projection);
        D3DXMatrixTranspose(&camera_view_projection_transposed,
                            &camera_view_projection_transposed);
        D3DXMatrixTranspose(&caster_draw_texture_transposed,
                            &caster_texture_matrix);
        break;
    }
    }
    receiver_draw_matrices_used = 1;
    caster_states_set(run);
    receiver_draw_matrices_used = 0;
}

// reset render states to fixed defaults. leave the stage 0 border colour
// unchanged
void receiver_states_restore(int argument)
{
    vertex_shader_set_cached_inline(0);
    pixel_shader_set_cached(0);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_SHADOWFUNC, D3DCMP_NEVER);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_ZBIAS, 0);
}

void receiver_buffer_set(int buffer)
{
    receiver_buffer = buffer;
}

// matrix is the receiver's
void receiver_light_set(const Matrix *matrix)
{
    __declspec(align(16)) Vector direction;
    __declspec(align(16)) Matrix world;
    __declspec(align(16)) Matrix view_world;
    matrix_push(matrix);
    matrix_invert_rigid();
    if (receiver_buffer == SHADOW_BUFFER_FOCUS) {
        matrix_transform_direction(&matrix_current, &direction.x,
                                   &focus_light_direction.x);
    } else {
        matrix_transform_direction(&matrix_current, &direction.x,
                                   &caster_light_direction.x);
    }
    matrix_pop(1);
    vector_normalize(&direction, &direction);
    D3DDevice_SetVertexShaderConstant1(RECEIVER_CONSTANT_LIGHT, &direction.x);
    world = *state_cache.transforms[D3DTS_WORLD];
    D3DXMatrixMultiply(&view_world, &world, &camera_matrices.view);
    D3DXMatrixMultiply(&focus_world_view_projection_transposed, &view_world,
                       &camera_matrices.projection);
    D3DXMatrixTranspose(&focus_world_view_projection_transposed,
                        &focus_world_view_projection_transposed);
    D3DXMatrixMultiply(&focus_draw_texture_transposed, &world,
                       &focus_texture_matrix);
    D3DXMatrixTranspose(&focus_draw_texture_transposed,
                        &focus_draw_texture_transposed);
}

// @hack link: taking both function addresses keeps run on the stack as expected
// by the callers. the pointers themselves are unused
void *focus_states_set_taker = (void *)focus_states_set;
void *caster_states_set_taker = (void *)caster_states_set;
