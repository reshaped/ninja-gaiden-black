// nodes with changing vertices alternate between two copies of each buffer. the
// CPU writes one while the GPU reads the other
#ifndef RENDER_VERTEX_BUFFER_POOL_H
#define RENDER_VERTEX_BUFFER_POOL_H
#include <d3d8types.h>

struct ModelFile;

// two copies per vertex run. each node chains the copies for all its runs
struct VertexCopies {
    unsigned short mesh; // the mesh's index in its model file
    unsigned short run; // the run's index in the mesh
    D3DResource **current; // the run's pointer to the buffer it draws from
    D3DResource *source; // the run's own buffer
    // for even and odd frames. the slot is free while neither has data
    D3DResource copies[2];
    unsigned int size; // of each copy's data, in bytes
    VertexCopies *next;
};

struct VertexBufferPool;
extern VertexBufferPool *vertex_buffer_pool; // null until created

// use size bytes at memory for vertex copies. skip initialization for a null
// address or zero size
//
// @hack implicit: C linkage suppresses cleanup if the pool constructor throws
extern "C" void vertex_buffer_pool_create(void *memory, unsigned int size);
// copy marked vertex runs and select this frame's buffer. pass the returned
// chain to vertex_copies_release. a mesh with no marked runs returns null. a
// full pool also returns null, leaking any copies already made
VertexCopies *mesh_vertex_copies_make(ModelFile *file, int mesh_index);
// select this frame's buffers and enable writes
void vertex_copies_select(VertexCopies *copy);
// point the runs of a chain at their own buffers again, and free the copies. a
// run's two copies wait for vertex_buffer_pool_release_idle while the chip
// reads either. it returns 0 for a null chain, or 1
int __stdcall vertex_copies_release(VertexCopies *copy, VertexBufferPool *pool);
// free the waiting copies that the chip has done with
void __stdcall vertex_buffer_pool_release_idle(VertexBufferPool *pool);

#endif
