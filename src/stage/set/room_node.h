// shared room node draw for the STG_TLNA_ and STG_TLNB_ stages
#ifndef STAGE_SET_ROOM_NODE_H
#define STAGE_SET_ROOM_NODE_H

#include "game/play.h"
#include "lighting/node_light.h"
#include "math/matrix_stack.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "stage/stage.h"

// queue *node_at with the current matrix and an alpha of 1. while the world is
// paused, keep the node's existing lights
//
// @hack link: use __forceinline in place of inline to keep the call in both
// stages' room draw functions
//
// @bug memory: if node_slot_take fails, this writes through a null node. if
// matrix_pool runs out, node_mesh_queue reads through a null matrix
static __forceinline void room_node_queue(Stage *stage, ModelNode **node_at)
{
    (*node_at)->matrix = matrix_pool_add(&matrix_current);
    (*node_at)->alpha = 1.0F;
    if (!world_paused) {
        stage_node_light(stage, *node_at);
    }
    node_mesh_queue(stage->model, *node_at, DRAW_GROUP_FRAME);
}

#endif
