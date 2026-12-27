// an open edge belongs to exactly one triangle of a given group kind. stage
// pieces keep these edges for sphere queries
#ifndef COLLISION_EDGE_H
#define COLLISION_EDGE_H
#include "math/matrix.h"
#include "math/vector.h"

struct Model;

#define EDGE_NONE 0xffff // no edge

struct EdgeSide {
    Vector normal; // plane with normal in xyz
    Vector across; // opposite vertex
    unsigned char set; // 1 if this side has a triangle
    unsigned char kind; // group kind
    char pad_22[14];
};

struct Edge {
    // endpoint coordinates truncated toward zero to three decimal places
    Vector a;
    Vector b;
    // side 0 always exists on an active edge. side 1 records a second triangle
    // with a higher group kind
    EdgeSide sides[2];
    unsigned char used;
    unsigned char single; // set only while mesh_edges_build gathers edges
    char pad_82[14];
};

#define EDGES_PER_KIND 64

// append after existing edges and return the range [*first, *end). capacity
// goes unchecked. a missing mesh sets both indices to EDGE_NONE. a null model
// leaves them unchanged
//
// only selected kinds contribute up to EDGES_PER_KIND each. an edge open in two
// kinds appears once, lower kind first
void mesh_edges_build(Model *model, unsigned short mesh, Edge *out,
                      unsigned short *first, unsigned short *end);

#define PIECE_EDGES_NEAR 32

// filter the opposite side by group kind or one of these special values
#define EDGE_OTHER_SIDE_ANY 0 // no restriction
#define EDGE_OTHER_SIDE_OTHER_KIND 0xff // any second triangle

// find open edges inside the sphere with a matching kind and opposite side.
// return the number of nearest edges found, in no particular order
//
// allow PIECE_EDGES_NEAR entries in each array. edges receives world
// coordinates. points and distances_squared measure from the sphere centre
//
// only stage pieces have edges. align the piece matrix and clear its
// translation because normals transform as points. changes the current matrix
int piece_edges_near(Model *model, unsigned short piece, unsigned char stage,
                     const Vector *sphere, unsigned short mesh,
                     const Matrix *matrix, unsigned char kind,
                     unsigned char side, float *distances_squared,
                     Vector *points, Edge *edges);

#endif
