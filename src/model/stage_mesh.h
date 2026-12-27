// stages can change material stencil states and vertex colors
#ifndef MODEL_STAGE_MESH_H
#define MODEL_STAGE_MESH_H

#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "stage/stage.h"

// the stencil_ref stage_meshes_stencil_mark gives a mesh's materials
#define MARK_STENCIL_REF 0xfe

// every mesh index below must be in the stage's model

// turn the stencil test off for the materials of the `count` meshes listed,
// with a stencil_ref of 0
void stage_meshes_stencil_disable(Stage *stage, unsigned int count,
                                  int *meshes);
// turn it off likewise, but with a stencil_ref of MARK_STENCIL_REF
void stage_meshes_stencil_mark(Stage *stage, unsigned int count, int *meshes);
// set bits in stencil_ref for each material in the mesh
//
// @hack link: __forceinline in place of inline keeps this call inside
// rail_start
__forceinline void stage_mesh_stencil_set(Stage *stage, int index, int bits)
{
    Mesh *mesh = model_file_mesh(stage->model->file, index);
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->stencil_ref |= bits;
    }
}
// clear bits in the stencil_ref of each material of a mesh
//
// @hack spelling: part stepped beside i, as in stage_mesh_stencil_set
inline void stage_mesh_stencil_clear(Stage *stage, int index, int bits)
{
    Mesh *mesh = model_file_mesh(stage->model->file, index);
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->stencil_ref &= ~bits;
    }
}
// apply each matching vertex colour change once, in place. a missing
// MODEL_EXTRA_VERTEX_COLORS block is harmless. otherwise list must be in range
void stage_vertex_colors_change(int key, int list, Stage *stage);

#endif
