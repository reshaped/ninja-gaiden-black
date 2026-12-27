#ifndef COLLISION_MESH_H
#define COLLISION_MESH_H
#include "math/box.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"

// indices into the group's point and plane arrays
struct CollisionTriangle {
    unsigned short corners[3];
    unsigned short plane;
};

// triangles in a group share one surface kind. points, planes and next are byte
// offsets from the start of the mesh
struct CollisionMeshGroup {
    unsigned short triangle_count;
    char unk_2[6];
    int points; // array of vectors
    // unit normal in xyz. signed distance from p is dot(normal, p) + w
    int planes;
    int next; // next group offset
    char pad_14[12];
    AxisBox box; // bounds in mesh coordinates
    int kind; // low byte of the surface word
    char unk_44[12];
    CollisionTriangle triangles[1]; // triangle_count entries
};

// coordinates are local to the object part or stage piece
struct CollisionMesh {
    char unk_0[6];
    unsigned short group_count;
    unsigned char kind; // encoded in bits 8..14 of the surface word
    // sight and pass_8_to_13 queries skip passable meshes
    unsigned char passable;
    char pad_a[6];
    AxisBox box; // mesh bounds
    CollisionMeshGroup groups[1]; // group_count variable-size groups
};

// surface word returned on a hit
#define SURFACE_GROUP_KIND 0x00ff
#define SURFACE_MESH_KIND 0x7f00
#define SURFACE_PASSABLE 0x8000
#define SURFACE_MESH_KIND_SHIFT 8
#define SURFACE_PASSABLE_SHIFT 15
#define SURFACE_MESH_KIND_OF(surface)                                          \
    (((surface) & SURFACE_MESH_KIND) >> SURFACE_MESH_KIND_SHIFT)

// queries report this group, but column rest and ground probes ignore it
#define GROUP_KIND_PASSED_OVER 3
// entering this group can leave a brink between two adjoining faces
#define GROUP_BRINK_BEYOND 0x18

#define MESH_KIND_NOT_GROUND 8 // excluded by unit_ground_below
// visible to sight queries and queries without outputs
#define MESH_KIND_SIGHT_ONLY 12
// also visible to probes for SIDE_FOE characters
#define MESH_KIND_SIGHT_AND_FOES 13
// actor and particle decals skip these mesh kinds
#define MESH_KIND_IS_7_TO_12(kind)                                             \
    ((kind) == 7 || (kind) == 8 || (kind) == 9 || (kind) == 10 ||              \
     (kind) == 11 || (kind) == 12)

// collision section or null. each entry points to a mesh
inline ModelFile *model_file_collision(ModelFile *file)
{
    return (ModelFile *)pack_child_at(&file->pack, MODEL_SECTION_COLLISION);
}

// unchecked index. a missing section or empty entry returns null
inline CollisionMesh *model_file_collision_mesh(ModelFile *file,
                                                unsigned short index)
{
    ModelFile *section = model_file_collision(file);
    CollisionMesh *result;
    if (section) {
        result = (CollisionMesh *)pack_entry(&section->pack, index);
    } else {
        result = 0;
    }
    return result;
}

// null for a missing model
inline CollisionMesh *model_collision_mesh(Model *model, unsigned short index)
{
    CollisionMesh *result = 0;
    if (model) {
        result = model_file_collision_mesh(model->file, index);
    }
    return result;
}

// return false without changing out if the mesh is missing
bool model_mesh_box(Model *model, unsigned short index, AxisBox *out);

// front-face tests require the segment to approach from the front or the sphere
// centre to lie in front of the plane
#define MESH_FRONT 0
#define MESH_EITHER_SIDE 1

// padding on each side of a bounding box
#define MESH_BOX_MARGIN 0.05F

// nearest hits in world coordinates, unsorted. valid only after a successful
// test with test_only clear
#define MESH_SLOTS 32
extern int mesh_slots_used[MESH_SLOTS]; // 1 for an occupied slot
// measured from the segment start or sphere centre
extern float mesh_slot_distances_squared[MESH_SLOTS];
// segment length or sphere radius minus distance to the hit. for a centre
// behind the triangle, mesh_sphere_hits_facing adds the distance instead
extern float mesh_slot_depths[MESH_SLOTS];
extern unsigned char mesh_slot_kinds[MESH_SLOTS];
extern unsigned char mesh_slot_passable[MESH_SLOTS];
extern unsigned char mesh_slot_group_kinds[MESH_SLOTS];
extern Vector mesh_slot_points[MESH_SLOTS];
extern Vector mesh_slot_normals[MESH_SLOTS];
// triangle vertices in rows 0..2
extern Matrix mesh_slot_corners[MESH_SLOTS];
// valid only after a hit
extern unsigned char mesh_hit_passable;

// object parts have neither a stage nor a piece
#define MESH_NO_STAGE 0xff
#define MESH_NO_PIECE 0xffff

// return 1 on a hit, 0 on a miss. test_only stops at the first hit without
// filling slots. all tests change the current matrix. segment endpoints are xyz
// triples and spheres store radius after xyz. spheres near obtuse corners can
// miss a triangle
//
// for object parts pass MESH_NO_STAGE and MESH_NO_PIECE. matrix supplies
// rotation and position supplies translation. the test sets position[3] to 1
//
// for stage pieces use the stage and piece indices. place PieceCollision first.
// a stage without collision never hits. stage tests ignore position and only
// mesh_sphere_hits_facing reads matrix
//
// align matrix whenever the test reads it

int mesh_segment_hits(unsigned char stage, unsigned short piece,
                      unsigned char mode, const float *from, const float *to,
                      float *position, const Matrix *matrix, char test_only,
                      CollisionMesh *mesh);
int mesh_sphere_hits(unsigned char stage, unsigned short piece,
                     unsigned char mode, const float *sphere, float *position,
                     const Matrix *matrix, char test_only, CollisionMesh *mesh);
// test only triangles whose normals oppose direction. a missing model or mesh
// returns 0. leave matrix translation at zero because this transforms normals
// as points
int mesh_sphere_hits_facing(const float *sphere, Model *model,
                            unsigned char stage, unsigned short piece,
                            unsigned char mode, unsigned short index,
                            float *position, const Matrix *matrix,
                            char test_only, const float *direction);

#endif
