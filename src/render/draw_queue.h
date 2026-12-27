// draw_task runs the buckets in order. each bucket sorts its own draws
#ifndef RENDER_DRAW_QUEUE_H
#define RENDER_DRAW_QUEUE_H
#include "math/matrix.h"
#include "system/task.h"

// draw_task runs DRAW_GROUP_FRAME, whose items run the other groups
#define DRAW_GROUPS 7
#define DRAW_GROUP_FRAME 0
#define DRAW_GROUP_MIRROR 1 // mirror reflection
// overlay pass, unused
#define DRAW_GROUP_MIRROR_LATE 2
// final pass, masked by the mirror plane's stencil. unused
#define DRAW_GROUP_MIRROR_STENCILED 3
#define DRAW_GROUP_BUFFER 4 // scene copy for screen buffer 1

// equal keys preserve insertion order within a bucket
enum DrawBucket {
    DRAW_FIRST, // by order, lowest first
    DRAW_NEAR_FIRST, // by depth, nearest first
    DRAW_MIDDLE, // by order, lowest first
    DRAW_FAR_FIRST, // by depth, farthest first
    DRAW_LAST, // by order, lowest first
    DRAW_BUCKETS
};

#define DRAW_NODES 768

#ifdef NGB_ARM64
typedef __INTPTR_TYPE__ DrawArgument;
#else
typedef int DrawArgument;
#endif
typedef void (*DrawFunction)(DrawArgument argument);
#ifdef NGB_ARM64
#include "arm_draw.h"
#define DRAW_CALLBACK(function) draw_callback<function>
#else
#define DRAW_CALLBACK(function) (DrawFunction) function
#endif

// the bucket determines which key to use
union DrawKey {
    int order;
    float depth; // distance along the view axis
};

struct DrawItem {
    DrawArgument argument;
    DrawFunction function;
    DrawKey key;
};

struct DrawNode {
    DrawItem item;
    DrawNode *left; // runs before item
    DrawNode *right; // later items with equal keys go right
};

// one tree per bucket, null when empty
extern DrawNode *draw_queue_roots[DRAW_GROUPS][DRAW_BUCKETS];
extern DrawNode draw_queue_nodes[DRAW_NODES];
extern DrawNode *draw_queue_node_next; // the first unused node

// only the last step of a frame queues draws
//
// @hack type: return the count in a single-field struct
struct StepsLeft {
    int count;
};
inline StepsLeft steps_left(void)
{
    StepsLeft left;
    left.count = 0;
    if (tasks_steps > 1 && tasks_steps > tasks_steps_made) {
        left.count = tasks_steps - tasks_steps_made - 1;
    }
    return left;
}

// queued draws keep these matrices until the end of the frame
#define MATRIX_POOL 2048
extern Matrix matrix_pool[MATRIX_POOL];
extern unsigned int matrix_pool_count;
// reserve a slot and copy matrix into it if supplied. return null if full
inline Matrix *matrix_pool_add(const Matrix *matrix)
{
    if (matrix_pool_count >= MATRIX_POOL) {
        return 0;
    }
    if (matrix) {
        matrix_pool[matrix_pool_count] = *matrix;
    }
    return &matrix_pool[matrix_pool_count++];
}
// empty every bucket and free every node
void draw_queue_reset(void);
// copy item into the bucket. a full queue drops the draw
void draw_queue_add(int group, const DrawItem *item, int bucket);
// insert item and return the root. an empty tree stays empty if the node pool
// is full
DrawNode *draw_queue_node_add(DrawNode *node, const DrawItem *item, int bucket);
// call every item of group. the items stay queued
void draw_queue_run(int group);

#define DRAW_TASK 14 // draw_task's index in tasks

// run the frame queue and clear the draw pools and node state lists every step
void draw_task(void);

#endif
