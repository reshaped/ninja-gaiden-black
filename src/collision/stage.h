#ifndef COLLISION_STAGE_H
#define COLLISION_STAGE_H
#include "collision/edge.h"
#include "math/box.h"
#include "math/matrix.h"

// shared edge capacity for all pieces of one stage
#define STAGE_EDGES 0x200

// populated by stage_collision_place
struct PieceCollision {
    Matrix matrix; // mesh to world
    Matrix inverse;
    AxisBox box; // world bounds
    unsigned char placed; // 1 once matrix, inverse and box are set
    char pad_a1[15];
    // half-open range in the stage's edge array. both indices are EDGE_NONE
    // before placement or if the mesh is absent
    unsigned short edge_first;
    unsigned short edge_end;
    char pad_b4[12];
};

struct StageCollision {
    Edge edges[STAGE_EDGES];
    PieceCollision pieces[1]; // one per piece
};

#endif
