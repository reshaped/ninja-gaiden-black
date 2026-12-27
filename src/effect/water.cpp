// the water surfaces, and the PTWV blocks that tie them to the ripple grids

#include <d3d8.h>
#include <d3dx8math.h>
#include <math.h>
#include "camera/view.h"
#include "effect/water.h"
#include "map/frame.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/mesh_queue.h"
#include "render/mirror.h"
#include "render/pass_states.h"
#include "render/reflector.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/stage.h"

// the PTWV file is a Pack of these, with a block in each
struct PtwvItem {
    int magic;
    int version;
    int relocated;
    int unk_c;
    union {
        int block_offset; // from the item, until relocated is set
        PtwvBlock *block;
    };
};

void water_surface_place(StagePiece *pieces, int index, WaterSurface *surface,
                         int stage_index);
void water_surface_near_queue(StagePiece *pieces, int index,
                              WaterSurface *surface);
void water_surface_near_draw(WaterSurface *surface, Material *material);
PtwvBlock *model_ptwv_block_relocate(Stage *stage, int item_index,
                                     int stage_index);

static inline Mesh *stage_piece_mesh(Stage *stage, int index)
{
    return model_file_mesh(stage->model->file, stage->pieces[index].mesh);
}

// a PTWV_NONE point affects no vertices
PtwvPoint ptwv_empty_point = {
#include "effect/water/ptwv_empty_point.inc"
};

WaterSurface water_surfaces[WATER_SURFACES];

// a PTWV_NONE group has no points. the trailing word is unused
char ptwv_empty_group[0x18];

// the first reflector with id, of whatever file, or null
static inline Reflector *reflector_find_id(int id)
{
    Reflector *reflector = reflectors;
    for (unsigned int i = 0; i < REFLECTORS; i++, reflector++) {
        if (reflector->used == 1 && reflector->id == id) {
            return reflector;
        }
    }
    return 0;
}

WaterSurface *water_surface_take(Stage *stage, WaterSurfaceDesc *desc,
                                 int stage_index)
{
    if (water_surface_find(stage->model->file, desc->key)) {
        return 0;
    }
    WaterSurface *surface = water_surfaces;
    unsigned int i;
    for (i = 0; i < WATER_SURFACES; i++, surface++) {
        if (surface->used == 0) {
            break;
        }
    }
    if (i == WATER_SURFACES) {
        return 0;
    }
    surface->used = 1;
    surface->key = desc->key;
    surface->file = stage->model->file;
    surface->grid = desc->grid;
    surface->mirror_id = desc->mirror_id;
    surface->reflector_id = desc->reflector_id;
    surface->follows_camera = desc->follows_camera;
    surface->cell_width = desc->cell_width;
    surface->cell_depth = desc->cell_depth;
    surface->origin_x = desc->origin_x;
    surface->origin_z = desc->origin_z;
    surface->reach = desc->reach;
    surface->box_count = desc->box_count;
    surface->boxes = desc->boxes;
    if (desc->ptwv == WATER_NONE) {
        surface->block = 0;
    } else {
        surface->block =
            model_ptwv_block_relocate(stage, desc->ptwv, stage_index);
    }
    return surface;
}

// the sort keys of a surface's parts in MESH_PASS_MIDDLE. a surface that
// follows the camera draws first
#define WATER_SORT_KEY_FOLLOWING 0x82
#define WATER_SORT_KEY 0x83

void water_surface_materials_set(Stage *stage, int index, int key)
{
    WaterSurface *surface = water_surface_find(stage->model->file, key);
    if (!surface) {
        return;
    }
    Reflector *reflector = reflector_find_id(surface->reflector_id);
    if (!reflector) {
        return;
    }
    Mesh *mesh = stage_piece_mesh(stage, index);
    switch (reflector->kind) {
    case REFLECTOR_MIRROR_STAGE_1:
    case REFLECTOR_MIRROR_STAGE_0:
    case REFLECTOR_MIRROR_UNBOUND:
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            Material *material =
                stage_piece_mesh(stage, index)->parts[i].material;
            material->stencil_enable = 0;
            material->stencil_ref = 0;
        }
        break;
    case REFLECTOR_BUMP_MIRROR_AND_SCREEN:
    case REFLECTOR_BUMP_SCREEN:
        mesh->passes = MESH_PASS_MIDDLE;
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            MeshPart *part = &stage_piece_mesh(stage, index)->parts[i];
            Material *material = part->material;
            if (surface->follows_camera) {
                part->pass = MESH_PASS_MIDDLE;
                part->sort_key = WATER_SORT_KEY_FOLLOWING;
            } else {
                part->pass = MESH_PASS_MIDDLE;
                part->sort_key = WATER_SORT_KEY;
            }
            material->alpha_blend = 0;
            material->z_write = 1;
            material->stencil_enable = 0;
            material->stencil_ref = 0;
        }
        break;
    }
}

void water_surface_step(Stage *stage, int stage_index, int index, int key)
{
    WaterSurface *surface = water_surface_find(stage->model->file, key);
    if (!surface) {
        return;
    }
    if (surface->grid != WATER_NONE) {
        ripple_grid_step(surface->grid, surface->block, stage, stage_index,
                         index);
    }
    if (steps_left().count) {
        return;
    }
    if (surface->follows_camera == 1) {
        water_surface_place(stage->pieces, index, surface, stage_index);
        water_surface_near_queue(stage->pieces, index, surface);
    }
    if (surface->mirror_id != WATER_NONE) {
        mirror_queue(surface->mirror_id);
    }
    if (surface->reflector_id != WATER_NONE) {
        reflector_queue(stage->pieces[index].node, surface->reflector_id);
    }
}

// test the piece position in piece_matrices against each surface box expanded
// by reach on all sides. a surface without boxes accepts any position
int water_surface_boxes_contain(WaterSurface *surface, int stage_index,
                                int index)
{
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    matrix_load(&map_frames[map_frame_current].from_world);
    Vector point;
    matrix_transform_point(
        &matrix_current, &point.x,
        &piece_matrices[stage_index * STAGE_PIECES + index].m[12]);
    int found = 0;
    if (!surface->box_count) {
        found = 1;
    } else {
        TurnedBox *box = surface->boxes;
        for (unsigned int i = 0; i < surface->box_count; i++, box++) {
            // transform from map coordinates to local coordinates centred on
            // the box
            matrix_load_base();
            matrix_translate_xyz(box->size[0] * -0.5F, box->size[1] * -0.5F,
                                 box->size[2] * -0.5F);
            matrix_rotate_z(angle_from_degrees_negated(box->angles[2]));
            matrix_rotate_x(angle_from_degrees_negated(box->angles[0]));
            matrix_rotate_y(angle_from_degrees_negated(box->angles[1]));
            matrix_translate_xyz(-box->corner[0], -box->corner[1],
                                 -box->corner[2]);
            Vector local;
            matrix_transform_point(&matrix_current, &local.x, &point.x);
            if (local.x < 0.0F) {
                local.x = -local.x;
            }
            if (local.y < 0.0F) {
                local.y = -local.y;
            }
            if (local.z < 0.0F) {
                local.z = -local.z;
            }
            if (box->size[0] * 0.5F + surface->reach >= local.x &&
                box->size[1] * 0.5F + surface->reach >= local.y &&
                box->size[2] * 0.5F + surface->reach >= local.z) {
                found = 1;
                break;
            }
        }
    }
    matrix_load(&saved);
    return found;
}

// snap the camera target to a cell centre after limiting horizontal distance to
// reach * scale. scale both the grid and piece on x and z. odd rows shift half
// a cell toward negative x. place the output matrix lift above the piece, or
// below it when the camera is underwater
void water_surface_snap_to_camera(WaterSurface *surface, Matrix *to,
                                  StagePiece *piece, float scale, float lift)
{
    __declspec(align(16)) Matrix saved;
    Vector cell;
    Vector origin;
    Vector position;
    matrix_current_get(&saved);
    matrix_load(&map_frames[map_frame_current].to_world);
    cell.x = surface->cell_width;
    cell.y = 0.0F;
    cell.z = surface->cell_depth;
    matrix_transform_direction(&matrix_current, &cell.x, &cell.x);
    origin.x = surface->origin_x;
    origin.y = 0.0F;
    origin.z = surface->origin_z;
    matrix_transform_direction(&matrix_current, &origin.x, &origin.x);
    // @hack redundant: a load of the base, which nothing reads
    matrix_load_base();
    position.x = camera.target.x - camera.position.x;
    position.z = camera.target.z - camera.position.z;
    position.y = 0.0F;
    if (vector_dot_inline(&position, &position) >
        surface->reach * surface->reach * scale * scale) {
        vector_set_length(&position, &position, surface->reach * scale);
    }
    vector_add(&position, &camera.position, &position);
    position.y = piece->point[1];
    cell.x *= scale;
    cell.z *= scale;
    position.x -= origin.x;
    position.z -= origin.z;
    int row = (int)floor((cell.z * 0.5F + position.z) / cell.z);
    int odd = row & 1;
    int column = (int)floor(((odd + 1) * cell.x * 0.5F + position.x) / cell.x);
    position.z = row * cell.z + origin.z;
    position.x = (column - odd * 0.5F) * cell.x + origin.x;
    if (volumes_kind_at_up_y(&camera.position.x, 0, 0) == VOLUME_WATER) {
        position.y = piece->point[1] - lift;
    } else {
        position.y = piece->point[1] + lift;
    }
    // @hack redundant: a load of the base, which nothing reads
    matrix_load_base();
    matrix_load(&piece->matrix);
    matrix_current.m[12] = position.x;
    matrix_current.m[13] = position.y;
    matrix_current.m[14] = position.z;
    matrix_scale(scale, 1.0F, scale);
    matrix_current_get(to);
    matrix_load(&saved);
}

// offset the piece and near copy toward the camera side of the surface. the
// near copy covers the piece where they overlap
#define PIECE_LIFT 0.003F
#define NEAR_LIFT 0.006F
// the near copy shows while the camera is within NEAR_HEIGHT of the piece's
// height, and shrinks again within NEAR_CLOSE_HEIGHT
#define NEAR_HEIGHT 1.0F
#define NEAR_SCALE 0.5F
#define NEAR_CLOSE_HEIGHT 0.5F
#define NEAR_CLOSE_SCALE 0.25F

// place the piece and its near copy by the camera, and show the piece only in
// the surface's boxes
void water_surface_place(StagePiece *pieces, int index, WaterSurface *surface,
                         int stage_index)
{
    StagePiece *piece = &pieces[index];
    water_surface_snap_to_camera(
        surface, &piece_matrices[stage_index * STAGE_PIECES + index], piece,
        1.0F, PIECE_LIFT);
    if (water_surface_boxes_contain(surface, stage_index, index)) {
        piece->shown = 1;
        float height = camera.position.y - piece->point[1];
        height = height >= 0.0F ? height : -height;
        if (height >= NEAR_HEIGHT) {
            surface->near_shown = 0;
        } else if (height >= NEAR_CLOSE_HEIGHT) {
            surface->near_shown = 1;
            water_surface_snap_to_camera(surface, &surface->matrix, piece,
                                         NEAR_SCALE, NEAR_LIFT);
        } else {
            surface->near_shown = 1;
            water_surface_snap_to_camera(surface, &surface->matrix, piece,
                                         NEAR_CLOSE_SCALE, NEAR_LIFT);
        }
    } else {
        piece->shown = 0;
    }
}

// have each part of the piece's mesh call water_surface_near_draw as it draws,
// while the piece shows
void water_surface_near_queue(StagePiece *pieces, int index,
                              WaterSurface *surface)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used || !piece->shown) {
        return;
    }
    PassStates *states =
        pass_states_find_or_add(&piece->node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    command->kind = STATE_CALL_WITH_MATERIAL;
    command->stage = STATE_STAGE_MATERIAL;
    command->first =
        (StateWord)STATE_MATERIAL_CALLBACK(water_surface_near_draw);
    command->second = (StateWord)surface;
    command->next = states->draw;
    states->draw = command;
    command++;
    state_command_count = command - state_commands;
}

// the vertex shader constant of a bump reflector's world matrix, transposed
#define REFLECTOR_WORLD_REGISTER 100

// draw material's strip, one part of the piece's mesh, as the near copy has it.
// this runs just before the part's own draw, whether or not material is shown.
// it leaves the world as it was, and REFLECTOR_WORLD_REGISTER set to it
void water_surface_near_draw(WaterSurface *surface, Material *material)
{
    if (surface->near_shown != 1) {
        return;
    }
    __declspec(align(16)) Matrix saved = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix transposed;
    world_set_cached(&surface->matrix);
    D3DXMatrixTranspose(&transposed, &surface->matrix);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_WORLD_REGISTER, transposed.m);
    material_strip_draw(material);
    // @bug memory: state_cache keeps the address of the local saved matrix
    // after return. the next part can read stale world data. if another matrix
    // reuses that address, world_set_cached skips the update
    world_set_cached(&saved);
    D3DXMatrixTranspose(&transposed, &saved);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_WORLD_REGISTER, transposed.m);
}

// the magic and version of the PTWV file, and of each item, read as ints
#define PTWV_FILE_MAGIC 0x56575450
#define PTWV_FILE_VERSION 0x33303030
#define PTWV_ITEM_MAGIC 0x76777470
#define PTWV_ITEM_VERSION 0x31303030

// returns the block for an item in the PTWV file of stage's model. it returns
// null if the model has no such file, or the item has another magic or version.
// item_index must be below the file's count, unchecked. on the xbox the first
// call for an item turns its offsets into addresses. on arm64 ngb::water_block
// gives a widened copy
//
// @hack link: stage_index, which nothing reads, can be dropped as a parameter,
// but it keeps the stage_index push in each water_surface_take caller
PtwvBlock *model_ptwv_block_relocate(Stage *stage, int item_index,
                                     int stage_index)
{
    ModelFile *file = stage->model->file;
    if (file->pack.count <= MODEL_SECTION_EXTRAS) {
        return 0;
    }
    Pack *extras = pack_child_at(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    if (extras->count <= 0) {
        return 0;
    }
    Pack *ptwv = pack_child_at(extras, MODEL_EXTRA_PTWV);
    if (!ptwv) {
        return 0;
    }
    if (ptwv->magic_words[0] != PTWV_FILE_MAGIC) {
        return 0;
    }
    if (ptwv->magic_words[1] != PTWV_FILE_VERSION) {
        return 0;
    }
    PtwvItem *item = (PtwvItem *)pack_entry(ptwv, item_index);
    if (!item) {
        return 0;
    }
    if (item->magic != PTWV_ITEM_MAGIC) {
        return 0;
    }
    if (item->version != PTWV_ITEM_VERSION) {
        return 0;
    }
#ifdef NGB_ARM64
    return ngb::water_block(file, item_index, (PtwvGroup *)ptwv_empty_group,
                            &ptwv_empty_point);
#else
    if (item->relocated) {
        return item->block;
    }
    item->block_offset += (int)item;
    PtwvBlock *block = item->block;
    for (unsigned int i = 0; i < block->group_count; i++) {
        if (block->group_offsets[i] == PTWV_NONE) {
            block->groups[i] = (PtwvGroup *)ptwv_empty_group;
        } else {
            block->group_offsets[i] += (int)block;
            PtwvGroup *group = block->groups[i];
            for (unsigned int j = 0; j < group->point_count; j++) {
                if (group->point_offsets[j] == PTWV_NONE) {
                    group->points[j] = &ptwv_empty_point;
                } else {
                    group->point_offsets[j] += (int)group;
                }
            }
        }
    }
    item->relocated = 1;
    return block;
#endif
}
