#include <d3d8types.h>
#include <xbox.h>
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "render/mesh_pass.h"
#include "render/xpr.h"

struct ModelXprReader : RegisteringXprReader {
    ModelXprHeader *model_header; // first_block, read as a ModelXprHeader

    ModelXprReader(XPR_HEADER *header);
    virtual ~ModelXprReader();
};

// whether resource data starts at data_offset instead of after the headers
//
// @hack spelling: compare header + data_offset with header. data_offset != 0
// tests the same condition
static inline int xpr_data_is_apart(const ModelXprReader *reader)
{
#ifdef NGB_ARM64
    return reader->model_header->data_offset != 0;
#else
    return (unsigned int)reader->header + reader->model_header->data_offset !=
           (unsigned int)reader->header;
#endif
}

ModelXprReader::ModelXprReader(XPR_HEADER *header)
    : RegisteringXprReader(header)
{
    // @bug uninitialized: unrecognized XPR magic leaves block_at unset. this
    // reads the first block before checking valid
#ifdef NGB_ARM64
    xpr_reader_next_block(this);
    model_header = ngb::model_header(header);
#else
    model_header = (ModelXprHeader *)xpr_reader_next_block(this);
#endif
}

ModelXprReader::~ModelXprReader()
{
}

#ifdef NGB_ARM64
#define XPR_PROTECT(data, bytes, mode)                                         \
    ngb::model_buffer_access(xpr, data, bytes, mode)
#else
#define XPR_PROTECT(data, bytes, mode) XPhysicalProtect(data, bytes, mode)
#endif

void model_file_xpr_bind(ModelFile *file, XPR_HEADER *xpr)
{
    ModelXprReader *reader = new ModelXprReader(xpr);
    if (!reader->valid) {
        // @bug memory: an invalid XPR leaks the reader
        return;
    }

    D3DTexture *textures = 0;
    if (reader->model_header->texture_count > 0) {
        textures = (D3DTexture *)xpr_reader_next(reader);
        reader->model_header->textures = textures;
        for (unsigned int others = reader->model_header->texture_count - 1;
             others; others--) {
            xpr_reader_next(reader);
        }
    }

    unsigned int mesh_index = 0;
#ifdef NGB_ARM64
    while (MeshRuns *runs =
               ngb::model_runs(xpr, xpr_reader_next_block(reader))) {
#else
    while (MeshRuns *runs = (MeshRuns *)xpr_reader_next_block(reader)) {
#endif
        Mesh *mesh = model_file_mesh(file, mesh_index);
        mesh->runs = runs;
        VertexRun *first = runs->runs;
        VertexRun *run = first;
        for (unsigned int left = runs->count; left; left--, run++) {
            run->vertices = xpr_reader_next(reader);
            for (unsigned int others = run->resource_count - 1; others;
                 others--) {
                xpr_reader_next(reader);
            }
#ifdef NGB_ARM64
            if (!run->indices_marker) {
#else
            if (!run->indices) {
#endif
                run->indices = xpr_reader_next(reader);
            }
        }
        // the materials follow the last run
        Material *material = (Material *)run;
        for (unsigned int i = 0; i < runs->material_count; i++) {
            if (reader->model_header->version == MODEL_XPR_SHOWN_VERSION) {
                material->shown = 1;
            }
            unsigned char *hook = material->hooks;
            if (material->hooks[0] != MATERIAL_HOOKS_END) {
                do {
                    if (*hook == MATERIAL_HOOK_FAR_DEPTH) {
                        mesh->has_far_depth = 1;
                        mesh->parts[i].far_depth = 1;
                    }
                    hook++;
                } while (*hook != MATERIAL_HOOKS_END);
            }
            mesh->parts[i].material = material;
#ifdef NGB_ARM64
            material->run = &first[material->run_index];
#else
            material->run = &first[(unsigned int)material->run];
#endif
            if (material->draw != MATERIAL_DRAW_RUN_INDICES) {
                D3DPushBuffer *push = (D3DPushBuffer *)xpr_reader_next(reader);
                material->push_buffer = push;
                if (!xpr_data_is_apart(reader)) {
#ifdef NGB_ARM64
                    ngb::model_buffer_access(
                        xpr, ngb::resource_data(push), push->Size,
                        PAGE_READWRITE | PAGE_WRITECOMBINE);
#else
                    XPhysicalProtect((void *)push->Data, push->Size,
                                     PAGE_READWRITE | PAGE_WRITECOMBINE);
#endif
                }
            }
            // @hack spelling: the code below looks up stages again for a
            // material that has none. one lookup before the loop covers
            // both places
            TextureStage *stage = material_stage_inline(material, 0);
            for (unsigned int j = 0; j < material->stage_count; j++, stage++) {
                // a texture starts as an index in the XPR, negative for none
#ifdef NGB_ARM64
                int index = stage->texture_index;
#else
                int index = (int)stage->texture;
#endif
                if (index < 0) {
                    stage->texture = 0;
                } else {
                    stage->texture = &textures[index];
                }
            }
            // advance past the texture stages, or just the lighting if no
            // stages follow
            if (!stage) {
                if (material->lit) {
                    material = (Material *)((char *)material->stages +
                                            sizeof(MeshLighting));
                } else {
                    material = (Material *)material->stages;
                }
            } else {
                material = (Material *)stage;
            }
        }
        mesh_index++;
    }
    if (xpr_data_is_apart(reader)) {
        XPR_PROTECT((char *)reader->header + reader->model_header->data_offset,
                    reader->model_header->data_size,
                    PAGE_READWRITE | PAGE_WRITECOMBINE);
    }
    delete reader;
}

void xpr_data_cache(XPR_HEADER *xpr)
{
    ModelXprReader *reader = new ModelXprReader(xpr);
    XPR_HEADER *header = reader->header;
    // @bug logic: unchecked valid lets model_header use an uninitialized
    // block_at
    if (xpr_data_is_apart(reader)) {
        XPR_PROTECT((char *)header + reader->model_header->data_offset,
                    reader->model_header->data_size, PAGE_READWRITE);
    } else {
        // @hack spelling: XPhysicalProtect takes the address from xpr and the
        // sizes from header. header can supply both
        XPR_PROTECT((char *)xpr + header->dwHeaderSize,
                    header->dwTotalSize - header->dwHeaderSize, PAGE_READWRITE);
    }
    delete reader;
}
