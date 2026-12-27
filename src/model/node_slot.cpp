#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"

NodeSlot model_node_slots[NODE_SLOTS];

void node_slot_take(Model *model, ModelNode **node_at, unsigned int mesh_index)
{
    NodeSlot *slot = model_node_slots;
    // @hack link: for (;;) exits with break although a while loop can hold the
    // test. this form keeps in place the inline copies of the walk in
    // church_04_rings_start, tailon_a_08_burst_start,
    // tailon_a_98_orbiters_start, tailon_b_98_orbiters_start and
    // tomb_wisps_start
    //
    // @bug memory: only NODE_SLOT_END stops the walk, and only a reset sets it.
    // before the first reset, a take with every slot in use runs past the table
    for (;;) {
        if (slot->state != NODE_SLOT_USED) {
            break;
        }
        slot++;
    }
    // @bug logic: the game hangs when no slot is free
    if (slot->state < 0) {
        for (;;) {
        }
    }
    slot->state = NODE_SLOT_USED;
    slot->node_at = node_at;
    // @hack spelling: set the slot's model and mesh index after creating the
    // node. both stores could precede the call
    //
    // @bug memory: if model_node_add fails, the slot stays occupied with
    // *node_at null. node_slots_release and node_slot_change pass it to
    // node_remove, which dereferences it
    *node_at = model_node_add(model, mesh_index);
    slot->model = model;
    slot->mesh_index = mesh_index;
}

void node_slots_release(Model *model)
{
    NodeSlot *slot = model_node_slots;
    for (int i = 0; i < NODE_SLOTS - 1; i++, slot++) {
        if (slot->state != NODE_SLOT_FREE && slot->model == model) {
            model_node_remove(model, *slot->node_at);
            slot->state = NODE_SLOT_FREE;
        }
    }
}

void node_slot_change(Model *model, ModelNode **node_at,
                      unsigned int mesh_index)
{
    // @hack spelling: slot stepped beside i, as in node_slots_release
    NodeSlot *slot = model_node_slots;
    for (int i = 0; i < NODE_SLOTS - 1; i++, slot++) {
        if (slot->state != NODE_SLOT_FREE && slot->model == model &&
            slot->node_at == node_at) {
            model_node_remove(model, *slot->node_at);
            slot->state = NODE_SLOT_FREE;
            node_slot_take(model, node_at, mesh_index);
            return;
        }
    }
}
