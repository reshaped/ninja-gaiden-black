// mirror registration, shared targets and draw scheduling

#include <d3d8.h>
#include <xgraphics.h>
#include "camera/water.h"
#include "math/vector.h"
#include "model/file.h"
#include "render/draw_queue.h"
#include "render/mirror.h"
#include "system/main.h"

D3DTexture mirror_target_depth_textures[MIRROR_TARGETS];

MirrorTarget mirror_targets[MIRROR_TARGETS];

D3DSurface mirror_target_color_surfaces[MIRROR_TARGETS];

D3DTexture mirror_target_color_textures[MIRROR_TARGETS];

Mirror mirrors[MIRRORS];

D3DSurface mirror_target_depth_surfaces[MIRROR_TARGETS];

D3DTexture *model_file_texture(ModelFile *file, int index)
{
    D3DTexture *textures = MODEL_XPR_TEXTURES(
        (ModelXpr *)pack_entry(&file->pack, MODEL_SECTION_XPR));
    if (textures == MODEL_TEXTURES_NONE) {
        return 0;
    }
    return &textures[index];
}

#define TARGET_SIDE 256 // without a colour item, in pixels
#define TARGET_PIXEL_BYTES 4 // in either format of a target's surfaces

// share the target in use with these items, or make one. it returns null when
// all are in use
MirrorTarget *mirror_target_acquire(ModelFile *file, int color_item,
                                    int depth_item)
{
    MirrorTarget *target = mirror_targets;
    unsigned int i;
    for (i = 0; i < MIRROR_TARGETS; i++, target++) {
        if (target->used == 1 && target->file == file &&
            target->color_item == color_item &&
            target->depth_item == depth_item) {
            return target;
        }
    }
    target = mirror_targets;
    for (i = 0; i < MIRROR_TARGETS; i++, target++) {
        if (target->used == 0) {
            break;
        }
    }
    if (i == MIRROR_TARGETS) {
        return 0;
    }
    target->used = 1;
    target->file = file;
    target->color_item = color_item;
    target->depth_item = depth_item;
    target->unk_34 = 0;
    target->color_texture = &mirror_target_color_textures[i];
    target->color_surface = &mirror_target_color_surfaces[i];
    target->depth_texture = &mirror_target_depth_textures[i];
    target->depth_surface = &mirror_target_depth_surfaces[i];
    unsigned int width;
    unsigned int height;
    if (color_item >= 0) {
        target->color_texture = model_file_texture(file, color_item);
        D3DSURFACE_DESC description;
        D3DTexture_GetLevelDesc(target->color_texture, 0, &description);
        width = description.Width;
        height = description.Height;
        XGSetSurfaceHeader(width, height, D3DFMT_A8R8G8B8,
                           target->color_surface, target->color_texture->Data,
                           width * TARGET_PIXEL_BYTES);
        target->color_owned = MIRROR_TARGET_OWNS_NONE;
    } else {
        // @bug memory: without a colour item, mirror_draw_begin binds a zeroed
        // surface or the previous occupant's surface
        width = TARGET_SIDE;
        height = TARGET_SIDE;
    }
    if (depth_item >= 0) {
        target->depth_texture = model_file_texture(file, depth_item);
        XGSetSurfaceHeader(width, height, D3DFMT_LIN_D24S8,
                           target->depth_surface, target->depth_texture->Data,
                           width * TARGET_PIXEL_BYTES);
        target->depth_owned = MIRROR_TARGET_OWNS_NONE;
    } else {
        target->depth_surface =
            image_surface_create(width, height, D3DFMT_LIN_D24S8);
        target->depth_owned = MIRROR_TARGET_OWNS_SURFACE;
    }
    return target;
}

void mirror_target_release(MirrorTarget *target)
{
    if (!target) {
        return;
    }
    switch (target->color_owned) {
    case MIRROR_TARGET_OWNS_NONE:
        target->color_surface = 0;
        target->color_texture = 0;
        break;
    case MIRROR_TARGET_OWNS_TEXTURE:
        target->color_surface = 0;
        if (target->color_texture) {
            D3DResource_Release(target->color_texture);
            target->color_texture = 0;
        }
        break;
    case MIRROR_TARGET_OWNS_SURFACE:
        if (target->color_surface) {
            D3DResource_Release(target->color_surface);
            target->color_surface = 0;
        }
        target->color_texture = 0;
        break;
    case MIRROR_TARGET_OWNS_TEXTURE | MIRROR_TARGET_OWNS_SURFACE:
        if (target->color_surface) {
            D3DResource_Release(target->color_surface);
            target->color_surface = 0;
        }
        if (target->color_texture) {
            D3DResource_Release(target->color_texture);
            target->color_texture = 0;
        }
        break;
    }
    target->color_owned = MIRROR_TARGET_OWNS_NONE;
    switch (target->depth_owned) {
    case MIRROR_TARGET_OWNS_NONE:
        target->depth_surface = 0;
        target->depth_texture = 0;
        break;
    case MIRROR_TARGET_OWNS_TEXTURE:
        target->depth_surface = 0;
        if (target->depth_texture) {
            D3DResource_Release(target->depth_texture);
            target->depth_texture = 0;
        }
        break;
    case MIRROR_TARGET_OWNS_SURFACE:
        if (target->depth_surface) {
            D3DResource_Release(target->depth_surface);
            target->depth_surface = 0;
        }
        target->depth_texture = 0;
        break;
    case MIRROR_TARGET_OWNS_TEXTURE | MIRROR_TARGET_OWNS_SURFACE:
        if (target->depth_surface) {
            D3DResource_Release(target->depth_surface);
            target->depth_surface = 0;
        }
        if (target->depth_texture) {
            D3DResource_Release(target->depth_texture);
            target->depth_texture = 0;
        }
        break;
    }
    target->depth_owned = MIRROR_TARGET_OWNS_NONE;
    target->used = 0;
}

Mirror *mirror_add(ModelFile *file, const MirrorDesc *desc)
{
    if (mirror_find(file, desc->id)) {
        return 0;
    }
    Mirror *mirror = mirrors;
    unsigned int i;
    for (i = 0; i < MIRRORS; i++, mirror++) {
        if (!mirror->used) {
            break;
        }
    }
    if (i == MIRRORS) {
        return 0;
    }
    mirror->used = 1;
    mirror->id = desc->id;
    mirror->file = file;
    vector_copy(&mirror->point, &desc->point);
    vector_copy(&mirror->normal, &desc->normal);
    vector_copy(&mirror->clear_scale, &desc->clear_scale);
    mirror->bucket = desc->bucket;
    mirror->order = desc->order;
    mirror->unk_164 = desc->unk_44;
    mirror->distance = desc->distance;
    mirror->mirror_target =
        mirror_target_acquire(file, desc->color_item, desc->depth_item);
    return mirror;
}

Mirror *mirror_find(ModelFile *file, int id)
{
    Mirror *mirror = mirrors;
    for (unsigned int i = 0; i < MIRRORS; i++, mirror++) {
        if (mirror->used == 1 && mirror->file == file && mirror->id == id) {
            return mirror;
        }
    }
    return 0;
}

Mirror *mirror_find_id(int id)
{
    Mirror *mirror = mirrors;
    for (unsigned int i = 0; i < MIRRORS; i++, mirror++) {
        if (mirror->used == 1 && mirror->id == id) {
            return mirror;
        }
    }
    return 0;
}

int mirror_queue(int id)
{
    Mirror *mirror = mirror_find_id(id);
    if (!mirror) {
        return -1;
    }
    if (camera_water_state() & CAMERA_WATER_NOW ||
        system_state.frame_count == mirror->queued_frame) {
        return 0;
    }
    mirror->queued_frame = system_state.frame_count;
    int bucket = mirror->bucket;
    int order = mirror->order;
    // @bug logic: if only one to three draw nodes remain, mirror_draw_end never
    // runs. later draws use the mirror's target and reflected camera
    DrawItem item;
    item.argument = (DrawArgument)mirror;
    item.function = DRAW_CALLBACK(mirror_draw_begin);
    item.key.order = order++;
    draw_queue_add(DRAW_GROUP_FRAME, &item, bucket);
    item.function = DRAW_CALLBACK(mirror_stand_ins_queue);
    item.key.order = order++;
    draw_queue_add(DRAW_GROUP_FRAME, &item, bucket);
    item.function = DRAW_CALLBACK(mirror_scene_draw);
    item.key.order = order++;
    draw_queue_add(DRAW_GROUP_FRAME, &item, bucket);
    item.function = DRAW_CALLBACK(mirror_draw_end);
    item.key.order = order;
    draw_queue_add(DRAW_GROUP_FRAME, &item, bucket);
    return 0;
}
