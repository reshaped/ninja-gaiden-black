// nodes keep two vertex buffers per modified run and alternate between them
// each frame
#ifndef MODEL_NODE_VERTICES_H
#define MODEL_NODE_VERTICES_H

#include <d3d8.h>
#include <xbox.h>

#include "model/node.h"
#include "render/vertex_buffer_pool.h"
#include "system/main.h"

// copy indices start at zero and must be in range. both functions return null
// for a node with no copies

// return this frame's copy of the vertices, with caching on for processor reads
// and writes
//
// @hack spelling: the head is read twice and the address recomputed after
// XPhysicalProtect although locals can keep both values
inline unsigned char *node_vertices_target(ModelNode *node, short index)
{
    if (!node->vertex_copies) {
        return 0;
    }
    VertexCopies *copy = node->vertex_copies;
    for (int n = index; n != 0; n--) {
        copy = copy->next;
    }
    D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
    XPhysicalProtect(vertex_buffer_data(buffer), copy->size, PAGE_READWRITE);
    return vertex_buffer_data(buffer);
}

// return the run's original vertices
inline unsigned char *node_vertices_source(ModelNode *node, short index)
{
    if (!node->vertex_copies) {
        return 0;
    }
    VertexCopies *copy = node->vertex_copies;
    for (int n = index; n != 0; n--) {
        copy = copy->next;
    }
    return vertex_buffer_data(copy->source);
}

#endif
