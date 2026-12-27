// heap segments, free block coalescing and uncommitted ranges

#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/rtl_heap.h"

// commit storage for range descriptors one page at a time
typedef struct HEAP_UCR_SEGMENT {
    struct HEAP_UCR_SEGMENT *Next; // next in the list, allocated earlier
    unsigned long ReservedSize; // bytes including this header
    unsigned long CommittedSize; // bytes including this header
    unsigned long filler;
} HEAP_UCR_SEGMENT;

// reservation size for range descriptors
#define UCR_SEGMENT_SIZE 0x10000

HEAP_UNCOMMMTTED_RANGE *__stdcall
RtlpCreateUnCommittedRange(HEAP_SEGMENT *segment)
{
    HEAP_UNCOMMMTTED_RANGE **link;
    HEAP_UNCOMMMTTED_RANGE *range;
    HEAP_UCR_SEGMENT *ucr_segment;
    char *first_entry;
    char *end;
    unsigned long reserve_size;
    unsigned long commit_size;
    NTSTATUS status;

    link = &segment->Heap->UnusedUnCommittedRanges;
    if (*link == 0) {
        ucr_segment = segment->Heap->UCRSegments;
        if (ucr_segment == 0 ||
            ucr_segment->CommittedSize == ucr_segment->ReservedSize) {
            reserve_size = UCR_SEGMENT_SIZE;
            ucr_segment = 0;
            status =
                NtAllocateVirtualMemory((void **)&ucr_segment, 0, &reserve_size,
                                        MEM_RESERVE, PAGE_READWRITE);
            if (!NT_SUCCESS(status)) {
                return 0;
            }
            commit_size = PAGE_SIZE;
            status =
                NtAllocateVirtualMemory((void **)&ucr_segment, 0, &commit_size,
                                        MEM_COMMIT, PAGE_READWRITE);
            if (!NT_SUCCESS(status)) {
                NtFreeVirtualMemory((void **)&ucr_segment, &reserve_size,
                                    MEM_RELEASE);
                return 0;
            }
            ucr_segment->Next = segment->Heap->UCRSegments;
            segment->Heap->UCRSegments = ucr_segment;
            ucr_segment->ReservedSize = reserve_size;
            ucr_segment->CommittedSize = commit_size;
            first_entry = (char *)(ucr_segment + 1);
        } else {
            commit_size = PAGE_SIZE;
            first_entry = (char *)ucr_segment + ucr_segment->CommittedSize;
            status =
                NtAllocateVirtualMemory((void **)&first_entry, 0, &commit_size,
                                        MEM_COMMIT, PAGE_READWRITE);
            if (!NT_SUCCESS(status)) {
                return 0;
            }
            ucr_segment->CommittedSize += commit_size;
        }
        end = (char *)ucr_segment + ucr_segment->CommittedSize;
        range = (HEAP_UNCOMMMTTED_RANGE *)first_entry;
        link = &segment->Heap->UnusedUnCommittedRanges;
        while ((char *)range < end) {
            *link = range;
            link = &range->Next;
            range++;
        }
        *link = 0;
        link = &segment->Heap->UnusedUnCommittedRanges;
    }
    range = *link;
    *link = range->Next;
    return range;
}

void __stdcall RtlpDestroyUnCommittedRange(HEAP_SEGMENT *segment,
                                           HEAP_UNCOMMMTTED_RANGE *range)
{
    range->Next = segment->Heap->UnusedUnCommittedRanges;
    segment->Heap->UnusedUnCommittedRanges = range;
    range->Address = 0;
    range->Size = 0;
}

void __stdcall RtlpInsertUnCommittedPages(HEAP_SEGMENT *segment,
                                          unsigned long address,
                                          unsigned long size)
{
    HEAP_UNCOMMMTTED_RANGE **link;
    HEAP_UNCOMMMTTED_RANGE *range;

    link = &segment->UnCommittedRanges;
    while ((range = *link) != 0) {
        if (range->Address > address) {
            if (address + size == range->Address) {
                range->Address = address;
                range->Size += size;
                if (range->Size > segment->LargestUnCommittedRange) {
                    segment->LargestUnCommittedRange = range->Size;
                }
                return;
            }
            break;
        }
        if (range->Address + range->Size == address) {
            address = range->Address;
            size += range->Size;
            *link = range->Next;
            RtlpDestroyUnCommittedRange(segment, range);
            segment->NumberOfUnCommittedRanges -= 1;
            if (size > segment->LargestUnCommittedRange) {
                segment->LargestUnCommittedRange = size;
            }
        } else {
            link = &range->Next;
        }
    }
    range = RtlpCreateUnCommittedRange(segment);
    if (range == 0) {
        return;
    }
    range->Address = address;
    range->Size = size;
    range->Next = *link;
    *link = range;
    segment->NumberOfUnCommittedRanges += 1;
    if (size >= segment->LargestUnCommittedRange) {
        segment->LargestUnCommittedRange = size;
    }
}

HEAP_FREE_ENTRY *__stdcall RtlpFindAndCommitPages(HEAP *heap,
                                                  HEAP_SEGMENT *segment,
                                                  unsigned long *size,
                                                  void *address_wanted)
{
    HEAP_UNCOMMMTTED_RANGE **link;
    HEAP_UNCOMMMTTED_RANGE *range;
    HEAP_UNCOMMMTTED_RANGE *previous_range;
    HEAP_ENTRY *first_entry;
    HEAP_ENTRY *last_entry;
    HEAP_ENTRY *previous_entry;
    unsigned long address;
    NTSTATUS status;

    previous_range = 0;
    link = &segment->UnCommittedRanges;
    while ((range = *link) != 0) {
        if (range->Size >= *size &&
            (address_wanted == 0 ||
             range->Address == (unsigned long)address_wanted)) {
            address = range->Address;
            if (heap->CommitRoutine != 0) {
                status = heap->CommitRoutine(heap, (void **)&address, size);
            } else {
                status = NtAllocateVirtualMemory((void **)&address, 0, size,
                                                 MEM_COMMIT, PAGE_READWRITE);
            }
            if (!NT_SUCCESS(status)) {
                return 0;
            }
            segment->NumberOfUnCommittedPages -= *size / PAGE_SIZE;
            if (segment->LargestUnCommittedRange == range->Size) {
                segment->LargestUnCommittedRange = 0;
            }
            first_entry = (HEAP_ENTRY *)address;

            // find the last committed block before this range. if the cached
            // pointer misses, walk forward from the previous gap
            if ((segment->LastEntryInSegment->Flags & HEAP_ENTRY_LAST_ENTRY) &&
                (unsigned long)(segment->LastEntryInSegment +
                                segment->LastEntryInSegment->Size) ==
                    range->Address) {
                last_entry = segment->LastEntryInSegment;
            } else {
                if (previous_range == 0) {
                    last_entry = segment->FirstEntry;
                } else {
                    last_entry = (HEAP_ENTRY *)(previous_range->Address +
                                                previous_range->Size);
                }
                while (!(last_entry->Flags & HEAP_ENTRY_LAST_ENTRY)) {
                    previous_entry = last_entry;
                    last_entry += last_entry->Size;
                    if (last_entry >= segment->LastValidEntry ||
                        last_entry->Size == 0) {
                        // newly committed pages have no block header yet
                        if (last_entry == first_entry) {
                            last_entry = previous_entry;
                            break;
                        }
                        // the uncommitted range still includes the newly
                        // committed pages
                        return 0;
                    }
                }
            }
            last_entry->Flags &= ~HEAP_ENTRY_LAST_ENTRY;

            range->Address += *size;
            range->Size -= *size;
            if (range->Size == 0) {
                if (range->Address == (unsigned long)segment->LastValidEntry) {
                    first_entry->Flags = HEAP_ENTRY_LAST_ENTRY;
                    segment->LastEntryInSegment = first_entry;
                } else {
                    first_entry->Flags = 0;
                    segment->LastEntryInSegment = segment->FirstEntry;
                }
                *link = range->Next;
                RtlpDestroyUnCommittedRange(segment, range);
                segment->NumberOfUnCommittedRanges -= 1;
            } else {
                first_entry->Flags = HEAP_ENTRY_LAST_ENTRY;
                segment->LastEntryInSegment = first_entry;
            }
            first_entry->SegmentIndex = last_entry->SegmentIndex;
            first_entry->Size =
                (unsigned short)(*size >> HEAP_GRANULARITY_SHIFT);
            first_entry->PreviousSize = last_entry->Size;
            if (!(first_entry->Flags & HEAP_ENTRY_LAST_ENTRY)) {
                (first_entry + first_entry->Size)->PreviousSize =
                    first_entry->Size;
            }
            if (segment->LargestUnCommittedRange == 0) {
                range = segment->UnCommittedRanges;
                while (range != 0) {
                    if (range->Size >= segment->LargestUnCommittedRange) {
                        segment->LargestUnCommittedRange = range->Size;
                    }
                    range = range->Next;
                }
            }
            return (HEAP_FREE_ENTRY *)first_entry;
        }
        previous_range = range;
        link = &range->Next;
    }
    return 0;
}

// the caller must release any segment memory it supplied
NTSTATUS __stdcall RtlpDestroyHeapSegment(HEAP_SEGMENT *segment)
{
    void *base;
    unsigned long size;

    if (!(segment->Flags & HEAP_SEGMENT_USER_ALLOCATED)) {
        base = segment->BaseAddress;
        size = 0;
        return NtFreeVirtualMemory(&base, &size, MEM_RELEASE);
    }
    return STATUS_SUCCESS;
}

HEAP_FREE_ENTRY *__stdcall RtlpCoalesceFreeBlocks(HEAP *heap,
                                                  HEAP_FREE_ENTRY *block,
                                                  unsigned long *size,
                                                  BOOLEAN remove_from_free_list)
{
    HEAP_FREE_ENTRY *before;
    HEAP_FREE_ENTRY *after;

    // PreviousSize is zero just after a gap, so before points back to block
    before = (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)block - block->PreviousSize);
    if (before != block && !(before->Flags & HEAP_ENTRY_BUSY) &&
        *size + before->Size <= HEAP_MAXIMUM_BLOCK_SIZE) {
        if (remove_from_free_list) {
            RtlpRemoveFreeBlock(heap, block);
            heap->TotalFreeSize -= block->Size;
            remove_from_free_list = FALSE;
        }
        RtlpRemoveFreeBlock(heap, before);
        before->Flags = block->Flags & HEAP_ENTRY_LAST_ENTRY;
        if (before->Flags & HEAP_ENTRY_LAST_ENTRY) {
            heap->Segments[before->SegmentIndex]->LastEntryInSegment =
                (HEAP_ENTRY *)before;
        }
        *size += before->Size;
        heap->TotalFreeSize -= before->Size;
        block = before;
        block->Size = (unsigned short)*size;
        if (!(block->Flags & HEAP_ENTRY_LAST_ENTRY)) {
            ((HEAP_ENTRY *)block + *size)->PreviousSize = (unsigned short)*size;
        }
    }
    if (!(block->Flags & HEAP_ENTRY_LAST_ENTRY)) {
        after = (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)block + *size);
        if (!(after->Flags & HEAP_ENTRY_BUSY) &&
            *size + after->Size <= HEAP_MAXIMUM_BLOCK_SIZE) {
            if (remove_from_free_list) {
                RtlpRemoveFreeBlock(heap, block);
                heap->TotalFreeSize -= block->Size;
            }
            block->Flags = after->Flags & HEAP_ENTRY_LAST_ENTRY;
            if (block->Flags & HEAP_ENTRY_LAST_ENTRY) {
                heap->Segments[block->SegmentIndex]->LastEntryInSegment =
                    (HEAP_ENTRY *)block;
            }
            RtlpRemoveFreeBlock(heap, after);
            *size += after->Size;
            heap->TotalFreeSize -= after->Size;
            block->Size = (unsigned short)*size;
            if (!(block->Flags & HEAP_ENTRY_LAST_ENTRY)) {
                ((HEAP_ENTRY *)block + *size)->PreviousSize =
                    (unsigned short)*size;
            }
        }
    }
    return block;
}

// granules to borrow when the final fragment would be too small
#define LEFTOVER_ADDED_GRANULES 16

void __stdcall RtlpInsertFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *block,
                                   unsigned long size)
{
    unsigned short previous_size;
    unsigned short piece_size;
    unsigned char flags;
    unsigned char segment_index;
    HEAP_SEGMENT *segment;

    previous_size = block->PreviousSize;
    segment_index = block->SegmentIndex;
    segment = heap->Segments[segment_index];
    flags = block->Flags;
    heap->TotalFreeSize += size;
    while (size != 0) {
        // only the last fragment inherits HEAP_ENTRY_LAST_ENTRY
        if (size > HEAP_MAXIMUM_BLOCK_SIZE) {
            piece_size = HEAP_MAXIMUM_BLOCK_SIZE;
            // a single granule cannot hold a HEAP_FREE_ENTRY
            if (size == HEAP_MAXIMUM_BLOCK_SIZE + 1) {
                piece_size -= LEFTOVER_ADDED_GRANULES;
            }
            block->Flags = 0;
        } else {
            piece_size = (unsigned short)size;
            block->Flags = flags;
        }
        block->PreviousSize = previous_size;
        block->SegmentIndex = segment_index;
        block->Size = piece_size;
        RtlpInsertFreeBlockDirect(heap, block, piece_size);
        previous_size = piece_size;
        size -= piece_size;
        block = (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)block + piece_size);
        if ((HEAP_ENTRY *)block >= segment->LastValidEntry) {
            return;
        }
    }
    if (!(flags & HEAP_ENTRY_LAST_ENTRY)) {
        block->PreviousSize = previous_size;
    }
}

HEAP_ENTRY_EXTRA *__stdcall RtlpGetExtraStuffPointer(HEAP_ENTRY *block)
{
    if (block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC) {
        return &CONTAINING_RECORD(block, HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock)
                    ->ExtraStuff;
    }
    return (HEAP_ENTRY_EXTRA *)(block + block->Size - 1);
}

void *__stdcall RtlDestroyHeap(HEAP *heap)
{
    LIST_ENTRY *head;
    LIST_ENTRY *next;
    HEAP_UCR_SEGMENT *ucr_segment;
    HEAP_SEGMENT *segment;
    void *base;
    unsigned long size;
    unsigned long segment_index;

    if (heap == 0) {
        return 0;
    }
    head = &heap->VirtualAllocdBlocks;
    next = head->Flink;
    while (head != next) {
        base = next;
        next = next->Flink;
        size = 0;
        NtFreeVirtualMemory(&base, &size, MEM_RELEASE);
    }
    if (!(heap->Flags & HEAP_NO_SERIALIZE)) {
        heap->LockVariable = 0;
    }
    ucr_segment = heap->UCRSegments;
    heap->UCRSegments = 0;
    while (ucr_segment) {
        base = ucr_segment;
        ucr_segment = ucr_segment->Next;
        size = 0;
        NtFreeVirtualMemory(&base, &size, MEM_RELEASE);
    }
    // release the first segment last because it contains the heap header
    segment_index = HEAP_MAXIMUM_SEGMENTS;
    while (segment_index--) {
        segment = heap->Segments[segment_index];
        if (segment) {
            RtlpDestroyHeapSegment(segment);
        }
    }
    return 0;
}
