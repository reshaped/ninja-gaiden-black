// segment and sphere tests against stage pieces and objects in active rooms.
// the probes in collision/probe.h set up and run these queries
#ifndef COLLISION_QUERY_H
#define COLLISION_QUERY_H
#include "math/matrix.h"
#include "math/vector.h"

struct CollisionMesh;
struct Edge;

// flags select which meshes to test
#define QUERY_STAGES 0x1
#define QUERY_OBJECTS 0x2

// kinds identify the source of each hit
#define QUERY_HIT_STAGE 1
#define QUERY_HIT_OBJECT 2

// maximum hits per query
#define QUERY_HITS 32

// hits along the segment, nearest first. each output array must be null or hold
// at least capacity entries
struct SegmentQuery {
    const float *from;
    const float *to;
    unsigned char *kinds; // a QUERY_HIT_
    // index in stages for stage hits or units for object hits
    unsigned char *indexes;
    unsigned char *parts; // piece within a stage or part within an object
    Vector *points;
    Vector *normals; // triangle normals
    float *distances; // from the segment's start
    unsigned short *surfaces; // a surface word (collision/mesh.h)
    unsigned char flags;
    unsigned char mode; // a MESH_ mode
    // skip passable meshes and include MESH_KIND_SIGHT_ONLY and
    // MESH_KIND_SIGHT_AND_FOES
    unsigned char sight;
    // skip passable meshes and mesh kinds 8 through 13
    unsigned char pass_8_to_13;
    unsigned char skip; // unused
    unsigned char capacity;
};

// common hit fields have the same meaning as in SegmentQuery
struct SphereQuery {
    const float *sphere; // centre x, y, z and radius
    unsigned char *kinds;
    unsigned char *indexes;
    unsigned char *parts;
    Vector *points;
    Vector *normals;
    // radius minus distance from centre to hit. sphere_query_run_facing adds
    // the distance instead for hits from behind
    float *depths;
    unsigned short *surfaces;
    // triangle vertices in the first three rows of each aligned matrix
    Matrix *corners;
    unsigned char flags;
    unsigned char mode;
    unsigned char sight;
    // object index to skip in sphere_query_run_facing, or UNITS to test all
    unsigned char skip;
    unsigned char capacity;
};

// open stage edges inside the sphere. each output array must be null or hold at
// least capacity entries
struct EdgeQuery {
    const Vector *sphere;
    unsigned char *kinds;
    Vector *points; // closest point on each edge to the centre
    Edge *edges;
    float *distances; // from the sphere's centre to the point
    unsigned char flags;
    unsigned char skip; // only skips object parts, which yield no edges
    // see piece_edges_near in collision/edge.h for kind and side
    unsigned char kind;
    unsigned char side;
    unsigned char capacity;
};

// each query changes the current matrix and returns the number of hits written

// segment_query_run and sphere_query_run use the last mesh lists built by
// placed_meshes_collect_objects and placed_meshes_collect_pieces.
//
// probe_unit (collision/probe.h) affects filtering. SIDE_FOE characters can hit
// MESH_KIND_SIGHT_AND_FOES. items can hit only surfaces allowed by
// item_may_meet_surface.
//
// leave all outputs null to test every mesh kind and return nonzero on any hit
unsigned char segment_query_run(SegmentQuery *query);
unsigned char sphere_query_run(SphereQuery *query);
// scan active rooms directly for triangles whose normals oppose direction. no
// mesh lists required
unsigned char sphere_query_run_facing(SphereQuery *query,
                                      const float *direction);
// edges arrive in discovery order. closer edges can be lost after QUERY_HITS
unsigned char edge_query_run(EdgeQuery *query);

struct PlacedMesh {
    CollisionMesh *mesh;
    unsigned short part; // object part or stage piece index
    unsigned char index; // index in units or stages
};

// rebuild these lists whenever a room, object part or stage piece becomes
// active or inactive. each holds PLACED_MESHES entries with no bounds check
#define PLACED_MESHES 128
void placed_meshes_collect_objects(void);
void placed_meshes_collect_pieces(void);

#endif
