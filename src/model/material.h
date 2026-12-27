// a material controls one mesh part. materials follow the vertex runs in the
// model's XPR and vary in size with the number of texture stages
#ifndef MODEL_MATERIAL_H
#define MODEL_MATERIAL_H

#include <d3d8types.h>

#include "render/mesh_pass.h"

struct VertexRun;

// source of the material's triangle strip
enum MaterialDraw {
    MATERIAL_DRAW_PUSH_BUFFER = 0, // its push buffer, run as it is
    MATERIAL_DRAW_PUSH_BUFFER_INDICES = 1, // the indices in that buffer
    MATERIAL_DRAW_RUN_INDICES = 2 // its run's index buffer
};

// the offset of the strip's indices in a push buffer's data, in bytes
#define PUSH_BUFFER_INDICES_OFFSET 0xc

// keep XPR byte offsets on disk. only device submission needs a native
// pointer to the strip
#ifdef NGB_ARM64
#include "model_bindings.h"
#define MATERIAL_INDICES(resource, offset, bytes)                              \
    ngb::resource_indices(resource, offset, bytes)
#else
#define MATERIAL_INDICES(resource, offset, bytes)                              \
    ((const unsigned short *)((resource)->Data + (offset)))
#endif

// a lit material's colors, and the render states that go with them
struct MeshLighting {
    D3DMATERIAL8 material;
    unsigned int specular; // D3DRS_SPECULARENABLE
    unsigned int diffuse_source; // D3DRS_DIFFUSEMATERIALSOURCE
    unsigned int ambient_source; // D3DRS_AMBIENTMATERIALSOURCE
};

// model_file_xpr_bind makes a pointer of run, an index in the file, and sets
// push_buffer. material_draw sets each render state named here to its field
struct Material {
    char unk_0[4];
#ifdef NGB_ARM64
    union {
        unsigned int run_index;
        VertexRun *run;
    };
#else
    VertexRun *run; // the vertices it draws
#endif
    unsigned int stage_count;
    char unk_c[4];
    int draw; // a MaterialDraw
    union {
        D3DPushBuffer *push_buffer;
        // for MATERIAL_DRAW_RUN_INDICES, in bytes into its run's indices
        unsigned int index_offset;
    };
    unsigned int index_bytes; // the strip's length, two bytes an index
    int shown; // while 0, its states are set but no strip is drawn
    int lit; // D3DRS_LIGHTING. a MeshLighting comes before the stages
    int fog; // D3DRS_FOGENABLE, while material_fog_allowed is set
    int alpha_blend; // D3DRS_ALPHABLENDENABLE
    int z_write; // D3DRS_ZWRITEENABLE
    unsigned int cull_mode; // D3DRS_CULLMODE
    unsigned int vertex_blend; // D3DRS_VERTEXBLEND
    unsigned int src_blend; // D3DRS_SRCBLEND
    unsigned int dest_blend; // D3DRS_DESTBLEND
    int stencil_enable; // D3DRS_STENCILENABLE
    int stencil_ref; // D3DRS_STENCILREF
    char unk_48[8];
    // MaterialHooks, up to a MATERIAL_HOOKS_END
    unsigned char hooks[0x10];
    union {
        MeshLighting lighting; // a lit material's. its stages follow it
        TextureStage stages[1]; // an unlit material's, stage_count of them
    };
};

// return a stage of the material, or null for an index past them
TextureStage *material_stage(Material *material, unsigned int index);
// material_stage, inlined
inline TextureStage *material_stage_inline(Material *material,
                                           unsigned int index)
{
    if (index >= material->stage_count) {
        return 0;
    }
    TextureStage *stages = material->stages;
    if (material->lit) {
        stages = (TextureStage *)((char *)stages + sizeof(MeshLighting));
    }
    return &stages[index];
}

// null for an unlit material
inline MeshLighting *material_lighting(Material *material)
{
    if (material->lit) {
        return &material->lighting;
    }
    return 0;
}

#endif
