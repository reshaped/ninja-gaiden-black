// water pieces that signals show and hide, and pieces that have their own fog
// or change the map's fog

#include <d3d8types.h>
#include <math.h>
#include "file/pointer_word.h"
#include "camera/water.h"
#include "effect/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/piece/signal.h"
#include "stage/piece/store.h"
#include "stage/stage.h"

// water signals for STG_SUIRO_05
#define WATER_SIGNAL_FIRST 1
#define WATER_SIGNAL_SECOND 2

// return a change's progress, from 0 to 1, after the share t of its steps
typedef float (*EaseFunction)(float t);

// the arches come back to the fog that the change began from
enum FogEase {
    FOG_EASE_LINEAR,
    FOG_EASE_SINE_ARCH,
    FOG_EASE_COSINE_ARCH,
    FOG_EASES
};

struct FogChange {
    short id; // stage ID of the signal that triggers this change
    short key;
    unsigned int steps; // must not be 0, unchecked
    int fog; // the fog it goes toward, in the map's fog file
    FogEase ease;
};

// a PIECE_FOG_CHANGE piece's data
struct FogChanger {
    int relocated;
    int fog; // the fog it changes, in the map's fog file
    unsigned int count;
    // array of count changes. starts as a map data offset
    FogChange *changes;
    FogChange *change; // the one under way, or null
    unsigned int step; // of change
    Fog saved; // the fog as change began
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<FogChanger, 2> fog_changer_record = {
    56,
    {{12, offsetof(FogChanger, changes), sizeof(FogChange), 8},
     {16, offsetof(FogChanger, change)}}};
#endif

void piece_table_fog_apply(int index);
void piece_table_fog_restore(void);
void piece_camera_fog_apply(int slot);
void piece_camera_fog_restore(void);
float ease_linear(float t);
float ease_sine_arch(float t);
float ease_cosine_arch(float t);

EaseFunction fog_change_eases[FOG_EASES] = {
    ease_linear,
    ease_sine_arch,
    ease_cosine_arch,
};

// how far water is moved along its own axes: [1] while the second signal is up,
// and [0] while only the first is
Vector water_offsets[2] = {
#include "stage/piece/signal/water_offsets.inc"
};

// the fog states to be put back after a draw
unsigned int piece_table_fog_kept_density;

unsigned int piece_table_fog_kept_color;

unsigned int piece_camera_fog_kept_density;

unsigned int piece_camera_fog_kept_mode;

unsigned int piece_camera_fog_kept_end;

unsigned int piece_table_fog_kept_end;

unsigned int piece_table_fog_kept_start;

unsigned int piece_camera_fog_kept_color;

unsigned int piece_camera_fog_kept_start;

unsigned int piece_table_fog_kept_mode;

void piece_store_if_used(StagePiece *pieces, int stage_index, int index)
{
    if (pieces[index].used) {
        piece_store(pieces, stage_index, index);
    }
}

void piece_water_start(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_step(pieces, stage_index, index);
}

void piece_water_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    water_surface_step((Stage *)pieces, stage_index, index, *piece->water_key);
}

void piece_water_until_either_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_UNTIL_EITHER;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_until_either_step(pieces, stage_index, index);
}

void piece_water_until_either_step(StagePiece *pieces, int stage_index,
                                   int index)
{
    if (!pieces[index].used || !pieces[index].shown) {
        return;
    }
    StagePiece *piece = &pieces[index];
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_FIRST) ||
        stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        piece->shown = 0;
    } else {
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    }
}

void piece_water_until_second_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_UNTIL_SECOND;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_until_second_step(pieces, stage_index, index);
}

void piece_water_until_second_step(StagePiece *pieces, int stage_index,
                                   int index)
{
    if (!pieces[index].used || !pieces[index].shown) {
        return;
    }
    StagePiece *piece = &pieces[index];
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        piece->shown = 0;
    } else {
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    }
}

void piece_water_while_either_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_WHILE_EITHER;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_while_either_step(pieces, stage_index, index);
}

void piece_water_while_either_step(StagePiece *pieces, int stage_index,
                                   int index)
{
    if (!pieces[index].used) {
        return;
    }
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_FIRST) ||
        stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        pieces[index].shown = 1;
        StagePiece *piece = &pieces[index];
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    } else {
        pieces[index].shown = 0;
    }
}

void piece_water_while_second_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_WHILE_SECOND;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_while_second_step(pieces, stage_index, index);
}

void piece_water_while_second_step(StagePiece *pieces, int stage_index,
                                   int index)
{
    if (!pieces[index].used) {
        return;
    }
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        pieces[index].shown = 1;
        StagePiece *piece = &pieces[index];
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    } else {
        pieces[index].shown = 0;
    }
}

void piece_water_moved_start(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_MOVED;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_moved_step(pieces, stage_index, index);
}

void piece_water_moved_step(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
    // @hack spelling: each arm repeats the full body. one body with a choice of
    // offset is the alternative
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        piece->shown = 1;
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        // @hack spelling: matrix_translate is written out, not called. the
        // first two sums group y and z first, with y's product in parentheses
        float *m = matrix_current.m;
        float y = water_offsets[1].y;
        float z = water_offsets[1].z;
        m[12] = (m[0] * water_offsets[1].x + ((m[4] * y) + m[8] * z)) + m[12];
        m++;
        m[12] = (m[0] * water_offsets[1].x + ((m[4] * y) + m[8] * z)) + m[12];
        m++;
        m[12] = ((m[0] * water_offsets[1].x + m[4] * y) + m[8] * z) + m[12];
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    } else if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_FIRST)) {
        piece->shown = 1;
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        matrix_translate(&water_offsets[0].x);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    } else {
        piece->shown = 0;
    }
}

void piece_water_moved_second_start(StagePiece *pieces, int stage_index,
                                    int index)
{
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    pieces[index].kind = PIECE_WATER_MOVED_SECOND;
    StagePiece *piece = &pieces[index];
    water_surface_materials_set((Stage *)pieces, index, *piece->water_key);
    piece_water_moved_second_step(pieces, stage_index, index);
}

void piece_water_moved_second_step(StagePiece *pieces, int stage_index,
                                   int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
    if (stage_signal_find(STG_SUIRO_05, WATER_SIGNAL_SECOND)) {
        piece->shown = 1;
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        matrix_translate_xyz_in_grouped(water_offsets[1].x, water_offsets[1].y,
                                        water_offsets[1].z, &matrix_current);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        water_surface_step((Stage *)pieces, stage_index, index,
                           *piece->water_key);
    } else {
        piece->shown = 0;
    }
}

void piece_table_fog_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_TABLE_FOG;
    piece_table_fog_step(pieces, stage_index, index);
}

void piece_table_fog_step(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
    int fog = piece->args[0];
    PassStates *states =
        pass_states_find_or_add(&piece->node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: the capacity check covers one of three commands. with
    // one or two slots left the writes overrun the pool into PassStates
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(piece_table_fog_apply), fog);
    command++;
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_FOGENABLE, TRUE);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(piece_table_fog_restore), fog);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// save the current fog and apply the indexed map fog if present
//
// @hack link: duplicate stage_fog_apply with separate saved states
void piece_table_fog_apply(int index)
{
    if (!map_sections[MAP_SECTION_FOG]) {
        return;
    }
    Fog *fog = &((FogFile *)map_sections[MAP_SECTION_FOG])->fogs[index];
    render_state_get(D3DRS_FOGTABLEMODE, &piece_table_fog_kept_mode);
    render_state_get(D3DRS_FOGCOLOR, &piece_table_fog_kept_color);
    render_state_get(D3DRS_FOGSTART, &piece_table_fog_kept_start);
    render_state_get(D3DRS_FOGEND, &piece_table_fog_kept_end);
    render_state_get(D3DRS_FOGDENSITY, &piece_table_fog_kept_density);
    fog_states_set(fog);
}

// @hack link: this counterpart to piece_table_fog_apply duplicates
// stage_fog_restore rather than queuing it directly
void piece_table_fog_restore(void)
{
    if (!map_sections[MAP_SECTION_FOG]) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE,
                                   piece_table_fog_kept_mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, piece_table_fog_kept_color);
    render_state_set_cached_inline(D3DRS_FOGSTART, piece_table_fog_kept_start);
    render_state_set_cached_inline(D3DRS_FOGEND, piece_table_fog_kept_end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY,
                                   piece_table_fog_kept_density);
}

// in args[1], disable stencil testing on all mesh materials
#define CAMERA_FOG_STENCIL_OFF 1

void piece_camera_fog_start(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_CAMERA_FOG;
    if (stage->pieces[index].args[1] == CAMERA_FOG_STENCIL_OFF) {
        int mesh_index = piece->mesh;
        Mesh *mesh = model_file_mesh(stage->model->file, mesh_index);
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            Material *material = model_file_mesh(stage->model->file, mesh_index)
                                     ->parts[i]
                                     .material;
            material->stencil_enable = 0;
            material->stencil_ref = 0;
        }
    }
    piece_camera_fog_step(stage->pieces, stage_index, index);
}

void piece_camera_fog_step(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
    int slot = piece->args[0];
    PassStates *states =
        pass_states_find_or_add(&piece->node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: the pool check covers just one command. with one slot left
    // the second command overwrites the first PassStates
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(piece_camera_fog_apply), slot);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(piece_camera_fog_restore),
                       slot);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// save the current fog and apply the camera's water fog for this slot if set
void piece_camera_fog_apply(int slot)
{
    render_state_get(D3DRS_FOGTABLEMODE, &piece_camera_fog_kept_mode);
    render_state_get(D3DRS_FOGCOLOR, &piece_camera_fog_kept_color);
    render_state_get(D3DRS_FOGSTART, &piece_camera_fog_kept_start);
    render_state_get(D3DRS_FOGEND, &piece_camera_fog_kept_end);
    render_state_get(D3DRS_FOGDENSITY, &piece_camera_fog_kept_density);
    Fog *fog = camera_water_fog(slot);
    if (!fog) {
        return;
    }
    fog_states_set(fog);
}

void piece_camera_fog_restore(void)
{
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE,
                                   piece_camera_fog_kept_mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, piece_camera_fog_kept_color);
    render_state_set_cached_inline(D3DRS_FOGSTART, piece_camera_fog_kept_start);
    render_state_set_cached_inline(D3DRS_FOGEND, piece_camera_fog_kept_end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY,
                                   piece_camera_fog_kept_density);
}

void piece_fog_change_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_FOG_CHANGE;
#ifdef NGB_ARM64
    piece->fog_changer =
        ngb::bind_record<fog_changer_record>((Pack *)map_file, piece->data);
#endif
    FogChanger *changer = piece->fog_changer;
    if (!changer->relocated) {
        changer->changes =
            (FogChange *)((char *)changer->changes + map_file_base());
        changer->change = 0;
        changer->relocated = 1;
    }
}

void piece_fog_change_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    FogFile *file = (FogFile *)map_sections[MAP_SECTION_FOG];
    if (!piece->used) {
        return;
    }
    if (world_paused) {
        return;
    }
    if (!file || !file->fogs) {
        return;
    }
    FogChanger *changer = piece->fog_changer;
    if (changer->change) {
        changer->step++;
        float done = (float)changer->step / (float)changer->change->steps;
        float t = fog_change_eases[changer->change->ease](done);
        Fog *goal = &file->fogs[changer->change->fog];
        Fog *fog = &file->fogs[changer->fog];
        for (int i = 0; i < 3; i++) {
            fog->color[i] =
                lerp_weighted(changer->saved.color[i], goal->color[i], t);
        }
        fog->start = lerp_weighted(changer->saved.start, goal->start, t);
        fog->end = lerp_weighted(changer->saved.end, goal->end, t);
        if (changer->step == changer->change->steps) {
            stage_signal_clear(changer->change->id, changer->change->key);
            changer->change = 0;
            changer->step = 0;
        }
        return;
    }
    for (unsigned int i = 0; i < changer->count; i++) {
        FogChange *candidate = &changer->changes[i];
        if (stage_signal_find(candidate->id, candidate->key)) {
            changer->change = candidate;
            changer->step = 0;
            changer->saved = file->fogs[changer->fog];
            return;
        }
    }
}

float ease_linear(float t)
{
    return t;
}

float ease_sine_arch(float t)
{
    return sin(t * HALF_TURN_RADIANS);
}

float ease_cosine_arch(float t)
{
    return 1.0F - (cos(t * TURN_RADIANS) + 1.0F) * 0.5F;
}
