// the heap uses 16-byte units. its circular free list stays in address order
#ifndef SYSTEM_HEAP_H
#define SYSTEM_HEAP_H

// allocated blocks have a header immediately before the payload
struct HeapBlock {
    HeapBlock *next;
    unsigned int size; // units including the header
    unsigned int offset; // units skipped for alignment
#ifndef NGB_ARM64
    int pad_c;
#endif
};

struct Heap {
    HeapBlock *free; // heap_alloc starts at free->next
    unsigned int size; // bytes including the heap header
#ifdef NGB_ARM64
    char pad_c[4];
#else
    char pad_8[8];
#endif
    // blocks[0] anchors the free list. blocks[1] starts with all free space
    HeapBlock blocks[2];
};

// heap header, sentinel and a two-unit block
#define HEAP_SIZE_MIN (4 * sizeof(HeapBlock))

// create a heap in size bytes at memory. return null if size is below
// HEAP_SIZE_MIN or memory lacks 16-byte alignment
inline Heap *heap_create(void *memory, unsigned int size)
{
    Heap *heap = (Heap *)memory;
    HeapBlock *blocks = heap->blocks;
    if (size < HEAP_SIZE_MIN) {
        return 0;
    }
#ifdef NGB_ARM64
    static_assert(sizeof(HeapBlock) == 16 && sizeof(Heap) == 48);
    if ((__UINTPTR_TYPE__)memory % sizeof(HeapBlock)) {
#else
    if ((unsigned int)memory % sizeof(HeapBlock)) {
#endif
        return 0;
    }
    heap->free = &blocks[0];
    heap->size = size;
    blocks[0].next = &blocks[1];
    blocks[0].size = 0;
    blocks[1].next = &blocks[0];
    blocks[1].size = size / sizeof(HeapBlock) - 2;
    return heap;
}

// allocate size bytes or return null if no block fits. alignments below 16
// round up to 16. larger alignments must be multiples of 16
void *heap_alloc(Heap *heap, unsigned int size, unsigned int alignment);
// memory must be null or a live allocation from this heap. null has no effect
void heap_free(Heap *heap, void *memory);

#endif
