// the parts of a stage's dock, water, mirror, reflector, ripple grid, screen
// filter and mesh stencil blocks. all but the last hand their data to another
// file

#include <d3d8types.h>
#include "effect/water.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/mirror.h"
#include "render/reflector.h"
#include "render/shader.h"
#include "screen/filter.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/stage.h"

int dock_block_start(Stage *stage, DockBlock *block)
{
    dock_take(stage, stage - stages);
    if (block->set_particles) {
        dock_particles_set(stage, block->kind_2_mesh, block->kind_1_mesh,
                           block->kind_0_mesh, block->unk_10);
    }
    if (block->set_pass) {
        dock_pass_set(stage, model_texture(stage->model, block->scrolled),
                      model_texture(stage->model, block->texture));
        dock_pass_scroll_set(stage, block->unk_20, block->scroll_u,
                             block->scroll_v);
    }
    return 0;
}

int dock_block_step(Stage *stage)
{
    dock_step(stage, stage - stages);
    return 0;
}

int dock_block_stop(Stage *stage)
{
    dock_release(stage);
    return 0;
}

int water_block_start(Stage *stage, WaterSurfaceDesc *desc)
{
    int index = stage - stages;
    int offset = desc->box_offset;
    if (offset) {
        desc->boxes = (TurnedBox *)((char *)desc + offset);
    }
    water_surface_take(stage, desc, index);
    desc->box_offset = offset;
    return 0;
}

int water_block_stop(Stage *stage, WaterSurfaceDesc *desc)
{
    water_surface_drop(stage->model->file, desc->key);
    return 0;
}

int mirror_block_stop(Stage *stage, const MirrorDesc *desc)
{
    Mirror *mirror = mirror_find(stage->model->file, desc->id);
    if (mirror) {
        mirror_target_release(mirror->mirror_target);
        mirror->used = 0;
    }
    return 0;
}

int reflector_block_start(Stage *stage, ReflectorDesc *desc)
{
#ifdef NGB_ARM64
    // desc->textures holds a word, so the address goes straight to the
    // reflector
    Reflector *reflector = reflector_start(stage->model->file, desc);
    if (reflector && desc->textures) {
        reflector->textures = (int *)((char *)desc + desc->textures);
    }
#else
    int offset = desc->textures;
    if (offset) {
        desc->textures = (int)desc + offset;
    }
    reflector_start(stage->model->file, desc);
    desc->textures = offset;
#endif
    return 0;
}

int reflector_block_stop(Stage *stage, const ReflectorDesc *desc)
{
    Reflector *reflector = reflector_find(stage->model->file, desc->id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    return 0;
}

int ripple_grid_block_stop(const RippleGridSetup *desc)
{
    ripple_grid_drop(desc->key);
    return 0;
}

int screen_filter_block_draw(ScreenFilterBlock *block)
{
    screen_filter_tint.x = block->tint.x;
    screen_filter_tint.y = block->tint.y;
    screen_filter_tint.z = block->tint.z;
    screen_filter_constant_0.x = block->constant_0.x;
    screen_filter_constant_0.y = block->constant_0.y;
    screen_filter_constant_0.z = block->constant_0.z;
    return screen_filter_draw();
}

int screen_filter_block_queue(ScreenFilterBlock *block, Stage *stage)
{
    if (block->signal >= 0 && !stage_signal_find(stage->id, block->signal)) {
        return 0;
    }
    D3DTexture *first = 0;
    D3DTexture *second = 0;
    D3DTexture *third = 0;
    D3DTexture *fourth = 0;
    if (block->textures[0] >= 0) {
        first = model_file_texture(stage->model->file, block->textures[0]);
    }
    if (block->textures[1] >= 0) {
        second = model_file_texture(stage->model->file, block->textures[1]);
    }
    if (block->textures[2] >= 0) {
        third = model_file_texture(stage->model->file, block->textures[2]);
    }
    if (block->textures[3] >= 0) {
        fourth = model_file_texture(stage->model->file, block->textures[3]);
    }
    screen_filter_mode = block->mode;
    screen_filter_texture = first;
    screen_filter_work_a = second;
    screen_filter_work_b = third;
    screen_filter_work_c = fourth;
    if (screen_filter_mode == SCREEN_FILTER_BLUR) {
        if (first) {
            screen_filter_texture_prepare();
        } else {
            screen_filter_mode = SCREEN_FILTER_OFF;
        }
    }
    DrawItem item;
    item.argument = (DrawArgument)block;
    item.function = DRAW_CALLBACK(screen_filter_block_draw);
    item.key.order = 0;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    return 0;
}

int mesh_stencil_block_start(Stage *stage, MeshStencilBlock *block)
{
    for (int i = 0; i < block->count; i++) {
        Mesh *mesh = model_file_mesh(stage->model->file, block->meshes[i]);
        MeshPart *part = mesh->parts;
        for (unsigned int j = 0; j < mesh->part_count; part++, j++) {
            part->material->stencil_ref |= block->mask;
        }
    }
    return 0;
}
