// Xbox heap allocator. sizes in the free lists count granules, while virtual
// memory calls take bytes

#include <excpt.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "system/compiler.h"
#include "xapi/debug.h"
#include "xapi/rtl_heap.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "xboxkrnl/types.h"
#include "xapi/rtl_heap/values.inc"

#define FLG_HEAP_ENABLE_TAGGING 0x00000800
#define FLG_HEAP_DISABLE_COALESCING 0x00200000

#define HEAP_DISABLE_COALESCE_ON_FREE 0x00000080 // unused
#define HEAP_LOCK_USER_ALLOCATED 0x80000000 // caller-supplied lock
// flags that apply to every operation on this heap
#define HEAP_FORCE_FLAGS 0x6001007d

#define HEAP_SIGNATURE 0xeeffeeff
#define HEAP_SEGMENT_SIGNATURE 0xffeeffee

#define HEAP_GRANULARITY (1 << HEAP_GRANULARITY_SHIFT)

#define ROUND_UP_TO_POWER2(x, n) (((unsigned long)(x) + ((n) - 1)) & ~((n) - 1))

// callers update TotalFreeSize. each of FreeLists[1] through FreeLists[127]
// holds blocks of one size. larger blocks share FreeLists[0], sorted by size

// XOR clears the bit only if the list was previously nonempty
static __inline void RtlpClearFreeListBit(HEAP *heap, HEAP_FREE_ENTRY *block)
{
    unsigned long index;
    unsigned long bit;

    index = block->Size >> 3;
    bit = 1 << (block->Size & 7);
    heap->u.FreeListsInUseBytes[index] ^= bit;
}

static __forceinline void
RtlpFastRemoveDedicatedFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *block)
{
    LIST_ENTRY *next = block->FreeList.Flink;
    LIST_ENTRY *previous = block->FreeList.Blink;

    previous->Flink = next;
    next->Blink = previous;
    if (next == previous) {
        RtlpClearFreeListBit(heap, block);
    }
}

static __inline void RtlpFastRemoveFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *block)
{
    LIST_ENTRY *next = block->FreeList.Flink;
    LIST_ENTRY *previous = block->FreeList.Blink;

    previous->Flink = next;
    next->Blink = previous;
    if (next == previous && block->Size < HEAP_MAXIMUM_FREELISTS) {
        RtlpClearFreeListBit(heap, block);
    }
}

// set block->Size before insertion. the bitmap uses it as the index
static __forceinline void
RtlpFastInsertDedicatedFreeBlockDirect(HEAP *heap, HEAP_FREE_ENTRY *block,
                                       unsigned short size)
{
    LIST_ENTRY *head = &heap->FreeLists[size];

    if (head->Flink == head) {
        unsigned long index;
        unsigned long bit;

        if ((index = block->Size >> 3)) {
            _WriteBarrier();
        }
        bit = 1UL << (block->Size & 7);
        heap->u.FreeListsInUseBytes[index] |= bit;
    }
    InsertTailList(head, &block->FreeList);
}

// insert before the first block of equal or greater size
#define RtlpFastInsertNonDedicatedFreeBlockDirect(H, FB, SIZE)                 \
    {                                                                          \
        LIST_ENTRY *head;                                                      \
        LIST_ENTRY *next;                                                      \
        HEAP_FREE_ENTRY *larger;                                               \
        head = &(H)->FreeLists[0];                                             \
        next = (H)->FreeLists[0].Flink;                                        \
        while (&(H)->FreeLists[0] != next) {                                   \
            larger = CONTAINING_RECORD(next, HEAP_FREE_ENTRY, FreeList);       \
            if ((SIZE) <= larger->Size)                                        \
                break;                                                         \
            next = next->Flink;                                                \
        }                                                                      \
        InsertTailList(next, &(FB)->FreeList);                                 \
    }

// optional pseudo-tag table following the heap header
#define HEAP_NUMBER_OF_PSEUDO_TAG 129
#define HEAP_PSEUDO_TAG_ENTRY_SIZE 12

// a region of pages with the same attributes
typedef struct MEMORY_BASIC_INFORMATION {
    void *BaseAddress;
    void *AllocationBase;
    unsigned long AllocationProtect;
    unsigned long RegionSize; // bytes, from BaseAddress
    unsigned long State; // MEM_COMMIT, MEM_RESERVE or MEM_FREE
    unsigned long Protect;
    unsigned long Type;
} MEMORY_BASIC_INFORMATION;

// event is a DEBUG_MONITOR_HEAP_ event
static __inline void RtlpNotifyDebugMonitor(unsigned long event, void *address,
                                            unsigned long size)
{
    DebugMonitorHeapEvent notification;
    DebugMonitor *monitor;

    notification.address = address;
    notification.size = size;
    notification.unk_8 = 0;
    monitor = KeGetCurrentPrcb()->DebugMonitorData;
    if (monitor) {
        monitor->notify(event, &notification);
    }
}

// the defaults of RTL_HEAP_PARAMETERS, in bytes
unsigned long HeapSegmentReserve = HEAP_SEGMENT_RESERVE_INITIAL;

unsigned long HeapSegmentCommit = HEAP_SEGMENT_COMMIT_INITIAL;

unsigned long HeapDeCommitTotalFreeThreshold =
    HEAP_DECOMMIT_TOTAL_FREE_THRESHOLD_INITIAL;

unsigned long HeapDeCommitFreeBlockThreshold =
    HEAP_DECOMMIT_FREE_BLOCK_THRESHOLD_INITIAL;

// disabled in this build
unsigned long NtGlobalFlag;

unsigned long __stdcall RtlSizeHeap(HEAP *heap, unsigned long flags,
                                    void *block)
{
    HEAP_ENTRY *busy_block = (HEAP_ENTRY *)block - 1;

    if (!(busy_block->Flags & HEAP_ENTRY_BUSY)) {
        return (unsigned long)-1;
    }
    if (busy_block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC) {
        return CONTAINING_RECORD(busy_block, HEAP_VIRTUAL_ALLOC_ENTRY,
                                 BusyBlock)
                   ->CommitSize -
               busy_block->Size;
    }
    return (busy_block->Size << HEAP_GRANULARITY_SHIFT) -
           busy_block->UnusedBytes;
}

// turn committed memory after the segment header into a single free block. fail
// if the reservation cannot fit the block header or the commit fails
BOOLEAN __stdcall RtlpInitializeHeapSegment(HEAP *heap, HEAP_SEGMENT *segment,
                                            unsigned char segment_index,
                                            unsigned long flags,
                                            void *base_address,
                                            void *uncommitted_address,
                                            void *commit_limit_address)
{
    NTSTATUS status;
    HEAP_ENTRY *first_entry;
    unsigned short previous_size;
    unsigned short size;
    unsigned long number_of_pages;
    unsigned long number_of_uncommitted_pages;
    unsigned long commit_size;

    number_of_pages =
        ((char *)commit_limit_address - (char *)base_address) / PAGE_SIZE;
    first_entry =
        (HEAP_ENTRY *)ROUND_UP_TO_POWER2(segment + 1, HEAP_GRANULARITY);
    // the heap header immediately precedes the first segment header
    if ((void *)heap == base_address) {
        previous_size = heap->Entry.Size;
    } else {
        previous_size = 0;
    }
    size = (unsigned short)(first_entry - (HEAP_ENTRY *)segment);
    if ((char *)(first_entry + 1) >= (char *)uncommitted_address) {
        if ((char *)(first_entry + 1) >= (char *)commit_limit_address) {
            return FALSE;
        }
        commit_size = (char *)(first_entry + 1) - (char *)uncommitted_address;
        status = NtAllocateVirtualMemory(&uncommitted_address, 0, &commit_size,
                                         MEM_COMMIT, PAGE_READWRITE);
        if (!NT_SUCCESS(status)) {
            return FALSE;
        }
        uncommitted_address = (char *)uncommitted_address + commit_size;
    }
    number_of_uncommitted_pages =
        ((char *)commit_limit_address - (char *)uncommitted_address) /
        PAGE_SIZE;
    segment->Entry.PreviousSize = previous_size;
    segment->Entry.Size = size;
    segment->Entry.Flags = HEAP_ENTRY_BUSY;
    segment->Entry.SegmentIndex = segment_index;
    segment->Flags = flags;
    segment->Heap = heap;
    segment->BaseAddress = base_address;
    segment->LastValidEntry =
        (HEAP_ENTRY *)((char *)base_address + number_of_pages * PAGE_SIZE);
    segment->Signature = HEAP_SEGMENT_SIGNATURE;
    segment->FirstEntry = first_entry;
    segment->NumberOfPages = number_of_pages;
    segment->NumberOfUnCommittedPages = number_of_uncommitted_pages;
    if (number_of_uncommitted_pages) {
        RtlpInsertUnCommittedPages(segment, (unsigned long)uncommitted_address,
                                   number_of_uncommitted_pages * PAGE_SIZE);
    }
    heap->Segments[segment_index] = segment;
    previous_size = segment->Entry.Size;
    first_entry->Flags = HEAP_ENTRY_LAST_ENTRY;
    segment->LastEntryInSegment = first_entry;
    first_entry->PreviousSize = previous_size;
    first_entry->SegmentIndex = segment_index;
    RtlpInsertFreeBlock(heap, (HEAP_FREE_ENTRY *)first_entry,
                        (HEAP_ENTRY *)uncommitted_address - first_entry);
    return TRUE;
}

// commit pages in an existing segment or reserve a new one. the returned block
// is already on its free list. return null if the heap can't grow
HEAP_FREE_ENTRY *__stdcall RtlpExtendHeap(HEAP *heap,
                                          unsigned long allocation_size)
{
    NTSTATUS status;
    HEAP_SEGMENT *segment;
    HEAP_FREE_ENTRY *free_block;
    unsigned char segment_index;
    unsigned char empty_segment_index;
    unsigned long number_of_pages;
    unsigned long commit_size;
    unsigned long reserve_size;
    unsigned long free_size;
    unsigned long minimum_size;

    number_of_pages = (allocation_size + PAGE_SIZE - 1) / PAGE_SIZE;
    free_size = number_of_pages * PAGE_SIZE;
    empty_segment_index = HEAP_MAXIMUM_SEGMENTS; // none found
    for (segment_index = 0; segment_index < HEAP_MAXIMUM_SEGMENTS;
         segment_index++) {
        segment = heap->Segments[segment_index];
        if (segment) {
            if (number_of_pages <= segment->NumberOfUnCommittedPages &&
                free_size <= segment->LargestUnCommittedRange) {
                free_block =
                    RtlpFindAndCommitPages(heap, segment, &free_size, 0);
                if (free_block) {
                    free_size = free_size >> HEAP_GRANULARITY_SHIFT;
                    free_block = RtlpCoalesceFreeBlocks(heap, free_block,
                                                        &free_size, FALSE);
                    RtlpInsertFreeBlock(heap, free_block, free_size);
                    return free_block;
                }
            }
        } else if (empty_segment_index == HEAP_MAXIMUM_SEGMENTS) {
            empty_segment_index = segment_index;
        }
    }
    if (empty_segment_index != HEAP_MAXIMUM_SEGMENTS &&
        (heap->Flags & HEAP_GROWABLE)) {
        segment = 0;
        // reserve another page for the segment header
        minimum_size = allocation_size + PAGE_SIZE;
        if (minimum_size > heap->SegmentReserve) {
            reserve_size = minimum_size;
        } else {
            reserve_size = heap->SegmentReserve;
        }
        status = NtAllocateVirtualMemory((void **)&segment, 0, &reserve_size,
                                         MEM_RESERVE, PAGE_READWRITE);
        // retry with progressively smaller reservations
        while (!NT_SUCCESS(status) && reserve_size != minimum_size) {
            reserve_size = reserve_size / 2;
            if (reserve_size < minimum_size) {
                reserve_size = minimum_size;
            }
            status =
                NtAllocateVirtualMemory((void **)&segment, 0, &reserve_size,
                                        MEM_RESERVE, PAGE_READWRITE);
        }
        if (NT_SUCCESS(status)) {
            heap->SegmentReserve += reserve_size;
            if (minimum_size > heap->SegmentCommit) {
                commit_size = minimum_size;
            } else {
                commit_size = heap->SegmentCommit;
            }
            status = NtAllocateVirtualMemory((void **)&segment, 0, &commit_size,
                                             MEM_COMMIT, PAGE_READWRITE);
            if (NT_SUCCESS(status) &&
                !RtlpInitializeHeapSegment(heap, segment, empty_segment_index,
                                           0, segment,
                                           (char *)segment + commit_size,
                                           (char *)segment + reserve_size)) {
                status = STATUS_NO_MEMORY;
            }
            if (NT_SUCCESS(status)) {
                return (HEAP_FREE_ENTRY *)segment->FirstEntry;
            }
            NtFreeVirtualMemory((void **)&segment, &reserve_size, MEM_RELEASE);
        }
    }
    return 0;
}

// decommit whole pages in an unlisted free block. return any fragments to the
// free lists, or the entire block if no pages can be released
void __stdcall RtlpDeCommitFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *free_block,
                                     unsigned long free_size)
{
    NTSTATUS status;
    unsigned long decommit_address;
    unsigned long decommit_size;
    unsigned short leading_free_size;
    unsigned short trailing_free_size;
    HEAP_SEGMENT *segment;
    HEAP_ENTRY *block_before;
    HEAP_FREE_ENTRY *trailing_free_block;
    HEAP_ENTRY *block_after;
    HEAP_UNCOMMMTTED_RANGE *uncommitted_range;

    if (heap->CommitRoutine != 0) {
        RtlpInsertFreeBlock(heap, free_block, free_size);
        return;
    }
    block_before = 0;
    segment = heap->Segments[free_block->SegmentIndex];
    decommit_address = ROUND_UP_TO_POWER2(free_block, PAGE_SIZE);
    leading_free_size = (unsigned short)((HEAP_ENTRY *)decommit_address -
                                         (HEAP_ENTRY *)free_block);
    // a one-granule fragment cannot hold a HEAP_FREE_ENTRY. keep the adjacent
    // page committed so the fragment is large enough
    if (leading_free_size == 1) {
        decommit_address += PAGE_SIZE;
        leading_free_size += PAGE_SIZE >> HEAP_GRANULARITY_SHIFT;
    } else if (free_block->PreviousSize != 0) {
        if (decommit_address == (unsigned long)free_block) {
            block_before = (HEAP_ENTRY *)free_block - free_block->PreviousSize;
        }
    }
    block_after = 0;
    trailing_free_block =
        (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)free_block + free_size);
    decommit_size = (unsigned long)trailing_free_block & ~(PAGE_SIZE - 1);
    trailing_free_size = (unsigned short)((HEAP_ENTRY *)trailing_free_block -
                                          (HEAP_ENTRY *)decommit_size);
    if (trailing_free_size == 1) {
        decommit_size -= PAGE_SIZE;
        trailing_free_size += PAGE_SIZE >> HEAP_GRANULARITY_SHIFT;
    } else if (trailing_free_size == 0 &&
               !(free_block->Flags & HEAP_ENTRY_LAST_ENTRY)) {
        block_after = (HEAP_ENTRY *)trailing_free_block;
    }
    trailing_free_block =
        (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)trailing_free_block -
                            trailing_free_size);
    if (decommit_size > decommit_address) {
        decommit_size -= decommit_address;
    } else {
        decommit_size = 0;
    }
    if (decommit_size == 0) {
        RtlpInsertFreeBlock(heap, free_block, free_size);
        return;
    }
    // reserve an entry before decommitting so RtlpInsertUnCommittedPages can
    // always record the range
    uncommitted_range = RtlpCreateUnCommittedRange(segment);
    if (uncommitted_range == 0) {
        RtlpInsertFreeBlock(heap, free_block, free_size);
        return;
    }
    status = NtFreeVirtualMemory((void **)&decommit_address, &decommit_size,
                                 MEM_DECOMMIT);
    RtlpDestroyUnCommittedRange(segment, uncommitted_range);
    if (NT_SUCCESS(status)) {
        RtlpInsertUnCommittedPages(segment, decommit_address, decommit_size);
        segment->NumberOfUnCommittedPages += decommit_size / PAGE_SIZE;
        if (leading_free_size != 0) {
            free_block->Flags = HEAP_ENTRY_LAST_ENTRY;
            free_block->Size = leading_free_size;
            heap->TotalFreeSize += leading_free_size;
            segment->LastEntryInSegment = (HEAP_ENTRY *)free_block;
            RtlpInsertFreeBlockDirect(heap, free_block, leading_free_size);
        } else if (block_before != 0) {
            block_before->Flags |= HEAP_ENTRY_LAST_ENTRY;
            segment->LastEntryInSegment = block_before;
        } else if ((unsigned long)segment->LastEntryInSegment >=
                       decommit_address &&
                   (unsigned long)segment->LastEntryInSegment <
                       decommit_address + decommit_size) {
            segment->LastEntryInSegment = segment->FirstEntry;
        }
        if (trailing_free_size != 0) {
            trailing_free_block->PreviousSize = 0;
            trailing_free_block->SegmentIndex = segment->Entry.SegmentIndex;
            trailing_free_block->Flags = 0;
            trailing_free_block->Size = trailing_free_size;
            ((HEAP_ENTRY *)trailing_free_block + trailing_free_size)
                ->PreviousSize = trailing_free_size;
            RtlpInsertFreeBlockDirect(heap, trailing_free_block,
                                      trailing_free_size);
            heap->TotalFreeSize += trailing_free_size;
        } else if (block_after != 0) {
            block_after->PreviousSize = 0;
        }
    } else {
        RtlpInsertFreeBlock(heap, free_block, free_size);
    }
}

// reservation size alignment when the caller provides only commit_size
#define MM_ALLOCATION_GRANULARITY 0x10000
// default maximum allocation size
#define HEAP_MAXIMUM_ALLOCATION_DEFAULT 0x7ffdefff
// initial reservation in pages when both sizes are zero
#define HEAP_DEFAULT_RESERVE_PAGES 64
// uncommitted range descriptors after the heap header
#define HEAP_INITIAL_UNCOMMITTED_RANGES 8
// placeholder until the heap lock has an address
#define HEAP_OWN_LOCK ((RTL_CRITICAL_SECTION *)-1)
// alignment after the heap header, in bytes
#define HEAP_HEADER_ALIGNMENT 8
// unused terminator for the free list bitmap
#define HEAP_FREE_LISTS_TERMINATOR 0xffff

void *__stdcall RtlCreateHeap(unsigned long flags, void *heap_base,
                              unsigned long reserve_size,
                              unsigned long commit_size,
                              RTL_CRITICAL_SECTION *lock,
                              RTL_HEAP_PARAMETERS *parameters)
{
    NTSTATUS status;
    HEAP *heap = 0;
    LIST_ENTRY *free_list_head;
    unsigned long size_of_heap_header;
    unsigned long segment_flags;
    void *committed_base;
    void *uncommitted_base;
    MEMORY_BASIC_INFORMATION memory_information;
    unsigned long n;
    unsigned long initial_count_of_unused_uncommitted_ranges;
    void *next_heap_header_address;
    HEAP_UNCOMMMTTED_RANGE *uncommitted_range;
    HEAP_UNCOMMMTTED_RANGE **link;
    RTL_HEAP_PARAMETERS parameters_copy;
    void *supplied;
    RTL_CRITICAL_SECTION *lock_variable;

    status = STATUS_SUCCESS;
    memset(&parameters_copy, 0, sizeof(parameters_copy));
    if (parameters) {
        __try {
            if (parameters->Length == sizeof(*parameters)) {
                memmove(&parameters_copy, parameters, sizeof(*parameters));
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            status = GetExceptionCode();
        }
        if (!NT_SUCCESS(status)) {
            return 0;
        }
    }
    parameters = &parameters_copy;
    if (NtGlobalFlag & FLG_HEAP_DISABLE_COALESCING) {
        ((unsigned char *)&flags)[0] |= HEAP_DISABLE_COALESCE_ON_FREE;
    }
    if (parameters->SegmentReserve == 0) {
        parameters->SegmentReserve = HeapSegmentReserve;
    }
    if (parameters->SegmentCommit == 0) {
        parameters->SegmentCommit = HeapSegmentCommit;
    }
    if (parameters->DeCommitFreeBlockThreshold == 0) {
        parameters->DeCommitFreeBlockThreshold = HeapDeCommitFreeBlockThreshold;
    }
    if (parameters->DeCommitTotalFreeThreshold == 0) {
        parameters->DeCommitTotalFreeThreshold = HeapDeCommitTotalFreeThreshold;
    }
    if (parameters->MaximumAllocationSize == 0) {
        parameters->MaximumAllocationSize = HEAP_MAXIMUM_ALLOCATION_DEFAULT;
    }
    if (parameters->VirtualMemoryThreshold == 0 ||
        parameters->VirtualMemoryThreshold > HEAP_MAXIMUM_BLOCK_BYTES) {
        parameters->VirtualMemoryThreshold = HEAP_MAXIMUM_BLOCK_BYTES;
    }
    if (!commit_size) {
        commit_size = PAGE_SIZE;
        if (!reserve_size) {
            reserve_size = HEAP_DEFAULT_RESERVE_PAGES * commit_size;
        } else {
            reserve_size = ROUND_UP_TO_POWER2(reserve_size, PAGE_SIZE);
        }
    } else {
        commit_size = ROUND_UP_TO_POWER2(commit_size, PAGE_SIZE);
        if (!reserve_size) {
            reserve_size =
                ROUND_UP_TO_POWER2(commit_size, MM_ALLOCATION_GRANULARITY);
        } else {
            reserve_size = ROUND_UP_TO_POWER2(reserve_size, PAGE_SIZE);
        }
    }
    size_of_heap_header = sizeof(HEAP);
    if (!(flags & HEAP_NO_SERIALIZE)) {
        if (lock) {
            ((unsigned char *)&flags)[3] |= HEAP_LOCK_USER_ALLOCATED >> 24;
        } else {
            // the heap owns the lock and stores it after the header
            size_of_heap_header += sizeof(RTL_CRITICAL_SECTION);
            lock = HEAP_OWN_LOCK;
        }
    } else if (lock) {
        return 0;
    }
    supplied = heap_base;
    _ReadWriteBarrier();
    if (supplied) {
        if (parameters->CommitRoutine) {
            if (parameters->InitialCommit == 0 ||
                parameters->InitialReserve == 0 ||
                parameters->InitialCommit > parameters->InitialReserve ||
                (flags & HEAP_GROWABLE)) {
                return 0;
            }
            committed_base = supplied;
            uncommitted_base =
                (char *)committed_base + parameters->InitialCommit;
            reserve_size = parameters->InitialReserve;
            memset(committed_base, 0, PAGE_SIZE);
        } else {
            status = NtQueryVirtualMemory(heap_base, &memory_information);
            if (!NT_SUCCESS(status)) {
                return 0;
            }
            if (memory_information.BaseAddress != heap_base) {
                return 0;
            }
            if (memory_information.State == MEM_FREE) {
                return 0;
            }
            committed_base = memory_information.BaseAddress;
            // for caller-supplied memory, query the committed region and any
            // following reservation. if the entire range is reserved, commit
            // one page and keep the requested reserve_size
            if (memory_information.State == MEM_COMMIT) {
                memset(committed_base, 0, PAGE_SIZE);
                commit_size = memory_information.RegionSize;
                {
                    unsigned long length = commit_size;
                    _ReadWriteBarrier();
                    uncommitted_base = (char *)committed_base + length;
                }
                status =
                    NtQueryVirtualMemory(uncommitted_base, &memory_information);
                reserve_size = commit_size;
                if (NT_SUCCESS(status) &&
                    memory_information.State == MEM_RESERVE) {
                    reserve_size += memory_information.RegionSize;
                }
            } else {
                commit_size = PAGE_SIZE;
                uncommitted_base = committed_base;
            }
        }
        segment_flags = HEAP_SEGMENT_USER_ALLOCATED;
        {
            void *const *slot = &heap_base;
            void *const *const *key = &slot;
            heap = (HEAP *)**key;
            _ReadWriteBarrier();
        }
    } else {
        if (parameters->CommitRoutine) {
            return 0;
        }
        status = NtAllocateVirtualMemory((void **)&heap, 0, &reserve_size,
                                         MEM_RESERVE, PAGE_READWRITE);
        if (!NT_SUCCESS(status)) {
            return 0;
        }
        segment_flags = 0;
        if (!commit_size) {
            commit_size = PAGE_SIZE;
        }
        committed_base = heap;
        uncommitted_base = heap;
    }
    if (committed_base == uncommitted_base) {
        status = NtAllocateVirtualMemory(&committed_base, 0, &commit_size,
                                         MEM_COMMIT, PAGE_READWRITE);
        if (!NT_SUCCESS(status)) {
            if (!heap_base) {
                NtFreeVirtualMemory((void **)&heap, &reserve_size, MEM_RELEASE);
            }
            return 0;
        }
        uncommitted_base = (char *)uncommitted_base + commit_size;
    }
    // the heap header is followed by range descriptors, optional pseudo-tags
    // and the heap lock
    next_heap_header_address = heap + 1;
    uncommitted_range = (HEAP_UNCOMMMTTED_RANGE *)ROUND_UP_TO_POWER2(
        next_heap_header_address, HEAP_HEADER_ALIGNMENT);
    initial_count_of_unused_uncommitted_ranges =
        HEAP_INITIAL_UNCOMMITTED_RANGES;
    size_of_heap_header +=
        initial_count_of_unused_uncommitted_ranges * sizeof(*uncommitted_range);
    link = &heap->UnusedUnCommittedRanges;
    while (initial_count_of_unused_uncommitted_ranges--) {
        *link = uncommitted_range;
        link = &uncommitted_range->Next;
        uncommitted_range += 1;
    }
    next_heap_header_address = uncommitted_range;
    *link = 0;
    if (NtGlobalFlag & FLG_HEAP_ENABLE_TAGGING) {
        heap->PseudoTagEntries = (void *)ROUND_UP_TO_POWER2(
            next_heap_header_address, HEAP_HEADER_ALIGNMENT);
        size_of_heap_header +=
            HEAP_NUMBER_OF_PSEUDO_TAG * HEAP_PSEUDO_TAG_ENTRY_SIZE;
        next_heap_header_address =
            (char *)heap->PseudoTagEntries +
            HEAP_NUMBER_OF_PSEUDO_TAG * HEAP_PSEUDO_TAG_ENTRY_SIZE;
    }
    size_of_heap_header =
        ROUND_UP_TO_POWER2(size_of_heap_header, HEAP_GRANULARITY);
    heap->Entry.Size =
        (unsigned short)(size_of_heap_header >> HEAP_GRANULARITY_SHIFT);
    heap->Entry.Flags = HEAP_ENTRY_BUSY;
    heap->Signature = HEAP_SIGNATURE;
    {
        HEAP *dest = heap;
        _ReadWriteBarrier();
        dest->Flags = flags;
    }
    {
        unsigned long force = flags & HEAP_FORCE_FLAGS;
        if (force) {
            _ReadWriteBarrier();
        }
        heap->ForceFlags = force;
    }
    heap->FreeListsInUseTerminate = HEAP_FREE_LISTS_TERMINATOR;
    heap->HeaderValidateLength =
        (unsigned short)((char *)next_heap_header_address - (char *)heap);
    heap->HeaderValidateCopy = 0;
    free_list_head = &heap->FreeLists[0];
    n = HEAP_MAXIMUM_FREELISTS;
    while (n--) {
        InitializeListHead(free_list_head);
        free_list_head++;
    }
    InitializeListHead(&heap->VirtualAllocdBlocks);
    lock_variable = lock;
    if (lock == HEAP_OWN_LOCK) {
        lock_variable = next_heap_header_address;
        RtlInitializeCriticalSection(lock_variable);
    }
    heap->LockVariable = lock_variable;
    if (!RtlpInitializeHeapSegment(
            heap, (HEAP_SEGMENT *)((char *)heap + size_of_heap_header), 0,
            segment_flags, committed_base, uncommitted_base,
            (char *)committed_base + reserve_size)) {
        // only caller-supplied memory can fail here
        return 0;
    }
    heap->ProcessHeapsListIndex = 0;
    heap->SegmentReserve = parameters->SegmentReserve;
    heap->SegmentCommit = parameters->SegmentCommit;
    heap->DeCommitFreeBlockThreshold =
        parameters->DeCommitFreeBlockThreshold >> HEAP_GRANULARITY_SHIFT;
    heap->DeCommitTotalFreeThreshold =
        parameters->DeCommitTotalFreeThreshold >> HEAP_GRANULARITY_SHIFT;
    heap->MaximumAllocationSize = parameters->MaximumAllocationSize;
    heap->VirtualMemoryThreshold =
        ROUND_UP_TO_POWER2(parameters->VirtualMemoryThreshold,
                           HEAP_GRANULARITY) >>
        HEAP_GRANULARITY_SHIFT;
    heap->CommitRoutine = parameters->CommitRoutine;
    // AlignRound includes the block header and rounds the request up to a whole
    // number of granules
    heap->AlignRound = HEAP_GRANULARITY - 1 + sizeof(HEAP_ENTRY);
    heap->AlignMask = ~(HEAP_GRANULARITY - 1);
    return heap;
}

void *__stdcall RtlAllocateHeap(void *heap_handle, unsigned long flags,
                                unsigned long size)
{
    HEAP *heap = heap_handle;
    unsigned long *in_use_word;
    unsigned long in_use_bits;
    unsigned long allocation_size;
    unsigned long free_size;
    unsigned long allocation_index;
    LIST_ENTRY *free_list_head;
    LIST_ENTRY *next;
    HEAP_ENTRY *busy_block;
    HEAP_FREE_ENTRY *free_block;
    HEAP_FREE_ENTRY *split_block;
    HEAP_FREE_ENTRY *split_next;
    unsigned long in_use_index;
    unsigned char free_flags;
    NTSTATUS status;
    EXCEPTION_RECORD exception_record;
    void *return_value;
    BOOLEAN lock_acquired = FALSE;

    flags |= heap->ForceFlags;
    {
        unsigned long requested = size;
        if (!requested) {
            ++requested;
        }
        // @bug arithmetic: adding overhead to a size of 0xffffffe1 or more
        // wraps the allocation to 0 or 16 bytes. requests from 0xffffffd1
        // through 0xffffffe0 wrap to 16 bytes when the virtual allocation
        // header is added
        allocation_size =
            (requested + HEAP_GRANULARITY - 1 + sizeof(HEAP_ENTRY)) &
            ~(HEAP_GRANULARITY - 1);
    }
    if ((allocation_index = allocation_size >> HEAP_GRANULARITY_SHIFT)) {
        _ReadWriteBarrier();
    }
    __try {
        if (!(flags & HEAP_NO_SERIALIZE)) {
            RtlEnterCriticalSection(heap->LockVariable);
            lock_acquired = TRUE;
        }
        if (allocation_index < HEAP_MAXIMUM_FREELISTS) {
            free_list_head = &heap->FreeLists[allocation_index];
            if (free_list_head->Flink != free_list_head) {
                free_block = CONTAINING_RECORD(free_list_head->Blink,
                                               HEAP_FREE_ENTRY, FreeList);
                free_flags = free_block->Flags;
                RtlpFastRemoveDedicatedFreeBlock(heap, free_block);
                heap->TotalFreeSize -= allocation_index;
                busy_block = (HEAP_ENTRY *)free_block;
                busy_block->Flags =
                    HEAP_ENTRY_BUSY | (free_flags & HEAP_ENTRY_LAST_ENTRY);
                busy_block->UnusedBytes =
                    (unsigned char)(allocation_size - size);
                busy_block->SmallTagIndex = 0;
            } else {
                // find the next nonempty list, skipping 32 at a time. mask out
                // smaller sizes in the first word
                in_use_index = allocation_index >> 5;
                in_use_word = &heap->u.FreeListsInUseUlong[in_use_index];
                in_use_bits =
                    *in_use_word++ & ~((1UL << (allocation_index & 0x1f)) - 1);
                switch (in_use_index) {
                case 0:
                    if (in_use_bits) {
                        free_list_head = &heap->FreeLists[0];
                        break;
                    }
                    in_use_bits = *in_use_word++;
                case 1:
                    if (in_use_bits) {
                        free_list_head = &heap->FreeLists[32];
                        break;
                    }
                    in_use_bits = *in_use_word++;
                case 2:
                    if (in_use_bits) {
                        free_list_head = &heap->FreeLists[64];
                        break;
                    }
                    in_use_bits = *in_use_word++;
                case 3:
                    if (in_use_bits) {
                        free_list_head = &heap->FreeLists[96];
                        break;
                    }
                default:
                    goto search_large_list;
                }
                free_list_head += RtlFindFirstSetRightMember(in_use_bits);
                free_block = CONTAINING_RECORD(free_list_head->Blink,
                                               HEAP_FREE_ENTRY, FreeList);
                RtlpFastRemoveDedicatedFreeBlock(heap, free_block);
            split:
                // split off the requested granules. leave a lone spare granule
                // with the allocation because it cannot hold a free block
                // header
                free_flags = free_block->Flags;
                if ((heap->TotalFreeSize -= free_block->Size) !=
                    ((busy_block = (HEAP_ENTRY *)free_block) == 0)) {
                    _ReadWriteBarrier();
                }
                busy_block->Flags = HEAP_ENTRY_BUSY;
                free_size = busy_block->Size - allocation_index;
                busy_block->Size = (unsigned short)allocation_index;
                busy_block->UnusedBytes =
                    (unsigned char)(allocation_size - size);
                busy_block->SmallTagIndex = 0;
                if (free_size != 0) {
                    if (free_size == 1) {
                        busy_block->Size += 1;
                        busy_block->UnusedBytes += sizeof(HEAP_ENTRY);
                    } else {
                        split_block =
                            (HEAP_FREE_ENTRY *)(busy_block + allocation_index);
                        split_block->Flags = free_flags;
                        split_block->PreviousSize =
                            (unsigned short)allocation_index;
                        split_block->SegmentIndex = busy_block->SegmentIndex;
                        split_block->Size = (unsigned short)free_size;
                        if (free_flags & HEAP_ENTRY_LAST_ENTRY) {
                            split_block->Flags &= HEAP_ENTRY_LAST_ENTRY;
                            if ((unsigned short)free_size <
                                HEAP_MAXIMUM_FREELISTS) {
                                RtlpFastInsertDedicatedFreeBlockDirect(
                                    heap, split_block, free_size);
                                goto add_free_size;
                            } else {
                                RtlpFastInsertNonDedicatedFreeBlockDirect(
                                    heap, split_block,
                                    (unsigned short)free_size);
                                heap->TotalFreeSize += free_size;
                            }
                        } else {
                            split_next =
                                (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)split_block +
                                                    free_size);
                            if (split_next->Flags & HEAP_ENTRY_BUSY) {
                                split_next->PreviousSize =
                                    (unsigned short)free_size;
                                split_block->Flags &= HEAP_ENTRY_LAST_ENTRY;
                                if ((unsigned short)free_size <
                                    HEAP_MAXIMUM_FREELISTS) {
                                    RtlpFastInsertDedicatedFreeBlockDirect(
                                        heap, split_block, free_size);
                                add_free_size:
                                    heap->TotalFreeSize += free_size;
                                } else {
                                    RtlpFastInsertNonDedicatedFreeBlockDirect(
                                        heap, split_block,
                                        (unsigned short)free_size);
                                    heap->TotalFreeSize += free_size;
                                    goto inserted;
                                }
                            } else {
                                split_block->Flags = split_next->Flags;
                                RtlpFastRemoveFreeBlock(heap, split_next);
                                heap->TotalFreeSize -= split_next->Size;
                                free_size += split_next->Size;
                                if (free_size <= HEAP_MAXIMUM_BLOCK_SIZE) {
                                    split_block->Size =
                                        (unsigned short)free_size;
                                    if (!(split_block->Flags &
                                          HEAP_ENTRY_LAST_ENTRY)) {
                                        ((HEAP_ENTRY *)split_block + free_size)
                                            ->PreviousSize =
                                            (unsigned short)free_size;
                                    }
                                    split_block->Flags &= HEAP_ENTRY_LAST_ENTRY;
                                    if ((unsigned short)free_size <
                                        HEAP_MAXIMUM_FREELISTS) {
                                        RtlpFastInsertDedicatedFreeBlockDirect(
                                            heap, split_block, free_size);
                                        heap->TotalFreeSize += free_size;
                                    } else {
                                        RtlpFastInsertNonDedicatedFreeBlockDirect(
                                            heap, split_block,
                                            (unsigned short)free_size);
                                        goto add_free_size;
                                    }
                                } else {
                                    RtlpInsertFreeBlock(heap, split_block,
                                                        free_size);
                                }
                            }
                        }
                    inserted:
                        free_flags = 0;
                        if (split_block->Flags & HEAP_ENTRY_LAST_ENTRY) {
                            HEAP_SEGMENT *segment;
                            segment = heap->Segments[split_block->SegmentIndex];
                            segment->LastEntryInSegment =
                                (HEAP_ENTRY *)split_block;
                        }
                    }
                }
                if (free_flags & HEAP_ENTRY_LAST_ENTRY) {
                    busy_block->Flags |= HEAP_ENTRY_LAST_ENTRY;
                }
            }
            return_value = busy_block + 1;
            if (lock_acquired) {
                RtlLeaveCriticalSection(heap->LockVariable);
                lock_acquired = FALSE;
            }
            if (flags & HEAP_ZERO_MEMORY) {
                memset(return_value, 0, size);
            }
            __leave;
        } else if (allocation_index <= heap->VirtualMemoryThreshold) {
        search_large_list:
            // the list is sorted by size
            free_list_head = &heap->FreeLists[0];
            next = free_list_head->Blink;
            if (free_list_head != next) {
                free_block = CONTAINING_RECORD(next, HEAP_FREE_ENTRY, FreeList);
                if (free_block->Size >= allocation_index) {
                    next = free_list_head->Flink;
                    while (free_list_head != next) {
                        free_block =
                            CONTAINING_RECORD(next, HEAP_FREE_ENTRY, FreeList);
                        if (free_block->Size >= allocation_index) {
                            RemoveEntryList(&free_block->FreeList);
                            goto split;
                        }
                        next = next->Flink;
                    }
                }
            }
            free_block = RtlpExtendHeap(heap, allocation_size);
            if (free_block != 0) {
                RemoveEntryList(&free_block->FreeList);
                goto split;
            }
            status = STATUS_NO_MEMORY;
        } else if (heap->Flags & HEAP_GROWABLE) {
            HEAP_VIRTUAL_ALLOC_ENTRY *virtual_alloc_block;
            virtual_alloc_block = 0;
            allocation_size +=
                FIELD_OFFSET(HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
            status = NtAllocateVirtualMemory(
                (void **)&virtual_alloc_block, 0, &allocation_size,
                MEM_COMMIT | ((flags & HEAP_ZERO_MEMORY) ? 0 : MEM_NOZERO),
                PAGE_READWRITE);
            if (NT_SUCCESS(status)) {
                memset(virtual_alloc_block, 0, sizeof(*virtual_alloc_block));
                virtual_alloc_block->BusyBlock.Size =
                    (unsigned short)(allocation_size - size);
                virtual_alloc_block->BusyBlock.Flags =
                    HEAP_ENTRY_VIRTUAL_ALLOC | HEAP_ENTRY_EXTRA_PRESENT |
                    HEAP_ENTRY_BUSY;
                virtual_alloc_block->CommitSize = allocation_size;
                virtual_alloc_block->ReserveSize = allocation_size;
                InsertTailList(&heap->VirtualAllocdBlocks,
                               &virtual_alloc_block->Entry);
                return_value = virtual_alloc_block + 1;
                __leave;
            }
        } else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
        if (flags & HEAP_GENERATE_EXCEPTIONS) {
            exception_record.ExceptionCode = STATUS_NO_MEMORY;
            exception_record.ExceptionRecord = 0;
            exception_record.NumberParameters = 1;
            exception_record.ExceptionFlags = 0;
            exception_record.ExceptionInformation[0] = allocation_size;
            RtlRaiseException(&exception_record);
        }
        return_value = 0;
    } __finally {
        if (lock_acquired) {
            RtlLeaveCriticalSection(heap->LockVariable);
        }
    }
    if (return_value) {
        DebugMonitorHeapEvent notification;
        DebugMonitor *monitor;
        // clang-format off
        __asm { notify: }
        // clang-format on
        notification.address = return_value;
        notification.size = size;
        notification.unk_8 = 0;
        monitor = KeGetCurrentPrcb()->DebugMonitorData;
        if (monitor) {
            monitor->notify(DEBUG_MONITOR_HEAP_ALLOCATE, &notification);
        }
    }
    return return_value;
}

BOOLEAN __stdcall RtlFreeHeap(void *heap_handle, unsigned long flags,
                              void *block)
{
    HEAP *heap = heap_handle;
    NTSTATUS status;
    BOOLEAN result;
    BOOLEAN lock_acquired;
    HEAP_FREE_ENTRY *free_block;
    HEAP_VIRTUAL_ALLOC_ENTRY *virtual_alloc_block;
    unsigned long free_size;

    lock_acquired = FALSE;
    result = TRUE;
    if (block == 0) {
        return TRUE;
    }
    RtlpNotifyDebugMonitor(DEBUG_MONITOR_HEAP_FREE, block, 0);
    flags |= heap->ForceFlags;
    free_block = (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)block - 1);
    __try {
        if (!(flags & HEAP_NO_SERIALIZE)) {
            RtlEnterCriticalSection(heap->LockVariable);
            lock_acquired = TRUE;
        }
        if (!(free_block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC)) {
            free_size = free_block->Size;
            free_block =
                RtlpCoalesceFreeBlocks(heap, free_block, &free_size, FALSE);
            if (free_size < HEAP_MAXIMUM_FREELISTS) {
                LIST_ENTRY *head;

                free_block->Flags &= HEAP_ENTRY_LAST_ENTRY;
                head = &heap->FreeLists[(unsigned short)free_size];
                if (head->Flink == head) {
                    SET_FREELIST_BIT(heap, free_block);
                }
                InsertTailList(head, &free_block->FreeList);
                heap->TotalFreeSize += free_size;
            } else if (free_size >= heap->DeCommitFreeBlockThreshold &&
                       heap->TotalFreeSize + free_size >=
                           heap->DeCommitTotalFreeThreshold) {
                RtlpDeCommitFreeBlock(heap, free_block, free_size);
            } else if (free_size <= HEAP_MAXIMUM_BLOCK_SIZE) {
                free_block->Flags &= HEAP_ENTRY_LAST_ENTRY;
                RtlpFastInsertNonDedicatedFreeBlockDirect(
                    heap, free_block, (unsigned short)free_size);
                heap->TotalFreeSize += free_size;
            } else {
                RtlpInsertFreeBlock(heap, free_block, free_size);
            }
        } else {
            virtual_alloc_block = CONTAINING_RECORD(
                free_block, HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
            RemoveEntryList(&virtual_alloc_block->Entry);
            if (lock_acquired) {
                RtlLeaveCriticalSection(heap->LockVariable);
                lock_acquired = FALSE;
            }
            free_size = 0; // zero releases the whole reservation
            status = NtFreeVirtualMemory((void **)&virtual_alloc_block,
                                         &free_size, MEM_RELEASE);
            if (!NT_SUCCESS(status)) {
                result = FALSE;
            }
        }
    } __finally {
        if (lock_acquired) {
            RtlLeaveCriticalSection(heap->LockVariable);
        }
    }
    return result;
}
