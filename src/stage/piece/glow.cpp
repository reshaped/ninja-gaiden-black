// some glows are quads that turn to the camera and flicker. some are meshes
// that hide or change draw pass as the camera crosses the water's surface.
// PIECE_GLOW is both

#include "camera/view.h"
#include "camera/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/mesh_queue.h"
#include "stage/piece.h"
#include "stage/piece/glow.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"

// a piece_glow_sized_step piece's data: a Glow without its modes
struct GlowSized {
    float width;
    float height;
    float length;
    float weight;
    float flicker;
};

// the data of a piece_glow_upright_step or piece_glow_facing_step piece. its
// length is GLOW_TOWARD_CAMERA, and its weight 1
struct FixedGlow {
    float width;
    float height;
    int unk_8;
    float flicker;
};

#define GLOW_NO_CHANGE (-1) // a mode, while the camera stays on its side

// the flicker is 1 less the square of a random number up to this
#define FLICKER_FRACTION_END 0.25F

// the near fade is 0 out to this far past the camera's near plane, and rises to
// 1 at NEAR_FADE_END from the camera
#define NEAR_FADE_START 0.5F
#define NEAR_FADE_END 1.5F

#define GLOW_TOWARD_CAMERA 0.3F // a FixedGlow's length

// set the mode for the piece's mesh
//
// @hack link: glow_mode_set forced in line, not a plain static
static __forceinline void glow_mode_set(Stage *stage, StagePiece *piece,
                                        int mode, int sort_key)
{
    int mesh_index = piece->mesh;
    Mesh *mesh = model_file_mesh(stage->model->file, mesh_index);
    switch (mode) {
    case GLOW_HIDDEN:
        piece->shown = 0;
        break;
    case GLOW_FAR:
        piece->shown = 1;
        mesh->passes = MESH_PASS_FAR;
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            MeshPart *part =
                &model_file_mesh(stage->model->file, mesh_index)->parts[i];
            part->pass = MESH_PASS_FAR;
            part->sort_key = sort_key;
        }
        break;
    case GLOW_MIDDLE:
        piece->shown = 1;
        mesh->passes = MESH_PASS_MIDDLE;
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            MeshPart *part =
                &model_file_mesh(stage->model->file, mesh_index)->parts[i];
            part->pass = MESH_PASS_MIDDLE;
            part->sort_key = sort_key;
        }
        break;
    }
}

void piece_glow_mode_start(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    piece_store(stage->pieces, stage_index, index);
    Glow *glow = piece->glow;
    piece->kind = PIECE_GLOW_MODE;
    int mode;
    int sort_key;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        mode = glow->mode_under;
        sort_key = glow->sort_key_under;
        break;
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        mode = glow->mode_above;
        sort_key = glow->sort_key_above;
        break;
    }
    glow_mode_set(stage, piece, mode, sort_key);
}

void piece_glow_mode_start_unstored(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    Glow *glow = piece->glow;
    piece->kind = PIECE_GLOW_MODE;
    int mode;
    int sort_key;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        mode = glow->mode_under;
        sort_key = glow->sort_key_under;
        break;
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        mode = glow->mode_above;
        sort_key = glow->sort_key_above;
        break;
    }
    glow_mode_set(stage, piece, mode, sort_key);
}

void piece_glow_mode_step(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    Glow *glow = piece->glow;
    if (world_paused) {
        return;
    }
    int mode;
    int sort_key;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
        mode = glow->mode_under;
        sort_key = glow->sort_key_under;
        break;
    case CAMERA_WATER_LEFT:
        mode = glow->mode_above;
        sort_key = glow->sort_key_above;
        break;
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_STAYED_UNDER:
        mode = GLOW_NO_CHANGE;
        break;
    }
    if (mode == GLOW_NO_CHANGE) {
        return;
    }
    glow_mode_set(stage, piece, mode, sort_key);
}

void piece_glow_start(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    piece_store(stage->pieces, stage_index, index);
    Glow *glow = piece->glow;
    piece->kind = PIECE_GLOW;
    int mode;
    int sort_key;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        mode = glow->mode_under;
        sort_key = glow->sort_key_under;
        break;
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        mode = glow->mode_above;
        sort_key = glow->sort_key_above;
        break;
    }
    glow_mode_set(stage, piece, mode, sort_key);
    piece_glow_step(stage, stage_index, index);
}

void piece_glow_step(Stage *stage, int stage_index, int index)
{
    unsigned char used = stage->pieces[index].used;
    if (!used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    Glow *glow = piece->glow;
    if (!world_paused) {
        int mode;
        int sort_key;
        switch (camera_water_state()) {
        case CAMERA_WATER_ENTERED:
            mode = glow->mode_under;
            sort_key = glow->sort_key_under;
            break;
        case CAMERA_WATER_LEFT:
            mode = glow->mode_above;
            sort_key = glow->sort_key_above;
            break;
        case CAMERA_WATER_STAYED_ABOVE:
        case CAMERA_WATER_STAYED_UNDER:
            mode = GLOW_NO_CHANGE;
            break;
        }
        int mesh_index = piece->mesh;
        Mesh *mesh = model_file_mesh(stage->model->file, mesh_index);
        MeshPart *part;
        switch (mode) {
        case GLOW_HIDDEN:
            piece->shown = 0;
            break;
        case GLOW_FAR:
            piece->shown = 1;
            mesh->passes = MESH_PASS_FAR;
            for (unsigned int i = 0; i < mesh->part_count; i++) {
                Mesh *current = model_file_mesh(stage->model->file, mesh_index);
                part = &current->parts[i];
                part->pass = MESH_PASS_FAR;
                part->sort_key = sort_key;
            }
            break;
        case GLOW_MIDDLE:
            piece->shown = 1;
            mesh->passes = MESH_PASS_MIDDLE;
            for (unsigned int i = 0; i < mesh->part_count; i++) {
                Mesh *current = model_file_mesh(stage->model->file, mesh_index);
                part = &current->parts[i];
                part->pass = MESH_PASS_MIDDLE;
                part->sort_key = sort_key;
            }
            break;
        }
    }
    int slot = stage_index * STAGE_PIECES + index;
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    float flicker;
    if (!world_paused) {
        if (!(system_state.frame_count & 1)) {
            float fraction = random_fraction() * FLICKER_FRACTION_END;
            flicker = 1.0F - fraction * fraction;
            glow->flicker = flicker;
        } else {
            flicker = glow->flicker;
        }
    } else {
        flicker = glow->flicker;
    }
    float distance = vector_distance(&camera.position, &piece->position);
    // @hack link: both fades written out here and in the three steps below, not
    // put in functions. more functions renumber the globals, which changes
    // trail_haze_queue
    Fog fog = fog_current();
    float fade;
    if (distance <= fog.start) {
        fade = 1.0F;
    } else if (distance >= fog.end) {
        fade = 0.0F;
    } else {
        fade = 1.0F - (distance - fog.start) / (fog.end - fog.start);
    }
    float near_fade;
    float near = camera.view_near + NEAR_FADE_START;
    if (distance <= near) {
        near_fade = 0.0F;
    } else if (distance >= NEAR_FADE_END) {
        near_fade = 1.0F;
    } else {
        near_fade = (distance - near) / (NEAR_FADE_END - near);
    }
    piece_alphas[slot] = glow->weight * near_fade * fade * flicker;
    matrix_copy_inline(matrix, &matrix_base);
    matrix_rotate_y_angle_in(matrix, camera.angle_y);
    matrix_rotate_x_angle_in(matrix, -camera.angle_x);
    for (int i = 0; i < 3; i++) {
        matrix->m[i] = matrix->m[i] * glow->width * flicker;
        matrix->m[i + 4] = matrix->m[i + 4] * glow->height * flicker;
    }
    Vector offset;
    vector_subtract(&offset, &camera.position, &piece->position);
    vector_set_length(&offset, &offset, glow->length);
    matrix->m[12] = piece->position.x + offset.x;
    matrix->m[13] = piece->position.y + offset.y;
    matrix->m[14] = piece->position.z + offset.z;
}

void piece_glow_sized_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    int slot = stage_index * STAGE_PIECES + index;
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    GlowSized *glow = piece->glow_sized;
    float flicker;
    if (!world_paused && !(system_state.frame_count & 1)) {
        float fraction = RANDOM_FRACTION() * FLICKER_FRACTION_END;
        flicker = 1.0F - fraction * fraction;
        glow->flicker = flicker;
    } else {
        flicker = glow->flicker;
    }
    float distance = vector_distance(&camera.position, &piece->position);
    Fog fog = fog_current();
    float fade;
    if (distance <= fog.start) {
        fade = 1.0F;
    } else if (distance >= fog.end) {
        fade = 0.0F;
    } else {
        fade = 1.0F - (distance - fog.start) / (fog.end - fog.start);
    }
    float near_fade;
    float near = camera.view_near + NEAR_FADE_START;
    if (distance <= near) {
        near_fade = 0.0F;
    } else if (distance >= NEAR_FADE_END) {
        near_fade = 1.0F;
    } else {
        near_fade = (distance - near) / (NEAR_FADE_END - near);
    }
    piece_alphas[slot] = ((glow->weight * near_fade) * fade) * flicker;
    matrix_copy_inline(matrix, &matrix_base);
    matrix_rotate_y_angle_in_inline(matrix, camera.angle_y);
    matrix_rotate_x_angle_in(matrix, -camera.angle_x);
    for (int i = 0; i < 3; i++) {
        matrix->m[i] = matrix->m[i] * glow->width * flicker;
        matrix->m[i + 4] = (matrix->m[i + 4] * glow->height) * flicker;
    }
    Vector offset;
    offset.x = camera.position.x - piece->position.x;
    offset.y = camera.position.y - piece->position.y;
    offset.z = camera.position.z - piece->position.z;
    vector_set_length(&offset, &offset, glow->length);
    matrix->m[12] = piece->position.x + offset.x;
    matrix->m[13] = piece->position.y + offset.y;
    matrix->m[14] = piece->position.z + offset.z;
}

void piece_glow_upright_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    if (!piece->used) {
        return;
    }
    FixedGlow *glow = piece->fixed_glow;
    float flicker;
    if (!world_paused && !(system_state.frame_count & 1)) {
        float fraction = random_fraction() * FLICKER_FRACTION_END;
        flicker = 1.0F - fraction * fraction;
        glow->flicker = flicker;
    } else {
        flicker = glow->flicker;
    }
    float distance = vector_distance(&camera.position, &piece->position);
    Fog fog = fog_current();
    float fade;
    if (distance <= fog.start) {
        fade = 1.0F;
    } else if (distance >= fog.end) {
        fade = 0.0F;
    } else {
        fade = 1.0F - (distance - fog.start) / (fog.end - fog.start);
    }
    float near_fade;
    float near = camera.view_near + NEAR_FADE_START;
    if (distance <= near) {
        near_fade = 0.0F;
    } else if (distance >= NEAR_FADE_END) {
        near_fade = 1.0F;
    } else {
        near_fade = (distance - near) / (NEAR_FADE_END - near);
    }
    piece_alphas[stage_index * STAGE_PIECES + index] =
        (near_fade * fade) * flicker;
    matrix_copy_inline(matrix, &matrix_base);
    matrix_rotate_y_angle_in_inline(matrix, camera.angle_y);
    for (int i = 0; i < 3; i++) {
        matrix->m[i] = matrix->m[i] * glow->width * flicker;
        matrix->m[i + 4] = ((matrix->m[i + 4] * flicker) * glow->height);
    }
    Vector offset;
    offset.x = camera.position.x - piece->position.x;
    offset.y = camera.position.y - piece->position.y;
    offset.z = camera.position.z - piece->position.z;
    vector_set_length(&offset, &offset, GLOW_TOWARD_CAMERA);
    matrix->m[12] = piece->position.x + offset.x;
    matrix->m[13] = piece->position.y + offset.y;
    matrix->m[14] = piece->position.z + offset.z;
}

void piece_glow_facing_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    if (!piece->used) {
        return;
    }
    FixedGlow *glow = piece->fixed_glow;
    float flicker;
    if (!world_paused && !(system_state.frame_count & 1)) {
        float fraction = random_fraction() * FLICKER_FRACTION_END;
        flicker = 1.0F - fraction * fraction;
        glow->flicker = flicker;
    } else {
        flicker = glow->flicker;
    }
    float distance = vector_distance(&camera.position, &piece->position);
    Fog fog = fog_current();
    float fade;
    if (distance <= fog.start) {
        fade = 1.0F;
    } else if (distance >= fog.end) {
        fade = 0.0F;
    } else {
        fade = 1.0F - (distance - fog.start) / (fog.end - fog.start);
    }
    float near_fade;
    float near = camera.view_near + NEAR_FADE_START;
    if (distance <= near) {
        near_fade = 0.0F;
    } else if (distance >= NEAR_FADE_END) {
        near_fade = 1.0F;
    } else {
        near_fade = (distance - near) / (NEAR_FADE_END - near);
    }
    piece_alphas[stage_index * STAGE_PIECES + index] =
        (near_fade * fade) * flicker;
    matrix_copy_inline(matrix, &matrix_base);
    matrix_rotate_y_angle_in_inline(matrix, camera.angle_y);
    matrix_rotate_x_angle_in(matrix, -camera.angle_x);
    for (int i = 0; i < 3; i++) {
        matrix->m[i] = matrix->m[i] * glow->width * flicker;
        matrix->m[i + 4] = (matrix->m[i + 4] * glow->height) * flicker;
    }
    Vector offset;
    offset.x = camera.position.x - piece->position.x;
    offset.y = camera.position.y - piece->position.y;
    offset.z = camera.position.z - piece->position.z;
    vector_set_length(&offset, &offset, GLOW_TOWARD_CAMERA);
    matrix->m[12] = piece->position.x + offset.x;
    matrix->m[13] = piece->position.y + offset.y;
    matrix->m[14] = piece->position.z + offset.z;
}
