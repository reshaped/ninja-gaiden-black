// each mesh has a position in the model hierarchy and a command for its node.
// each part pairs a material with a vertex run
#ifndef MODEL_MESH_H
#define MODEL_MESH_H

#include <d3d8types.h>

#include "collision/box.h"
#include "math/vector.h"

struct Material;
struct Matrix;
struct Model;
struct PassStates;

// Mesh.kind. a unit's parts, the first two kinds, come first in its model
enum MeshKind {
    MESH_KIND_PART = 0, // a part left out of the motion, with those below it
    MESH_KIND_PLACED_PART = 1, // a part that the motion places
    MESH_KIND_FOCUS_SHADOW = 2, // drawn only into the focus shadow buffer
    // drawn only as the unit's shadow volume, placed upright
    MESH_KIND_SHADOW_VOLUME = 3,
    MESH_KIND_JOINT = 4, // placed by node_joint_place
    MESH_KIND_COMMAND = 5 // its node carries out its MeshCommand
};

// MeshCommand.kind
enum MeshCommandKind {
    MESH_COMMAND_SHOW = 1, // shows the node, or hides it for a value of 0
    MESH_COMMAND_HIDE = 2,
    MESH_COMMAND_AFTERIMAGES = 3, // draws a part's after-images instead
    MESH_COMMAND_LOOK = 4, // turns by one of the unit's looks
    MESH_COMMAND_SPIN = 5, // turns by a MeshSpin
    MESH_COMMAND_AIM = 6, // turns by a MeshAim
    MESH_COMMAND_SWING = 7, // swings in the style its value names
    MESH_COMMAND_TILT = 8, // tilts, paired with another node's tilt
    MESH_COMMAND_EXTRA_NODES = 9, // draws a MeshExtra's nodes instead
    MESH_COMMAND_ROTATE = 10 // turns by the mesh's angles, z first
};

// how a MESH_COMMAND_SPIN turns. a still one turns by the command's three
// angles, and the others about one axis, further each step
enum MeshSpin {
    MESH_SPIN_Y_SLOW = 0, // a degree a step
    MESH_SPIN_Y_FAST = 1, // 13 degrees a step
    MESH_SPIN_X_FAST_A = 2, // 19 degrees a step
    MESH_SPIN_X_FAST_B = 3, // 19 degrees a step
    MESH_SPIN_STILL_XYZ = 4, // about x, then y, then z
    MESH_SPIN_STILL_ZYX = 5, // about z, then y, then x
    MESH_SPIN_Y = 6, // by the command's speed a step
    MESH_SPIN_X = 7, // by the command's speed a step
    MESH_SPIN_Z = 8 // by the command's speed a step
};

// target of MESH_COMMAND_AIM. MESH_AIM_PITCH_ modes rotate the node around x
// and return it to level when the player moves behind it
enum MeshAim {
    MESH_AIM_GLARE = 2, // nodes of its own, two of which face the camera
    MESH_AIM_PAIR = 4, // two nodes of its own, which look ahead in a scene
    MESH_AIM_NONE = 6,
    // -30 to 5 degrees at 0.25 degrees per step. hold within 2.5 degrees of the
    // target. return to level outside move_subclass 1
    MESH_AIM_PITCH_SLOW = 8,
    MESH_AIM_PITCH_HIGH = 10, // -10 to 60 degrees, 0.5 degrees per step
    MESH_AIM_PITCH_LOW = 12, // -50 to 30 degrees, 0.5 degrees per step
    // as MESH_AIM_PITCH_LOW, but level while the unit has no carrier
    MESH_AIM_PITCH_LOW_HELD = 14
};

// the nodes a MESH_COMMAND_EXTRA_NODES draws
enum MeshExtra {
    MESH_EXTRA_CHAIN_WHEELS = 0, // 16, turned as the unit's sides move
    MESH_EXTRA_CHAIN_LINKS = 1, // a chain round those wheels
    MESH_EXTRA_PART_COPIES = 2 // a mesh on each of the parts 1 to 6
};

// command and joint meshes use 0x10000 angle units per turn
struct MeshCommand {
    union {
        int kind; // a MeshCommandKind
        // the index of its offset in joint.cpp's joint_offsets
        int joint_offset_index;
    };
    union {
        short value; // whether MESH_COMMAND_SHOW shows, or a swing's style
        // a MeshSpin, MeshAim or MeshExtra, the part whose after-images are
        // drawn, the look turned by, or a MESH_COMMAND_HIDE's break groups,
        // four bits each
        int variant;
        float scale; // of a joint's offset
    };
    union {
        struct {
            int angle; // how far the spin has turned
            int speed; // added to it each step
        };
        short angles[3]; // a still spin's
    };
};

// a run of vertices. model_file_xpr_bind points it at the XPR's buffers
struct VertexRun {
    unsigned int vertex_shader; // an FVF, for the fixed pipeline
#ifdef NGB_ARM64
    int copies_mark;
    D3DResource *copies_source;
#else
    union {
        // a nonzero mark gives each node private vertex copies for rewriting
        int copies_mark;
        // the run's own buffer, once a node has had copies. vertices points to
        // a copy until the copies are released
        D3DResource *copies_source;
    };
#endif
    D3DResource *vertices;
    unsigned int vertex_count;
    unsigned int stride; // in bytes
    unsigned int resource_count; // in the XPR, the vertex buffer first
#ifdef NGB_ARM64
    unsigned int indices_marker;
#endif
    D3DResource *indices; // null on disc if the XPR holds the indices
    char unk_1c[4];
};

// starts at VertexRun.copies_mark and extends into the next run's vertex_shader
//
// @hack type: mesh_vertex_copies_make treats the run as VertexRunCopies
struct VertexRunCopies {
    union {
        int copies_mark;
        D3DResource *copies_source;
    };
    D3DResource *vertices;
    unsigned short vertex_count; // low half of VertexRun.vertex_count
    char pad_a[2];
    unsigned short stride; // low half of VertexRun.stride
    char pad_e[0x12];
};

// one variable-length material per part follows the vertex runs in the XPR.
// each texture stage extends the material
struct MeshRuns {
    char block_head[8]; // the block's mark and size (render/xpr.h)
    unsigned int count;
    union {
        struct {
            unsigned int material_count;
            VertexRun runs[1]; // count of them
        };
        struct {
            char pad_c[8];
            VertexRunCopies copy_runs[1]; // the same runs
        };
    };
};

struct MeshPart {
    union {
        unsigned short word; // unk_0 and pass, read as one
        struct {
            unsigned char unk_0;
            unsigned char pass; // a MESH_PASS_, one bit
        };
    };
    unsigned char sort_key; // its DrawKey.order, in a bucket sorted by order
    char far_depth; // its material has MATERIAL_HOOK_FAR_DEPTH
    Material *material;
    char unk_8[8];
    Vector sphere; // a centre and, in w, a radius
};

// an entry of MODEL_SECTION_MESHES
struct Mesh {
    char unk_0[3];
    // while 0, model_file_mesh_sphere_scale makes a mesh scale of 0 into 1
    char keeps_zero_scale;
    char unk_4[4];
    union {
        unsigned int part_count;
        int part_count_signed;
    };
    int kind; // a MeshKind
    unsigned char unk_10; // some stages set it to 0. nothing reads it
    unsigned char passes; // its parts' passes, ORed
    unsigned char queued_by_part; // each part in view is queued by itself
    unsigned char has_far_depth; // a part has far_depth
    MeshRuns *runs;
    float scale; // the factor model_file_mesh_sphere_scale last applied
    // retain the inverse matrix for cloth meshes and shapes that block cloth
    char keeps_inverse;
    char unk_1d[3];
    MeshCommand command;
    union {
        float offset[3]; // from its parent part
        Vector offset_vector;
    };
    float angles[3]; // in radians
    char unk_4c[0x14];
    AxisBox box;
    union {
        Vector sphere; // a centre and, in w, a radius
        float centre[3];
    };
    MeshPart parts[1]; // part_count of them
};

// the part model_visit_parts is at
struct MeshPartVisit {
    Model *model;
    Mesh *mesh;
    MeshPart *part;
    int mesh_index;
    int part_index;
};

// return 0 to skip this mesh's remaining parts
typedef int (*MeshPartVisitor)(MeshPartVisit *visit, void *context);

// a MeshPartVisitor: give a lit part's material the emissive color at
// `color`, three floats. it returns 1
int mesh_part_emissive_set(MeshPartVisit *visit, void *color);

// use world for placement and multiply material alpha by alpha. states is
// optional. draw only on the last step of a frame
//
// @bug logic: with mesh-wide draw commands, mesh_draw and mesh_draw_pass can
// reuse the previous part's commands on a part without PassStates

void mesh_draw(Mesh *mesh, const Matrix *world, PassStates *states,
               float alpha);
// draw the parts whose pass is `pass`, a MESH_PASS_
void mesh_draw_pass(const Matrix *world, Mesh *mesh, PassStates *states,
                    unsigned char pass, float alpha);
// draw one part
void mesh_part_draw(Mesh *mesh, const Matrix *world, PassStates *states,
                    int part, float alpha);

#endif
