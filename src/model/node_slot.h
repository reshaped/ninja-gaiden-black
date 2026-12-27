// stages track the nodes they add to a model so they can remove them together
#ifndef MODEL_NODE_SLOT_H
#define MODEL_NODE_SLOT_H

#include "map/frame.h"
#include "model/node.h"

struct Model;

#define NODE_SLOTS 512

// NodeSlot.state
#define NODE_SLOT_FREE 0
#define NODE_SLOT_USED 1
#define NODE_SLOT_END (-1) // the last slot, which no node takes

struct NodeSlot {
    Model *model;
    ModelNode **node_at; // where the stage keeps the node's pointer
    short mesh_index;
    short state;
};

// a stage must call church_node_slots_reset or tomb_reset as it starts, before
// it takes a slot. the reset frees every slot and marks the last one. without
// it, a take can run past the table
extern NodeSlot model_node_slots[NODE_SLOTS];

// create the node and record its address in a slot. exhaustion of the node pool
// still consumes a slot, leaving a null pointer for release or replacement.
// exhaustion of the slot table hangs the game
void node_slot_take(Model *model, ModelNode **node_at, unsigned int mesh_index);
// remove the model's nodes that have slots, and free the slots. the stage's
// pointers to the nodes stay as they were
void node_slots_release(Model *model);
// replace the node in the slot for node_at. ignore pointers absent from the
// model's slots
void node_slot_change(Model *model, ModelNode **node_at,
                      unsigned int mesh_index);

// node_slot_take, with the node placed at the current map frame
inline void node_slot_take_in_frame(Model *model, ModelNode **node_at,
                                    unsigned int mesh_index)
{
    node_slot_take(model, node_at, mesh_index);
    if (*node_at) {
        (*node_at)->matrix = &map_frames[map_frame_current].to_world;
        (*node_at)->alpha = 1.0F;
        (*node_at)->states = 0;
    }
}

#endif
