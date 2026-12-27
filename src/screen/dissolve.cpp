#include "file/pointer_word.h"
#include "math/float_word.h"
#include "render/draw_queue.h"
#include "render/quad.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/screen.h"

// @hack type: compare node and left with the caller's integer zero instead of
// testing each directly
#pragma inline_depth(1)
static inline DrawNode *draw_queue_node_add_inline(DrawNode *node,
                                                   const DrawItem *item,
                                                   int bucket, int none)
{
    if (node == WORD_AS_POINTER(DrawNode *, none)) {
        if (draw_queue_node_next - draw_queue_nodes >=
            sizeof(draw_queue_nodes) / sizeof(draw_queue_nodes[0])) {
            return 0;
        }
        node = draw_queue_node_next++;
        // @hack redundant: the item and the null links are copied through entry
        // and entry_copy, though the node can take *item and 0 directly
        struct Entry {
            DrawNode *link;
            DrawItem item;
        };
        Entry entry = {0, *item};
        Entry entry_copy = entry;
        node->item = entry_copy.item;
        node->left = entry_copy.link;
        node->right = entry_copy.link;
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
        if (left != none) {
            node->left = draw_queue_node_add(node->left, item, bucket);
        } else {
            node->right = draw_queue_node_add(node->right, item, bucket);
        }
    }
    return node;
}
#pragma inline_depth()

QuadDraw screen_dissolve_draw;
QuadHeader screen_dissolve_header;

ScreenDissolve screen_dissolve;

void screen_dissolve_queue(void)
{
    ScreenBuffer *buffer = &screen_buffers[0];
    unsigned int color = D3DCOLOR_ARGB(
        (unsigned int)FLOAT_WORD((screen_dissolve.alpha * 255.0F)), 0xff, 0xff,
        0xff);
    // @hack redundant: the header's fields are stored from pair and its copy
    // pair_copy, though stores of 0, the texture and 0 are enough
    struct Pair {
        int none;
        D3DTexture *texture;
    };
    Pair pair = {0, buffer->texture};
    Pair pair_copy = pair;
    DrawItem item = {(DrawArgument)&screen_dissolve_draw,
                     DRAW_CALLBACK(quad_draw),
                     {screen_dissolve.order}};
    screen_dissolve_header.unk_c = pair.none;
    screen_dissolve_header.texture = pair_copy.texture;
    screen_dissolve_header.palette =
        WORD_AS_POINTER(D3DResource *, pair_copy.none);
    screen_dissolve_header.blend = QUAD_BLEND_CONSTANT_ALPHA;
    // QUAD_BLEND_CONSTANT_ALPHA reads the top corners' colours alone
    buffer->vertices[0].color = color;
    buffer->vertices[1].color = color;
    screen_dissolve_draw.vertices = buffer->vertices;
    screen_dissolve_draw.header = &screen_dissolve_header;
    // @hack redundant: item is queued through its copy item_copy, though the
    // call can take item itself
    DrawItem item_copy = item;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_LAST] = draw_queue_node_add_inline(
        draw_queue_roots[DRAW_GROUP_FRAME][DRAW_LAST], &item_copy, DRAW_LAST,
        pair_copy.none);
}

#define DISSOLVE_STEPS_DEFAULT 30

void screen_dissolve_start(int time, float target)
{
    if (time <= 0) {
        time = DISSOLVE_STEPS_DEFAULT;
    }
    if (screen_flags & SCREEN_CAPTURED) {
        return;
    }
    screen_dissolve.unk_8 = 0;
    screen_dissolve.alpha = 1.0F;
    screen_overlay_defaults_set();
    screen_dissolve.steps = time;
    screen_dissolve.steps_left = time;
    screen_dissolve.capture = 1;
    screen_dissolve.counted = 0;
    screen_dissolve.from = 1.0F;
    screen_dissolve.target = target;
    screen_dissolve.held = 0;
    screen_dissolve.order = SCREEN_DISSOLVE_ORDER;
    screen_flags = (screen_flags & SCREEN_TINTED) | SCREEN_DISSOLVING;
}
