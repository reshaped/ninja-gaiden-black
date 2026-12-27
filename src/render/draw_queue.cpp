// each bucket holds a binary tree of draw calls

#include "math/matrix.h"
#include "render/draw_queue.h"
#include "render/draw_queue/values.inc"

void draw_queue_node_run(DrawNode *node);

// nested draws restore the outer group. DRAW_GROUPS means idle
int draw_queue_group = DRAW_QUEUE_GROUP_INITIAL;

DrawNode draw_queue_nodes[DRAW_NODES];

// current bucket per group, or DRAW_BUCKETS when idle
int draw_queue_buckets[DRAW_GROUPS];

DrawNode *draw_queue_roots[DRAW_GROUPS][DRAW_BUCKETS];

DrawNode *draw_queue_node_next;

Matrix matrix_pool[MATRIX_POOL];

unsigned int matrix_pool_count;

void draw_queue_reset(void)
{
    draw_queue_node_next = draw_queue_nodes;
    for (int group = 0; group < DRAW_GROUPS; group++) {
        for (int bucket = 0; bucket < DRAW_BUCKETS; bucket++) {
            draw_queue_roots[group][bucket] = 0;
        }
        draw_queue_buckets[group] = DRAW_BUCKETS;
    }
    draw_queue_group = DRAW_GROUPS;
}

void draw_queue_add(int group, const DrawItem *item, int bucket)
{
    draw_queue_roots[group][bucket] =
        draw_queue_node_add(draw_queue_roots[group][bucket], item, bucket);
}

DrawNode *draw_queue_node_add(DrawNode *node, const DrawItem *item, int bucket)
{
    if (!node) {
        if (draw_queue_node_next - draw_queue_nodes >=
            sizeof(draw_queue_nodes) / sizeof(draw_queue_nodes[0])) {
            return 0;
        }
        node = draw_queue_node_next++;
        node->item = *item;
        node->left = 0;
        node->right = 0;
    } else {
        int left;
        switch (bucket) {
        case DRAW_NEAR_FIRST:
            left = node->item.key.depth > item->key.depth;
            break;
        case DRAW_FIRST:
        case DRAW_MIDDLE:
        case DRAW_LAST:
            left = node->item.key.order > item->key.order;
            break;
        case DRAW_FAR_FIRST:
            left = item->key.depth > node->item.key.depth;
            break;
        default:
            left = 1;
            break;
        }
        if (left) {
            node->left = draw_queue_node_add(node->left, item, bucket);
        } else {
            node->right = draw_queue_node_add(node->right, item, bucket);
        }
    }
    return node;
}

void draw_queue_run(int group)
{
    int outer = draw_queue_group;
    draw_queue_group = group;
    for (draw_queue_buckets[group] = 0;
         draw_queue_buckets[group] < DRAW_BUCKETS;
         draw_queue_buckets[group]++) {
        draw_queue_node_run(draw_queue_roots[group][draw_queue_buckets[group]]);
    }
    draw_queue_group = outer;
}

void draw_queue_node_run(DrawNode *node)
{
    if (node) {
        draw_queue_node_run(node->left);
        node->item.function(node->item.argument);
        draw_queue_node_run(node->right);
    }
}
