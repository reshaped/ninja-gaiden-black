// the pieces that follow STG_YASIK_99's tint (stage/piece/tint.h)

#include "math/matrix.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/mesh_pass.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/tint.h"
#include "stage/stage.h"

// a crossfading piece's data
struct TextureCycle {
    int meshes[3]; // whose textures go with each of the tint's colours
};

// as each part draws, blend texture stage 1 over stage 0 by the alpha of the
// tint's texture_factor. before a blend shows, stage 1 is off. its arguments
// stay as the part's material set them
void tint_crossfade_set(const PieceTint *tint)
{
    unsigned int factor = tint->texture_factor;
    if (factor == PIECE_TINT_WHITE) {
        texture_set_cached(1, 0);
        texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        return;
    }
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP,
                                          D3DTOP_BLENDFACTORALPHA);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
}

void piece_texture_cycle_step(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    TextureCycle *cycle = piece->cycle;
    ModelNode *node = piece->node;
    Model *model = stage->model;
    // @hack spelling: reuse the destination variable to hold the first
    // mesh index until the switch
    int to = cycle->meshes[0];
    int second = cycle->meshes[1];
    int third = cycle->meshes[2];
    matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                &piece->matrix);
    piece_matrices[stage_index * STAGE_PIECES + index]._41 = piece->position.x;
    piece_matrices[stage_index * STAGE_PIECES + index]._42 = piece->position.y;
    piece_matrices[stage_index * STAGE_PIECES + index]._43 = piece->position.z;
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    int mesh_index = piece->mesh;
    int from;
    switch (piece_tint.state) {
    case PIECE_TINT_FIRST:
        from = to;
        break;
    case PIECE_TINT_FIRST_TO_SECOND:
        from = to;
        to = second;
        break;
    case PIECE_TINT_SECOND:
        from = second;
        to = second;
        break;
    case PIECE_TINT_SECOND_TO_THIRD:
        from = second;
        goto to_third;
    case PIECE_TINT_THIRD:
        from = third;
        to = third;
        break;
    case PIECE_TINT_THIRD_TO_FIRST:
        from = third;
        break;
    default:
        from = third;
    to_third:
        to = third;
        break;
    }
    Mesh *mesh = model_file_mesh(model->file, mesh_index);
    Mesh *from_mesh = model_file_mesh(model->file, from);
    Mesh *to_mesh = model_file_mesh(model->file, to);
    if (!mesh || !from_mesh || !to_mesh) {
        return;
    }
    // @hack redundant: each pass over the parts calls model_file_mesh again
    // rather than reuse mesh, from_mesh and to_mesh
    for (unsigned int i = 0; i < mesh->part_count; i++) {
        Mesh *destination = model_file_mesh(model->file, mesh_index);
        Mesh *from_source = model_file_mesh(model->file, from);
        Mesh *to_source = model_file_mesh(model->file, to);
        Material *material = destination->parts[i].material;
        Material *from_material = from_source->parts[i].material;
        Material *to_material = to_source->parts[i].material;
        TextureStage *first_stage = material_stage_inline(material, 0);
        first_stage->texture = material_stage_inline(from_material, 0)->texture;
        TextureStage *second_stage = material_stage_inline(material, 1);
        second_stage->texture = material_stage_inline(to_material, 0)->texture;
    }
    PassStates *mesh_states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!mesh_states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->draw, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(tint_crossfade_set),
                       (StateWord)&piece_tint);
    command++;
    state_command_count = command - state_commands;
}

// multiply each part's color by the tint using the first texture stage after
// its material's own stages
void tint_modulate_set(const PieceTint *tint, const Material *material)
{
    int stage = material->stage_count;
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, tint->color);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                          D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG0,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                          D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG0,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG2,
                                          D3DTA_CURRENT);
    texture_set_cached(stage + 1, 0);
    texture_stage_state_set_cached_inline(stage + 1, D3DTSS_COLOROP,
                                          D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(stage + 1, D3DTSS_ALPHAOP,
                                          D3DTOP_DISABLE);
}

void piece_store_tinted(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    ModelNode *node = pieces[index].node;
    matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                &pieces[index].matrix);
    piece_matrices[stage_index * STAGE_PIECES + index]._41 =
        pieces[index].position.x;
    piece_matrices[stage_index * STAGE_PIECES + index]._42 =
        pieces[index].position.y;
    piece_matrices[stage_index * STAGE_PIECES + index]._43 =
        pieces[index].position.z;
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    PassStates *mesh_states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!mesh_states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->draw, command, STATE_CALL_WITH_MATERIAL,
                       STATE_STAGE_MATERIAL,
                       (StateWord)STATE_MATERIAL_CALLBACK(tint_modulate_set),
                       (StateWord)&piece_tint);
    command++;
    state_command_count = command - state_commands;
}
