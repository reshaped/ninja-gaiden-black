// a Model is an instance of a loaded file. its nodes draw the meshes
#ifndef MODEL_MODEL_H
#define MODEL_MODEL_H

#include <stddef.h>

#include "model/file.h"
#include "model/mesh.h"
#include "model/node.h"

#define MODELS 73

// the last slot stores Model.use one below the usual value, so its low bit
// stays set whether free (-1) or occupied (MODEL_LAST)
#define MODEL_LAST 0x1
#define MODEL_IN_USE 0x2

struct Model {
    ModelFile *file;
    union {
        ModelNodeList nodes;
        struct {
            char pad_4[8];
            ModelNode *first_node; // nodes.first
        };
    };
    int use;
};

extern Model models[MODELS];

// return the model that holds the list
inline Model *node_list_model(ModelNodeList *list)
{
    return (Model *)((char *)list - offsetof(Model, nodes));
}

inline Mesh *model_mesh(Model *model, int index)
{
#ifdef NGB_ARM64
    return model_file_mesh(model->file, index);
#else
    ModelFile *file = model->file;
    Pack *section = *(Pack **)((char *)file + file->pack.offsets);
    return ((Mesh **)((char *)section + section->offsets))[index];
#endif
}
// @hack link: inline keeps the call out of line but preserves the info and
// model registers in unit_skinned_pass_queue
inline int model_mesh_count(Model *model)
{
    return model_file_mesh_count(model->file);
}

// return the info's part_count. the file must have its info
int model_part_count(Model *model);

inline D3DTexture *model_texture(Model *model, int index)
{
    D3DTexture *textures = MODEL_XPR_TEXTURES(
        (ModelXpr *)pack_entry(&model->file->pack, MODEL_SECTION_XPR));
    if (textures == MODEL_TEXTURES_NONE) {
        return 0;
    }
    return &textures[index];
}

PartTreeEntry *model_tree_entry(Model *model, int part);
inline PartTreeEntry *model_tree_entry_inline(Model *model, int part)
{
    return model_file_tree_entry(model->file, part);
}

// node_add, node_remove and node_find on the model's own nodes
inline ModelNode *model_node_add(Model *model, int mesh_index)
{
    return node_add(model->file, &model->nodes, mesh_index);
}
inline void model_node_remove(Model *model, ModelNode *node)
{
    node_remove(&model->nodes, node);
}
inline ModelNode *model_node_first(Model *model, unsigned int mesh_index)
{
    ModelNode *node = model->nodes.first;
    while (node && node->mesh_index < mesh_index) {
        node = node->first_of_next_mesh;
    }
    if (node && node->mesh_index == mesh_index) {
        return node;
    }
    return 0;
}
// return null for a null model
ModelNode *model_node_find(Model *model, unsigned int mesh_index);
inline ModelNode *model_node_find_inline(Model *model, unsigned int mesh_index)
{
    if (!model) {
        return 0;
    }
    ModelNode *node = model->first_node;
    if (mesh_index > model_file_info(model->file)->mesh_count) {
        return 0;
    }
    for (; node; node = node->first_of_next_mesh) {
        if (node->mesh_index == mesh_index) {
            return node;
        }
    }
    return 0;
}

// take a free model for file, and load the file. with `make` set, give the
// model a node for each mesh. it returns null when no model is free. when no
// node is free it returns null too, but the model stays in use until
// models_release_all
Model *model_acquire(ModelFile *file, int make);
// free the model with its nodes and material fades. a free one is left alone
void model_release(Model *model);
void models_release_all(void);

// visit parts in mesh order. returning 0 skips the rest of the current mesh
void model_visit_parts(Model *model, MeshPartVisitor visitor, void *context);

#endif
