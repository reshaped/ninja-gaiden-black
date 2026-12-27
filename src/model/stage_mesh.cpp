#include <d3d8.h>
#include <d3d8types.h>
#include "file/pack.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/stage_mesh.h"
#include "stage/stage.h"

// MODEL_EXTRA_VERTEX_COLORS's magic, "VCOL" then "0001"
#define VERTEX_COLORS_TAG 0x4c4f4356
#define VERTEX_COLORS_VERSION 0x31303030

// the mesh that ends a list of changes
#define VERTEX_COLOR_CHANGES_END (-1)

// diffuse colour changes for a single mesh
struct VertexColorChange {
    float scale[4]; // red, green, blue and alpha
    float add[4]; // truncate each offset before adding it
    int mesh; // or VERTEX_COLOR_CHANGES_END
    int key; // stage_vertex_colors_change selector
    int done;
    int pad_2c;
};

int fvf_diffuse_index(unsigned int fvf);

void stage_meshes_stencil_disable(Stage *stage, unsigned int count, int *meshes)
{
    for (unsigned int i = 0; i < count; i++) {
        int index = meshes[i];
        Mesh *mesh = model_file_mesh(stage->model->file, index);
        for (unsigned int j = 0; j < mesh->part_count; j++) {
            // @hack redundant: repeat the lookup even though mesh holds
            // the result
            Material *material =
                model_file_mesh(stage->model->file, index)->parts[j].material;
            material->stencil_enable = 0;
            material->stencil_ref = 0;
        }
    }
}

void stage_meshes_stencil_mark(Stage *stage, unsigned int count, int *meshes)
{
    for (unsigned int i = 0; i < count; i++) {
        int index = meshes[i];
        Mesh *mesh = model_file_mesh(stage->model->file, index);
        for (unsigned int j = 0; j < mesh->part_count; j++) {
            // @hack redundant: repeat the lookup even though mesh holds
            // the result
            Material *material =
                model_file_mesh(stage->model->file, index)->parts[j].material;
            material->stencil_enable = 0;
            material->stencil_ref = MARK_STENCIL_REF;
        }
    }
}

// change the diffuse colors of one mesh's vertices as a VertexColorChange's
// scale and add say, each channel held from 0 to 255. it always returns 0
int stage_mesh_colors_scale(Stage *stage, const float *scale, const float *add,
                            unsigned int index)
{
    ModelFile *file = stage->model->file;
    ModelFileInfo *info = model_file_info(file);
    float scale_alpha = scale[3];
    float scale_red = scale[0];
    float scale_green = scale[1];
    float scale_blue = scale[2];
    int add_alpha = (int)add[3];
    int add_red = (int)add[0];
    int add_green = (int)add[1];
    int add_blue = (int)add[2];
    if (index >= info->mesh_count) {
        return 0;
    }
    MeshRuns *runs = model_file_mesh(file, index)->runs;
    for (unsigned int i = 0; i < runs->count; i++) {
        VertexRun *run = &runs->runs[i];
        int diffuse = fvf_diffuse_index(run->vertex_shader);
        if (diffuse < 0) {
            continue;
        }
        unsigned char *vertices = vertex_buffer_lock(run->vertices);
        // @hack spelling: an empty run is skipped before the loop and count is
        // reloaded after each step although the loop condition j <
        // run->vertex_count handles both
        unsigned int j = 0;
        unsigned int count = run->vertex_count;
        if (count <= j) {
            continue;
        }
        // @hack spelling: the green, red and alpha scales pass through
        // conditionals that always pick the scale, twice for red. red and alpha
        // also bind to references. the loop can use the scales directly
        const float green_chosen = (float)(true ? scale_green : 0.0);
        for (; j < count; j++, count = run->vertex_count) {
            unsigned int *vertex = (unsigned int *)(vertices + run->stride * j);
            unsigned int color = vertex[diffuse];
            int alpha = color >> 24;
            int red = (color >> 16) & 0xff;
            int green = (color >> 8) & 0xff;
            int blue = color & 0xff;
            const float &red_chosen = (float)(true ? scale_red : 0.0);
            const float &alpha_chosen = (float)(true ? scale_alpha : 0.0);
            alpha = (int)(alpha * alpha_chosen) + add_alpha;
            red = (int)(red * (float)(true ? red_chosen : 0.0)) + add_red;
            green = (int)(green * green_chosen) + add_green;
            blue = (int)(blue * scale_blue) + add_blue;
            // @hack spelling: clamp negative channels with a conditional
            // expression after the upper bound check
            if (alpha > 255) {
                alpha = 255;
            }
            alpha = alpha < 0 ? 0 : alpha;
            if (red > 255) {
                red = 255;
            }
            red = red < 0 ? 0 : red;
            if (green > 255) {
                green = 255;
            }
            green = green < 0 ? 0 : green;
            if (blue > 255) {
                blue = 255;
            }
            blue = blue < 0 ? 0 : blue;
            vertex[diffuse] = (alpha << 24) | (red << 16) | (green << 8) | blue;
        }
    }
    return 0;
}

void stage_vertex_colors_change(int key, int list, Stage *stage)
{
    ModelFile *file = stage->model->file;
    Pack *extras = pack_child(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return;
    }
    Pack *block = pack_child(extras, MODEL_EXTRA_VERTEX_COLORS);
    if (!block) {
        return;
    }
    if (block->magic_words[0] != VERTEX_COLORS_TAG) {
        return;
    }
    if (block->magic_words[1] != VERTEX_COLORS_VERSION) {
        return;
    }
    VertexColorChange *change = (VertexColorChange *)pack_entry(block, list);
    if (!change) {
        return;
    }
    while (change->mesh != VERTEX_COLOR_CHANGES_END) {
        if (!change->done && change->key == key) {
            stage_mesh_colors_scale(stage, change->scale, change->add,
                                    change->mesh);
            change->done = 1;
        }
        change++;
    }
}

// diffuse colour offset in 32-bit words, or -1 if the format has none
int fvf_diffuse_index(unsigned int fvf)
{
    // @hack spelling: each bit is tested against a 0 on the left although !(fvf
    // & D3DFVF_DIFFUSE) and fvf & D3DFVF_NORMAL express the tests directly
    if (0 == (fvf & D3DFVF_DIFFUSE)) {
        return -1;
    }
    int index = 0;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ:
        index = 3;
        break;
    case D3DFVF_XYZRHW:
        index = 4;
        break;
    case D3DFVF_XYZB1:
        index = 4;
        break;
    case D3DFVF_XYZB2:
        index = 5;
        break;
    case D3DFVF_XYZB3:
        index = 6;
        break;
    case D3DFVF_XYZB4:
        index = 7;
        break;
    }
    if (0 != (fvf & D3DFVF_NORMAL)) {
        index += 3;
    }
    return index;
}
