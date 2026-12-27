#include <d3d8.h>
#include <d3d8types.h>
#include <list>
#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include <string.h>
#include <xbox.h>
#include "d3d8/resource.h"
#include "model/file.h"
#include "model/mesh.h"
#include "render/vertex_buffer_pool.h"
#include "system/heap.h"
#include "system/main.h"
#ifdef NGB_ARM64
#include "system/disc_error.h"
#include "system/task.h"
#include "vertex_data.h"
#endif

#define VERTEX_BUFFER_POOL_SLOTS 128

// a slot's two copies
struct VertexBufferPair {
    D3DResource *first;
    D3DResource *second;
};

struct VertexBufferPool {
    VertexCopies slots[VERTEX_BUFFER_POOL_SLOTS];
    std::list<VertexBufferPair> pairs; // to free once the chip reads neither
    Heap *heap; // of the copies' data
    unsigned int heap_size; // in bytes. nothing reads it
    VertexBufferPool(void *memory, unsigned int size);
};

VertexCopies *__stdcall
vertex_copy_take(VertexBufferPool *pool, unsigned short mesh,
                 unsigned short run, D3DResource *source, D3DResource **current,
                 unsigned short stride, unsigned short count);

VertexBufferPool *vertex_buffer_pool = 0;

VertexBufferPool::VertexBufferPool(void *memory, unsigned int size)
{
    for (int i = 0; i < VERTEX_BUFFER_POOL_SLOTS; i++) {
        slots[i].copies[0].Data = 0;
        slots[i].copies[1].Data = 0;
    }
    heap = heap_create(memory, size);
    heap_size = size;
}

void vertex_buffer_pool_create(void *memory, unsigned int size)
{
    if (memory && size > 0) {
        vertex_buffer_pool = new VertexBufferPool(memory, size);
    }
}

VertexCopies *mesh_vertex_copies_make(ModelFile *file, int mesh_index)
{
    Mesh *mesh = model_file_mesh(file, mesh_index);
    VertexCopies *first = 0;
    VertexCopies *last = 0;
    if (mesh->runs->count > 0) {
#ifdef NGB_ARM64
        VertexRun *run = mesh->runs->runs;
#else
        VertexRunCopies *run = mesh->runs->copy_runs;
#endif
        for (unsigned int i = 0; i < mesh->runs->count; i++, run++) {
            if (!run->copies_mark) {
                continue;
            }
            // the first call replaces the marker with the original buffer
            // address, which has the PHYSICAL_MAP bit set. later calls may find
            // another node's copy in vertices
#ifdef NGB_ARM64
            if (!run->copies_source) {
#else
            if (!(run->copies_mark & PHYSICAL_MAP)) {
#endif
                run->copies_source = run->vertices;
            }
            VertexCopies *copy = vertex_copy_take(
                vertex_buffer_pool, mesh_index, i, run->copies_source,
                &run->vertices, run->stride, run->vertex_count);
            if (!copy) {
                // @bug memory: losing the chain leaks the slots allocated for
                // earlier runs until the pool is destroyed
                return 0;
            }
            if (last) {
                last->next = copy;
            } else {
                first = copy;
            }
            last = copy;
        }
    }
    return first;
}

// initialize both copies from header and slot->source. if the heap is full,
// wait for vertical blank, free idle pairs and retry once. return 1 on success
int __stdcall vertex_copy_fill(VertexBufferPool *pool, VertexCopies *slot,
                               const D3DResource *header, unsigned short stride,
                               unsigned short count)
{
    unsigned int size = stride * count;
    slot->copies[0] = *header;
    slot->copies[1] = *header;
    // isolate each copy on its own pages because XPhysicalProtect changes whole
    // pages
    unsigned int rounded = ((size - 1) & ~(PAGE_SIZE - 1)) + PAGE_SIZE;
    unsigned char *copies[2];
    copies[0] = (unsigned char *)heap_alloc(pool->heap, rounded * 2, PAGE_SIZE);
    if (!copies[0]) {
        D3DDevice_BlockUntilVerticalBlank();
        vertex_buffer_pool_release_idle(vertex_buffer_pool);
        copies[0] =
            (unsigned char *)heap_alloc(pool->heap, rounded * 2, PAGE_SIZE);
        if (!copies[0]) {
            // @bug memory: the copies retain the header's Data pointer, so
            // vertex_copy_take treats the slot as permanently occupied
            return 0;
        }
    }
    copies[1] = copies[0] + rounded;
    memcpy(copies[0], vertex_buffer_data(slot->source), size);
    memcpy(copies[1], vertex_buffer_data(slot->source), size);
#ifdef NGB_ARM64
    // copy headers use nonzero byte offsets into the pool. the slot's
    // original resource still belongs to the model's XPR
    slot->copies[0].Data =
        (unsigned int)(copies[0] - (unsigned char *)pool->heap);
    slot->copies[1].Data =
        (unsigned int)(copies[1] - (unsigned char *)pool->heap);
#else
    slot->copies[0].Data = (unsigned int)copies[0] & ~PHYSICAL_MAP;
    slot->copies[1].Data = (unsigned int)copies[1] & ~PHYSICAL_MAP;
#endif
    slot->size = size;
    return 1;
}

// both copies share the first allocation. defer the free while the GPU reads
// either copy
void vertex_buffer_pair_release(VertexBufferPool *pool, D3DResource *first,
                                D3DResource *second)
{
    if (!D3DResource_IsBusy(first) && !D3DResource_IsBusy(second)) {
        heap_free(pool->heap, vertex_buffer_data(first));
        first->Data = 0;
        second->Data = 0;
    } else {
        VertexBufferPair pair = {first, second};
        pool->pairs.push_back(pair);
    }
}

// copy the run's buffer and set *current to this frame's copy. return the slot
// or null if the pool or heap is full
VertexCopies *__stdcall
vertex_copy_take(VertexBufferPool *pool, unsigned short mesh,
                 unsigned short run, D3DResource *source, D3DResource **current,
                 unsigned short stride, unsigned short count)
{
    VertexCopies *slot = pool->slots;
    for (int i = VERTEX_BUFFER_POOL_SLOTS; i; i--, slot++) {
        if (!slot->copies[0].Data && !slot->copies[1].Data) {
            slot->mesh = mesh;
            slot->run = run;
            slot->source = source;
            if (!vertex_copy_fill(pool, slot, *current, stride, count)) {
                return 0;
            }
            slot->current = current;
            *current = &slot->copies[system_state.frame_count & 1];
            slot->next = 0;
            return slot;
        }
    }
    return 0;
}

void vertex_copies_select(VertexCopies *copy)
{
    for (; copy; copy = copy->next) {
        *copy->current = &copy->copies[system_state.frame_count & 1];
        XPhysicalProtect(vertex_buffer_data(*copy->current), copy->size,
                         PAGE_READWRITE | PAGE_WRITECOMBINE);
    }
}

int __stdcall vertex_copies_release(VertexCopies *copy, VertexBufferPool *pool)
{
    if (!copy) {
        return 0;
    }
    VertexCopies *next = copy;
    do {
        copy = next;
        next = copy->next;
        vertex_buffer_pair_release(pool, &copy->copies[0], &copy->copies[1]);
        *copy->current = copy->source;
        copy->current = 0;
        copy->next = 0;
    } while (next);
    return 1;
}

void __stdcall vertex_buffer_pool_release_idle(VertexBufferPool *pool)
{
    std::list<VertexBufferPair>::iterator it = pool->pairs.begin();
    while (it != pool->pairs.end()) {
        std::list<VertexBufferPair>::iterator at = it++;
        if (!D3DResource_IsBusy(at->first) && !D3DResource_IsBusy(at->second)) {
            D3DResource *first = at->first;
            D3DResource *second = at->second;
            heap_free(pool->heap, vertex_buffer_data(first));
            first->Data = 0;
            second->Data = 0;
            pool->pairs.erase(at);
        }
    }
}

#ifdef NGB_ARM64
static void vertex_access_failure(const char *operation, void *address,
                                  unsigned long bytes)
{
    fprintf(stderr, "task %d vertex pool %s at %p for %lu bytes\n",
            task_current, operation, address, bytes);
    abort();
}

// the source owns the writable copies. presentation takes a separate snapshot
// before submission, so these addresses never belong to an in-flight frame
unsigned char *ngb::vertex_data(D3DResource *buffer, unsigned int bytes)
{
    VertexBufferPool *pool = vertex_buffer_pool;
    if (pool && (__UINTPTR_TYPE__)buffer >= (__UINTPTR_TYPE__)pool->slots &&
        (__UINTPTR_TYPE__)buffer <
            (__UINTPTR_TYPE__)(pool->slots + VERTEX_BUFFER_POOL_SLOTS)) {
        __UINTPTR_TYPE__ offset =
            (__UINTPTR_TYPE__)buffer - (__UINTPTR_TYPE__)pool->slots;
        VertexCopies *slot = &pool->slots[offset / sizeof(VertexCopies)];
        if ((buffer != &slot->copies[0] && buffer != &slot->copies[1]) ||
            !buffer->Data || buffer->Data >= pool->heap_size ||
            bytes > pool->heap_size - buffer->Data || bytes > slot->size) {
            vertex_access_failure("invalid copy range", buffer, bytes);
        }
        return (unsigned char *)pool->heap + buffer->Data;
    }
    if (buffer->Common & D3DCOMMON_D3DCREATED) {
        return ngb::graphics_data(buffer, buffer->Data, bytes);
    }
    return ngb::model_vertices(buffer, bytes);
}

unsigned char *source_vertex_data(D3DResource *buffer)
{
    return ngb::vertex_data(buffer, 1);
}

void __stdcall XPhysicalProtect(void *address, unsigned long size,
                                unsigned long protect)
{
    // both cache policies refer to the game's writable CPU allocation
    if (address && address == disc_error_memory) {
        return;
    }
    VertexBufferPool *pool = vertex_buffer_pool;
    if (!pool || !pool->heap ||
        (protect != PAGE_READWRITE &&
         protect != (PAGE_READWRITE | PAGE_WRITECOMBINE))) {
        vertex_access_failure("invalid protection", address, size);
    }
    __UINTPTR_TYPE__ start =
        (__UINTPTR_TYPE__)address - (__UINTPTR_TYPE__)pool->heap;
    if (start >= pool->heap_size || size > pool->heap_size - start) {
        vertex_access_failure("range outside heap", address, size);
    }
}

void vertex_buffer_pool_destroy(void)
{
    if (vertex_buffer_pool) {
        vertex_buffer_pool_release_idle(vertex_buffer_pool);
        for (int i = 0; i < VERTEX_BUFFER_POOL_SLOTS; ++i) {
            if (vertex_buffer_pool->slots[i].copies[0].Data ||
                vertex_buffer_pool->slots[i].copies[1].Data) {
                vertex_access_failure("live copy at shutdown",
                                      &vertex_buffer_pool->slots[i],
                                      vertex_buffer_pool->slots[i].size);
            }
        }
        delete vertex_buffer_pool;
        vertex_buffer_pool = 0;
    }
}
#endif
