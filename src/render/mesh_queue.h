#ifndef RENDER_MESH_QUEUE_H
#define RENDER_MESH_QUEUE_H
#include "model/node.h"
#include "render/draw_queue.h"

struct Model;
struct PassStates;
struct Vector;

// each pass maps to a DrawBucket. near and far sort by depth, the others by
// sort key. a mesh combines the pass bits of all its parts
#define MESH_PASS_FIRST 0x1
#define MESH_PASS_NEAR 0x2 // by depth
#define MESH_PASS_MIDDLE 0x4
#define MESH_PASS_FAR 0x8 // by depth
#define MESH_PASS_LAST 0x10

// the frame's pools
#define MESH_DRAWS 384 // one for each mesh_queue in view
#define PART_DRAWS 256 // one for each part queued by itself

// draw requests this frame, including those dropped when a pool fills
extern int mesh_draw_count;
extern int part_draw_count;
// effects and particles use the previous step's counts to reduce draws when a
// pool is nearly full. only the last step of a frame records nonzero counts
extern int mesh_draw_count_before;
extern int part_draw_count_before;

// visible parts go to their pass's bucket, or DRAW_FAR_FIRST if alpha is below
// 1. a full pool drops the draw. only the last step queues draws. callers of
// node_part_item_make must check the step themselves.
//
// draws keep a copy of the supplied matrix in matrix_pool. if the pool fills,
// the draw dereferences null

// mesh_queue's body. only mesh_queue calls it
void mesh_queue_body(Model *model, PassStates *states, int index,
                     const Matrix *matrix, float alpha, int group);
// queue mesh index of model, drawn with states, at a copy of matrix
//
// @hack link: keep the inline wrapper for callers of mesh_queue_body with
// aligned locals
inline void mesh_queue(Model *model, PassStates *states, int index,
                       const Matrix *matrix, float alpha, int group)
{
    mesh_queue_body(model, states, index, matrix, alpha, group);
}
// skip hidden nodes. scale only affects culling
void node_mesh_queue(Model *model, ModelNode *node, int group);
// fill item and bucket for the caller to queue. return 1 on success, or 0 with
// a null function if there is nothing to draw.
//
// the view test ignores node scale, so it can cull visible parts of enlarged
// nodes.
//
// at an alpha of 1 or more, one MESH_PASS_NEAR part puts every part of its mesh
// in DRAW_NEAR_FIRST
int node_part_item_make(Model *model, ModelNode *node, DrawItem *item,
                        int *bucket, unsigned int index);
// the functions below queue in DRAW_GROUP_FRAME

// queue without culling. no later pass checks visibility
void mesh_queue_unculled(Model *model, PassStates *states, int index,
                         const Matrix *matrix, float alpha);
void mesh_queue_unculled_ignoring_scale(Model *model, PassStates *states,
                                        int index, const Matrix *matrix,
                                        float alpha, float scale);
#define NODE_SCALE_LEAST 0.0001F
// use the largest dimension of size as the scale, clamped to NODE_SCALE_LEAST,
// then queue the node
void node_mesh_queue_sized(Model *model, ModelNode *node, const float *size);
inline void node_mesh_queue_scaled(Model *model, ModelNode *node, float scale)
{
    node->scale = scale;
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
}

// bind the node's lights and select this frame's vertex copies if present
void node_draw_prepare(ModelNode *node);
// the DrawFunction that draws a node's MESH_PASS_FAR parts
void node_far_parts_draw_queued(ModelNode *node);

// transform the centre and test visibility. w holds the unscaled radius. a
// negative radius disables culling. if supplied, depth receives the centre's
// view depth even for culled spheres
int sphere_visible(const Matrix *matrix, const Vector *sphere, float *depth);

#endif
