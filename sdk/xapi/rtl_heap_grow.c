// extend a busy block into adjacent free space

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "system/compiler.h"
#include "xapi/rtl_heap.h"

// largest remainder in granules kept with the growing block
#define LEFTOVER_TAKEN_GRANULES 2

BOOLEAN __stdcall RtlpGrowBlockInPlace(HEAP *heap, unsigned long flags,
                                       HEAP_ENTRY *block, unsigned long size,
                                       unsigned long allocation_index)
{
    unsigned char entry_flags;
    // free_size starts in bytes for a page commit. after that it counts
    // granules in the free block, the combined block and finally the remainder
    unsigned long free_size;
    union {
        unsigned long old_size;
        unsigned char *bit_byte;
    } shared;
    unsigned char free_flags;
    unsigned long *size_address = &size;
    unsigned long *const *size_reference = &size_address;
    HEAP_FREE_ENTRY *free_block;
    HEAP_FREE_ENTRY *split_block;
    HEAP_FREE_ENTRY *split_next;
    HEAP_ENTRY_EXTRA *old_extra;
    HEAP_ENTRY_EXTRA *new_extra;

    if (allocation_index > heap->VirtualMemoryThreshold) {
        return FALSE;
    }
    entry_flags = block->Flags;
    free_block = (HEAP_FREE_ENTRY *)(block + block->Size);
    if (entry_flags & HEAP_ENTRY_LAST_ENTRY) {
        free_size = (allocation_index - block->Size) << HEAP_GRANULARITY_SHIFT;
        free_size = (free_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        free_block = RtlpFindAndCommitPages(
            heap, heap->Segments[block->SegmentIndex], &free_size, free_block);
        if (free_block == 0) {
            return FALSE;
        }
        free_size >>= HEAP_GRANULARITY_SHIFT;
        free_block =
            RtlpCoalesceFreeBlocks(heap, free_block, &free_size, FALSE);
        free_flags = free_block->Flags;
        if (free_size + block->Size < allocation_index) {
            RtlpInsertFreeBlock(heap, free_block, free_size);
            // @bug logic: RtlpInsertFreeBlock already counted these granules.
            // counting them twice can trigger an early decommit. this path
            // requires a partial commit from a custom CommitRoutine, which the
            // game never installs
            heap->TotalFreeSize += free_size;
            return FALSE;
        }
        free_size += block->Size;
    } else {
        free_flags = free_block->Flags;
        if (free_flags & HEAP_ENTRY_BUSY) {
            return FALSE;
        }
        free_size = block->Size + free_block->Size;
        if (free_size < allocation_index) {
            return FALSE;
        }
        {
            LIST_ENTRY *next = free_block->FreeList.Flink;
            LIST_ENTRY *previous = free_block->FreeList.Blink;
            unsigned long length;

            previous->Flink = next;
            next->Blink = previous;
            if (next == previous && free_block->Size < HEAP_MAXIMUM_FREELISTS) {
                unsigned char bit;
                unsigned int index;
                unsigned char *const *address = &shared.bit_byte;
                unsigned char *const *const *reference = &address;

                index = free_block->Size;
                shared.bit_byte = &heap->u.FreeListsInUseBytes[index >> 3];
                bit = (unsigned char)(1 << (index & 7));
                ***reference ^= bit;
            }
            if (free_block->Flags & HEAP_ENTRY_FILL_PATTERN) {
                length = (free_block->Size << HEAP_GRANULARITY_SHIFT) -
                         sizeof(HEAP_FREE_ENTRY);
                if ((free_block->Flags & HEAP_ENTRY_EXTRA_PRESENT) &&
                    length > sizeof(unsigned long)) {
                    length -= sizeof(unsigned long);
                }
                RtlCompareMemoryUlong(free_block + 1, length, FREE_HEAP_FILL);
            }
        }
        heap->TotalFreeSize -= free_block->Size;
    }

    free_size -= allocation_index;
    shared.old_size =
        (block->Size << HEAP_GRANULARITY_SHIFT) - block->UnusedBytes;
    if (free_size <= LEFTOVER_TAKEN_GRANULES) {
        _ReadWriteBarrier();
        allocation_index += free_size;
        free_size = 0;
    }
    if (entry_flags & HEAP_ENTRY_EXTRA_PRESENT) {
        old_extra = (HEAP_ENTRY_EXTRA *)(block + block->Size - 1);
        new_extra = (HEAP_ENTRY_EXTRA *)(block + allocation_index - 1);
        *new_extra = *old_extra;
    }
    block->Size = (unsigned short)allocation_index;
    block->UnusedBytes =
        (unsigned char)((allocation_index << HEAP_GRANULARITY_SHIFT) -
                        **size_reference);

    if (free_size == 0) {
        unsigned char last;
        unsigned char *last_address = &last;
        unsigned char *const *last_reference = &last_address;

        free_flags &= HEAP_ENTRY_LAST_ENTRY;
        **last_reference = free_flags;
        block->Flags |= **last_reference;
        if (!free_flags) {
            (block + block->Size)->PreviousSize = block->Size;
        } else {
            heap->Segments[block->SegmentIndex]->LastEntryInSegment = block;
        }
    } else {
        split_block = (HEAP_FREE_ENTRY *)(block + allocation_index);
        split_block->PreviousSize = (unsigned short)allocation_index;
        split_block->SegmentIndex = block->SegmentIndex;
        if (free_flags & HEAP_ENTRY_LAST_ENTRY) {
            heap->Segments[split_block->SegmentIndex]->LastEntryInSegment =
                (HEAP_ENTRY *)split_block;
            split_block->Flags = free_flags;
            split_block->Size = (unsigned short)free_size;
            RtlpInsertFreeBlockDirect(heap, split_block,
                                      (unsigned short)free_size);
            heap->TotalFreeSize += free_size;
        } else {
            split_next =
                (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)split_block + free_size);
            if (split_next->Flags & HEAP_ENTRY_BUSY) {
                split_block->Flags = free_flags & ~HEAP_ENTRY_LAST_ENTRY;
                split_block->Size = (unsigned short)free_size;
                ((HEAP_ENTRY *)split_block + free_size)->PreviousSize =
                    (unsigned short)free_size;
                RtlpInsertFreeBlockDirect(heap, split_block,
                                          (unsigned short)free_size);
                heap->TotalFreeSize += free_size;
            } else {
                free_flags = split_next->Flags;
                RtlpRemoveFreeBlock(heap, split_next);
                heap->TotalFreeSize -= split_next->Size;
                free_size += split_next->Size;
                split_block->Flags = free_flags;
                if (free_size <= HEAP_MAXIMUM_BLOCK_SIZE) {
                    split_block->Size = (unsigned short)free_size;
                    if (!(free_flags & HEAP_ENTRY_LAST_ENTRY)) {
                        ((HEAP_ENTRY *)split_block + free_size)->PreviousSize =
                            (unsigned short)free_size;
                    } else {
                        heap->Segments[split_block->SegmentIndex]
                            ->LastEntryInSegment = (HEAP_ENTRY *)split_block;
                    }
                    RtlpInsertFreeBlockDirect(heap, split_block,
                                              (unsigned short)free_size);
                    heap->TotalFreeSize += free_size;
                } else {
                    RtlpInsertFreeBlock(heap, split_block, free_size);
                }
            }
        }
    }

    if (flags & HEAP_ZERO_MEMORY) {
        unsigned int old_size = shared.old_size;
        unsigned int new_size = size;

        if (new_size > old_size) {
            _ReadWriteBarrier();
            memset((char *)(block + 1) + old_size, 0, new_size - old_size);
        }
    }
    block->Flags = (block->Flags & ~HEAP_ENTRY_SETTABLE_FLAGS) |
                   (unsigned char)((flags & HEAP_SETTABLE_USER_FLAGS) >>
                                   HEAP_SETTABLE_FLAGS_SHIFT);
    return TRUE;
}
