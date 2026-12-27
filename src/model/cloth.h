// cloth hangs from a node in chains of points. each node gets its own
// simulation for each of the mesh's entries in MODEL_SECTION_CLOTHS
#ifndef MODEL_CLOTH_H
#define MODEL_CLOTH_H

#include <d3d8types.h>

#include "math/vector.h"

struct ClothMesh;
struct Heap;
struct ModelFile;
struct ModelNode;
struct Pack;
struct Unit;

// world positions stored one chain at a time
struct ClothPoint {
    Vector position;
    Vector previous; // the position a step ago
    Vector velocity; // what a step adds to the position
};

// settling_steps before the first placement
#define CLOTH_UNPLACED (-1)

struct Cloth {
    ClothPoint *points; // one for each of its mesh's anchors
    int count;
    // how many more steps it moves less freely for, or CLOTH_UNPLACED
    short settling_steps;
    unsigned char keep_normals; // its normals are the run's own, not rebuilt
    char keep_above; // no loose point falls below the unit's position
    float stiffness; // added to its ClothMesh's
    ClothMesh *mesh;
};

// a node's cloths
struct ClothSet {
    Cloth *cloths;
    char count;
    char hold; // nonzero while the cloths are held still
    char pad_6[2];
    float weight; // added to each ClothMesh's
};

// rest position. the first point in each chain stays pinned, except in
// cloth_keep_out_of_capsule
struct ClothAnchor {
    float position[3]; // in the mesh's space
    unsigned int vertex_count;
    float limit; // the farthest it may lie from the point before it
    // the distances it keeps from the points at its place on adjacent chains
    float before;
    float after;
    float wind; // how much of the wind it takes
    // the indices, in the ClothMesh's vertices, of those that follow it
    unsigned char vertices[0x40];
};

struct ClothVertex {
    float offset[3]; // from its point, in the mesh's space
    unsigned short vertex; // in the node's vertices
    char pad_e[2];
};

// initial vertex normal before adding triangle normals. vertices without a
// StartNormal start at zero
struct StartNormal {
    D3DVECTOR normal;
    unsigned short vertex;
    char pad_e[2];
};

// cloth data in the model file. model_file_cloths_load converts four offsets
// relative to this structure into pointers
struct ClothMesh {
    unsigned int anchor_count; // chain_count * chain_length
    union {
        ClothAnchor *anchors;
        int anchors_offset;
    };
    unsigned int chain_length;
    unsigned int chain_count;
    unsigned int vertex_count;
    union {
        ClothVertex *vertices;
        int vertices_offset;
    };
    unsigned int start_normal_count;
    union {
        StartNormal *start_normals;
        int start_normals_offset;
    };
    unsigned int triangle_count;
    union {
        unsigned short (*triangles)[3]; // in the node's vertices
        int triangles_offset;
    };
    // use the largest cloth scale for the mesh spheres, with a minimum of 1
    float sphere_scale;
    int closed; // the last chain is beside the first
    float weight; // lowers the y velocity each step, and scales the wind
    float velocity_kept; // fraction of velocity retained per step
    // force toward the rest direction from the preceding point
    float stiffness;
};

struct NormalVertex {
    D3DVECTOR position;
    D3DVECTOR normal;
    char unk_18[8];
};

extern Heap *cloth_heap; // what cloths are allocated from

// relocate MODEL_SECTION_CLOTHS once per file. offsets become pointers in place
void model_file_cloths_load(ModelFile *file, Pack *cloths);
// return null for no cloth or a full heap. a partial allocation can omit the
// last cloths. node_cloths_free accepts null
ClothSet *node_cloths_new(ModelFile *file, int mesh);
void node_cloths_free(ClothSet *set);

// cloth nodes alternate between two vertex buffers. call both functions each
// frame. only one writes the current copy. both require cloth and skip nodes
// without vertex copies

// resolve collisions against the unit's shapes and write the current vertices.
// skip while held or paused
//
// the model needs a node for every mesh from Unit.part_count through the last
// shape
void node_cloths_step(Unit *unit, ModelNode *node);
// copy the last frame's vertices to this one's, while the cloths are held or
// the world is paused. it does nothing otherwise
void node_cloth_vertices_keep(ModelNode *node);

// reset and hold affect used parts on visible units. indices >= UNITS select
// all units

// restore the rest pose on the next step
void units_cloths_reset(int index);
// hold the cloths still, or let them go for a hold of 0
void units_cloths_hold_set(int index, int hold);

// a negative cloth selects every cloth. otherwise the index must exist. target
// the first node of mesh_index or, for a negative mesh_index, every node
// visited by unit_parts_visit

// have the cloth's normals rebuilt each step, or kept as the file has them
void unit_cloth_normals_rebuild_set(Unit *unit, short mesh_index, char cloth,
                                    unsigned char rebuild);
// keep the cloth above the unit's position, or let it fall below
void unit_cloth_keep_above_set(Unit *unit, short mesh_index, char cloth,
                               unsigned char keep);

#endif
