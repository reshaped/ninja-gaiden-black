#include "system/heap.h"

void *heap_alloc(Heap *heap, unsigned int size, unsigned int alignment)
{
    HeapBlock *before = heap->free;
    unsigned int boundary =
        alignment < sizeof(HeapBlock) ? sizeof(HeapBlock) : alignment;
    // reserve a header and enough slack to align the payload
    unsigned int units = (size + boundary - 1) / sizeof(HeapBlock) + 1;
    for (HeapBlock *block = before->next;;
         before = block, block = block->next) {
        if (block->size >= units) {
            if (block->size == units) {
                before->next = block->next;
            } else {
                block->size -= units;
                block += block->size;
                block->size = units;
            }
            // the header must sit immediately before the aligned payload
            // @hack spelling: compute skip via block->offset instead of
            // directly
#ifdef NGB_ARM64
            block->offset =
                (boundary - 1 -
                 ((__UINTPTR_TYPE__)(block + 1) + boundary - 1) % boundary) /
                sizeof(HeapBlock);
#else
            block->offset =
                (boundary - 1 -
                 ((unsigned int)(block + 1) + boundary - 1) % boundary) /
                sizeof(HeapBlock);
#endif
            if (block->offset) {
                unsigned int skip = block->offset;
                block += skip;
                block->size = units - skip;
                block->offset = skip;
            }
            heap->free = before;
            return block + 1;
        }
        if (block == heap->free) {
            return 0;
        }
    }
}

void heap_free(Heap *heap, void *memory)
{
    HeapBlock *block = (HeapBlock *)memory - 1;
    if (!memory) {
        return;
    }
    // @bug logic: an address cannot be both below and above the heap. the free
    // list can accept blocks from another heap
    if ((char *)(heap + 1) > (char *)memory &&
        (char *)heap + heap->size < (char *)memory) {
        return;
    }
    block -= block->offset;
    // the list wraps from the highest address back to the lowest
    HeapBlock *before;
    for (before = heap->free; !(block > before && block < before->next);
         before = before->next) {
        if (before >= before->next &&
            (block > before || block < before->next)) {
            break;
        }
    }
    if (block + block->size == before->next) {
        block->size += before->next->size;
        block->next = before->next->next;
    } else {
        block->next = before->next;
    }
    if (before + before->size == block) {
        before->size += block->size;
        before->next = block->next;
    } else {
        before->next = block;
    }
    heap->free = before;
}
