// each node draws one mesh with its own matrix, lights, render states and
// texture animations. the model keeps its nodes in a list
#ifndef MODEL_NODE_H
#define MODEL_NODE_H

#include "game/play.h"
#include "render/texture_animation.h"

struct AlphaFade;
struct ClothSet;
struct Matrix;
struct Mesh;
struct ModelFile;
struct ModelNode;
struct Morph;
struct NodeLight;
struct PassStates;
struct TextureAnimationsOwner;
struct VertexCopies;

#define NODES 2048

struct NodeLighting {
    int count;
    NodeLight *lights; // an array of `count`
    int unk_8; // set to 0. nothing reads it
};

// a model's nodes, in order of mesh
struct ModelNodeList {
    int made; // 1 from node_list_make to model_release
    int unk_4; // set to 0. nothing reads it
    ModelNode *first;
};

struct ModelNode {
    ModelNode *next_of_mesh;
    ModelNode *first_of_next_mesh; // null unless this is its mesh's first
    ModelNodeList *list;
    unsigned int mesh_index; // in MODEL_SECTION_MESHES
    unsigned char used;
    unsigned char shown; // while 0, it isn't drawn or animated
    char pad_12[2];
    Mesh *mesh;
    PassStates *states; // the commands its draw runs, or null
    Matrix *matrix; // its place in the world, or null
    Matrix *inverse; // of matrix, where its mesh keeps_inverse
    union {
        float alpha;
        unsigned int volume_darkness; // for a shadow volume, 0 to 255
    };
    float scale;
    NodeLighting lighting;
    TextureAnimationsOwner *animations;
    VertexCopies *vertex_copies; // chained by next
    Morph *morphs; // chained by next
    ClothSet *cloths; // or null
    int hook_result; // what node_made_hook returned
    AlphaFade *alpha_fades;
    float fade_level; // alpha after completed fades. starts at 1
};

// tick the node's texture animations, unless the world is paused, and queue
// them on its states
inline void node_texture_animations_tick_and_queue(ModelNode *node)
{
    if (node->animations && !world_paused) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
}

// called with each node made, and its file
typedef int (*NodeMadeHook)(ModelNode *node, ModelFile *file);
// called with each node freed
typedef void (*NodeFreedHook)(ModelNode *node);
// called with each node of a walk, which ends when it returns 0
typedef int (*NodeVisitor)(ModelNode *node, void *context);

extern ModelNode nodes[NODES];
extern NodeMadeHook node_made_hook; // or null
extern NodeFreedHook node_freed_hook; // or null

void nodes_clear(void);
// free every node of the list that starts at `first`, with what each holds
void nodes_free(ModelNode *first);
// optionally create one node per mesh before marking the list ready. exhaustion
// returns 0 with a partial list and the ready flag clear
int node_list_make(ModelFile *file, ModelNodeList *list, int make);
// add a node of mesh_index to the list, after any the mesh has. it returns
// null when no node is free or the file has no such mesh
ModelNode *node_add(ModelFile *file, ModelNodeList *list,
                    unsigned int mesh_index);
// unlink the node and free it with its resources
void node_remove(ModelNodeList *list, ModelNode *node);
// return the first node of mesh_index in the list, or null
ModelNode *node_find(ModelNodeList *list, unsigned int mesh_index);
// apply up to GAME_LIGHTS lights and disable the rest
void node_lighting_apply(const NodeLighting *lighting);
// have the device normalize normals while the node's mesh draws. it returns 0
// when the frame has no states or commands left
int node_queue_normalize_normals(ModelNode *node);

#endif
