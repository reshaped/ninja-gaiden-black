// gather open edges by group kind before testing nearby stage pieces

#include <stddef.h>
#include "collision/box.h"
#include "collision/edge.h"
#include "collision/mesh.h"
#include "collision/stage.h"
#include "math/float.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "stage/stage.h"

// entries at or above this value end edge_block_kinds
#define EDGE_KIND_END 0x21
#define EDGE_BLOCKS 12
#define EDGE_BLOCK_NONE 0xff

struct EdgeBlock {
    Edge edges[EDGES_PER_KIND];
};

// one block per group kind that retains open edges
unsigned char edge_block_kinds[EDGE_BLOCKS + 1] = {
#include "collision/mesh_edge/edge_block_kinds.inc"
};

EdgeBlock edge_blocks[EDGE_BLOCKS];

void edge_blocks_clear(EdgeBlock *blocks);
// store the first triangle on the edge. a second triangle in either direction
// makes it an interior edge. full blocks discard new edges
void edge_add(const Vector *a, const Vector *b, const Vector *plane,
              const Vector *across, unsigned char kind, unsigned char index);
// merge shared open edges into the lower kind's block. keep the higher kind's
// triangle as side 1
void edges_pair(void);
void edges_take_single(Edge *out, unsigned short *first, unsigned short *end);
// block index or EDGE_BLOCK_NONE
unsigned char edge_block_index(int kind);

static inline void edge_clear(Edge *edge)
{
    edge->used = 0;
    edge->single = 0;
    edge->sides[0].set = 0;
    edge->sides[1].set = 0;
}

static inline float truncate_to_thousandth(float x)
{
    return float_to_int(x * 1000.0F) * 0.001F;
}

void mesh_edges_build(Model *model, unsigned short mesh, Edge *out,
                      unsigned short *first, unsigned short *end)
{
    if (!model) {
        return;
    }
    ModelFile *section = model_file_collision(model->file);
    CollisionMesh *collision_mesh =
        section ? (CollisionMesh *)pack_entry(&section->pack, mesh) : 0;
    *first = EDGE_NONE;
    *end = EDGE_NONE;
    if (!collision_mesh) {
        return;
    }
    const char *at =
        (const char *)collision_mesh + offsetof(CollisionMesh, group_count);
    unsigned short group_count = *(const unsigned short *)at;
    at +=
        offsetof(CollisionMesh, groups) - offsetof(CollisionMesh, group_count);
    edge_blocks_clear(edge_blocks);
    for (unsigned short i = 0; i < group_count; i++) {
        unsigned short triangle_count = *(const unsigned short *)at;
        at += offsetof(CollisionMeshGroup, points) -
              offsetof(CollisionMeshGroup, triangle_count);
        int points_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, planes) -
              offsetof(CollisionMeshGroup, points);
        int planes_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, next) -
              offsetof(CollisionMeshGroup, planes);
        int next_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, kind) -
              offsetof(CollisionMeshGroup, next);
        int kind = *(const int *)at;
        const char *kind_at = at;
        at = (const char *)collision_mesh + next_offset;
        const Vector *planes =
            (const Vector *)((const char *)collision_mesh + planes_offset);
        const Vector *points =
            (const Vector *)((const char *)collision_mesh + points_offset);
        unsigned char index = edge_block_index(kind);
        if (index == EDGE_BLOCK_NONE) {
            continue;
        }
        const CollisionTriangle *triangles =
            (const CollisionTriangle *)(kind_at +
                                        offsetof(CollisionMeshGroup,
                                                 triangles) -
                                        offsetof(CollisionMeshGroup, kind));
        for (unsigned short j = 0; j < triangle_count; j++) {
            const CollisionTriangle *triangle = &triangles[j];
            const Vector *corners[3] = {&points[triangle->corners[0]],
                                        &points[triangle->corners[1]],
                                        &points[triangle->corners[2]]};
            const Vector *plane = &planes[triangle->plane];
            // open[c] marks an edge from corner c to the next that no other
            // triangle in this group shares
            bool open[3];
            open[0] = open[1] = open[2] = true;
            for (unsigned short k = 0; k < triangle_count; k++) {
                if (k == j) {
                    continue;
                }
                const CollisionTriangle *other = &triangles[k];
                bool shared[3];
                shared[0] = shared[1] = shared[2] = false;
                if (triangle->corners[0] == other->corners[0] ||
                    triangle->corners[0] == other->corners[1] ||
                    triangle->corners[0] == other->corners[2]) {
                    shared[0] = true;
                }
                if (triangle->corners[1] == other->corners[0] ||
                    triangle->corners[1] == other->corners[1] ||
                    triangle->corners[1] == other->corners[2]) {
                    shared[1] = true;
                }
                if (triangle->corners[2] == other->corners[0] ||
                    triangle->corners[2] == other->corners[1] ||
                    triangle->corners[2] == other->corners[2]) {
                    shared[2] = true;
                }
                if (shared[0] && shared[1]) {
                    open[0] = false;
                }
                if (shared[1] && shared[2]) {
                    open[1] = false;
                }
                if (shared[2] && shared[0]) {
                    open[2] = false;
                }
            }
            if (open[0]) {
                edge_add(corners[0], corners[1], plane, corners[2], kind,
                         index);
            }
            if (open[1]) {
                edge_add(corners[1], corners[2], plane, corners[0], kind,
                         index);
            }
            if (open[2]) {
                edge_add(corners[2], corners[0], plane, corners[1], kind,
                         index);
            }
        }
    }
    edges_pair();
    edges_take_single(out, first, end);
}

void edge_blocks_clear(EdgeBlock *blocks)
{
    for (int kind = 0; kind < EDGE_KIND_END; kind++) {
        unsigned char index = edge_block_index(kind);
        if (index == EDGE_BLOCK_NONE) {
            continue;
        }
        EdgeBlock *block = &blocks[index];
        for (int i = 0; i < EDGES_PER_KIND; i++) {
            if (block->edges[i].used) {
                edge_clear(&block->edges[i]);
            }
        }
    }
}

void edge_add(const Vector *a, const Vector *b, const Vector *plane,
              const Vector *across, unsigned char kind, unsigned char index)
{
    Vector from;
    Vector to;
    from.x = truncate_to_thousandth(a->x);
    from.y = truncate_to_thousandth(a->y);
    from.z = truncate_to_thousandth(a->z);
    from.w = 1.0F;
    to.x = truncate_to_thousandth(b->x);
    to.y = truncate_to_thousandth(b->y);
    to.z = truncate_to_thousandth(b->z);
    to.w = 1.0F;
    Edge *edge = edge_blocks[index].edges;
    for (int i = 0; i < EDGES_PER_KIND; edge++, i++) {
        if (!edge->used) {
            edge->used = 1;
            edge->single = 1;
            edge->a = from;
            edge->b = to;
            EdgeSide *side = &edge->sides[0];
            side->set = 1;
            side->kind = kind;
            side->normal = *plane;
            side->across = *across;
            return;
        }
        if (from.x == edge->a.x && from.y == edge->a.y && from.z == edge->a.z &&
                to.x == edge->b.x && to.y == edge->b.y && to.z == edge->b.z ||
            from.x == edge->b.x && from.y == edge->b.y && from.z == edge->b.z &&
                to.x == edge->a.x && to.y == edge->a.y && to.z == edge->a.z) {
            edge->single = 0;
            return;
        }
    }
}

void edges_pair(void)
{
    for (int kind = 0; kind < EDGE_KIND_END; kind++) {
        unsigned char index = edge_block_index(kind);
        if (index == EDGE_BLOCK_NONE) {
            continue;
        }
        EdgeBlock *block = &edge_blocks[index];
        for (int i = 0; i < EDGES_PER_KIND; i++) {
            Edge *edge = &block->edges[i];
            if (!edge->used || !edge->single || !edge->sides[0].set) {
                continue;
            }
            for (int higher = kind + 1; higher < EDGE_KIND_END; higher++) {
                unsigned char higher_index = edge_block_index(higher);
                if (higher_index == EDGE_BLOCK_NONE) {
                    continue;
                }
                EdgeBlock *higher_block = &edge_blocks[higher_index];
                for (int j = 0; j < EDGES_PER_KIND; j++) {
                    Edge *twin = &higher_block->edges[j];
                    if (!twin->used || !twin->single || !twin->sides[0].set) {
                        continue;
                    }
                    if (edge->a.x == twin->a.x && edge->a.y == twin->a.y &&
                            edge->a.z == twin->a.z && edge->b.x == twin->b.x &&
                            edge->b.y == twin->b.y && edge->b.z == twin->b.z ||
                        edge->a.x == twin->b.x && edge->a.y == twin->b.y &&
                            edge->a.z == twin->b.z && edge->b.x == twin->a.x &&
                            edge->b.y == twin->a.y && edge->b.z == twin->a.z) {
                        // @hack redundant: the second side is always clear here
                        if (!edge->sides[1].set) {
                            edge->sides[1] = twin->sides[0];
                            twin->single = 0;
                        }
                        goto next_edge;
                    }
                }
            }
        next_edge:;
        }
    }
}

void edges_take_single(Edge *out, unsigned short *first, unsigned short *end)
{
    unsigned short count = 0;
    if (!out) {
        return;
    }
    while (out->used) {
        out++;
        count++;
    }
    if (first) {
        *first = count;
    }
    for (int kind = 0; kind < EDGE_KIND_END; kind++) {
        unsigned char index = edge_block_index(kind);
        if (index == EDGE_BLOCK_NONE) {
            continue;
        }
        EdgeBlock *block = &edge_blocks[index];
        for (int i = 0; i < EDGES_PER_KIND; i++) {
            Edge *edge = &block->edges[i];
            if (edge->used && edge->single) {
                out->used = 1;
                out->a = edge->a;
                out->b = edge->b;
                out->sides[0] = edge->sides[0];
                out->sides[1] = edge->sides[1];
                out++;
                count++;
            }
        }
    }
    if (end) {
        *end = count;
    }
}

int piece_edges_near(Model *model, unsigned short piece, unsigned char stage,
                     const Vector *sphere, unsigned short mesh,
                     const Matrix *matrix, unsigned char kind,
                     unsigned char side, float *distances_squared,
                     Vector *points, Edge *edges)
{
    // an object part would index past stages with MESH_NO_STAGE. the result
    // goes unused and the game only queries edges of stage pieces
    StageCollision *collision = stages[stage].collision;
    // @hack redundant: nothing reads the search flags
    int taken[PIECE_EDGES_NEAR];
    distances_squared[0] = 0.0F;
    int found = 0;
    // @hack link: naming the condition missing keeps box_near_sphere and
    // matrix_load inline here
    //
    // @hack link: putting MESH_NO_PIECE first keeps this call out of line in
    // edge_query_run
    bool missing = MESH_NO_PIECE == piece || !collision || !model;
    if (missing) {
        return 0;
    }
    ModelFile *section = model_file_collision(model->file);
    if (!section) {
        return 0;
    }
    if (!pack_entry(&section->pack, mesh)) {
        return 0;
    }
    if (!box_near_sphere(&collision->pieces[piece].box, sphere)) {
        return 0;
    }
    // search in the piece's local space
    matrix_load(&collision->pieces[piece].inverse);
    Vector centre;
    matrix_current_transform_point(&centre.x, &sphere->x);
    centre.w = sphere->w;
    unsigned short first = collision->pieces[piece].edge_first;
    unsigned short end = collision->pieces[piece].edge_end;
    if (first != EDGE_NONE && end != EDGE_NONE) {
        for (unsigned short i = first; i < end; i++) {
            Edge *edge = &collision->edges[i];
            unsigned char other;
            if (kind == edge->sides[0].kind && edge->sides[0].set == 1) {
                other = 1;
            } else if (kind == edge->sides[1].kind && edge->sides[1].set == 1) {
                other = 0;
            } else {
                continue;
            }
            if (side != EDGE_OTHER_SIDE_ANY) {
                if (side == EDGE_OTHER_SIDE_OTHER_KIND) {
                    if (kind == edge->sides[other].kind) {
                        continue;
                    }
                } else if (side != edge->sides[other].kind) {
                    continue;
                }
                if (edge->sides[other].set != 1) {
                    continue;
                }
            }
            // line_nearest_along runs from 0 at b to 1 at a. clamp projections
            // outside the segment to the nearer endpoint
            float distance_squared =
                line_nearest_squared(&edge->a, &edge->b, &centre);
            float x, y, z;
            if (line_nearest_along < 0.0F) {
                x = edge->b.x;
                y = edge->b.y;
                z = edge->b.z;
                line_nearest_x = x;
                line_nearest_y = y;
                line_nearest_z = z;
                line_nearest_along = 0.0F;
                distance_squared = vector_distance_squared(&edge->b, &centre);
            } else if (line_nearest_along > 1.0F) {
                x = edge->a.x;
                y = edge->a.y;
                z = edge->a.z;
                line_nearest_x = x;
                line_nearest_y = y;
                line_nearest_z = z;
                line_nearest_along = 1.0F;
                distance_squared = vector_distance_squared(&edge->a, &centre);
            } else {
                x = line_nearest_x;
                y = line_nearest_y;
                z = line_nearest_z;
            }
            if (!(centre.w * centre.w > distance_squared)) {
                continue;
            }
            if (found < PIECE_EDGES_NEAR) {
                edges[found] = *edge;
                point_set(&points[found], x, y, z);
                distances_squared[found] = distance_squared;
                taken[found] = 1;
                found++;
            } else {
                float farthest = distances_squared[0];
                unsigned short farthest_index = 0;
                for (unsigned short j = 1; j < PIECE_EDGES_NEAR; j++) {
                    if (distances_squared[j] > farthest) {
                        farthest_index = j;
                        farthest = distances_squared[j];
                    }
                }
                if (farthest > distance_squared) {
                    edges[farthest_index] = *edge;
                    point_set(&points[farthest_index], x, y, z);
                    distances_squared[farthest_index] = distance_squared;
                    taken[farthest_index] = 1;
                }
            }
        }
    }
    matrix_load(&collision->pieces[piece].matrix);
    for (unsigned short i = 0; i < found; i++) {
        matrix_current_transform_point_in_place(&points[i].x);
        matrix_current_transform_point_in_place(&edges[i].a.x);
        matrix_current_transform_point_in_place(&edges[i].b.x);
        matrix_current_transform_point_in_place(&edges[i].sides[0].across.x);
        matrix_current_transform_point_in_place(&edges[i].sides[1].across.x);
    }
    matrix_load(matrix);
    for (unsigned short i = 0; i < found; i++) {
        matrix_current_transform_point_in_place(&edges[i].sides[0].normal.x);
        matrix_current_transform_point_in_place(&edges[i].sides[1].normal.x);
    }
    return found;
}

unsigned char edge_block_index(int kind)
{
    unsigned char i;
    for (i = 0; edge_block_kinds[i] < EDGE_KIND_END; i++) {
        if (kind == edge_block_kinds[i]) {
            break;
        }
    }
    if (edge_block_kinds[i] >= EDGE_KIND_END) {
        i = EDGE_BLOCK_NONE;
    }
    return i;
}
