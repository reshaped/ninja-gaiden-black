// XAPI implements Win32 heap calls with the NT runtime allocator. segments
// contain blocks measured in 16-byte granules. larger allocations can use
// separate virtual memory reservations
#ifndef XAPI_RTL_HEAP_H
#define XAPI_RTL_HEAP_H
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/rtl.h"

struct HEAP;
struct HEAP_UCR_SEGMENT;

// heap creation and allocation flags
#define HEAP_NO_SERIALIZE 0x1 // caller provides synchronization
// allow new segments and separate reservations above VirtualMemoryThreshold
#define HEAP_GROWABLE 0x2
#define HEAP_GENERATE_EXCEPTIONS 0x4 // a failure raises STATUS_NO_MEMORY
#define HEAP_ZERO_MEMORY 0x8 // zero the bytes the caller is given
#define HEAP_REALLOC_IN_PLACE_ONLY 0x10 // resize in place or fail
// HEAP_ENTRY_SETTABLE_FLAGS, HEAP_SETTABLE_FLAGS_SHIFT bits higher
#define HEAP_SETTABLE_USER_FLAGS 0xe00
#define HEAP_SETTABLE_FLAGS_SHIFT 4

// the caller owns this segment's memory
#define HEAP_SEGMENT_USER_ALLOCATED 0x1

// HEAP_ENTRY.Flags
#define HEAP_ENTRY_BUSY 0x01
#define HEAP_ENTRY_EXTRA_PRESENT 0x02 // the block has a HEAP_ENTRY_EXTRA
// unused flag for blocks filled with FREE_HEAP_FILL
#define HEAP_ENTRY_FILL_PATTERN 0x04
#define HEAP_ENTRY_VIRTUAL_ALLOC 0x08 // separate reservation
#define HEAP_ENTRY_LAST_ENTRY 0x10 // ends a run of committed memory
#define HEAP_ENTRY_SETTABLE_FLAGS 0xe0 // caller-defined flags

#define FREE_HEAP_FILL 0xfeeefeee

#define HEAP_GRANULARITY_SHIFT 4 // log2 of bytes per granule
// the largest block a segment holds, in granules and in bytes
#define HEAP_MAXIMUM_BLOCK_SIZE 0xff00
#define HEAP_MAXIMUM_BLOCK_BYTES                                               \
    (HEAP_MAXIMUM_BLOCK_SIZE << HEAP_GRANULARITY_SHIFT)
#define HEAP_MAXIMUM_FREELISTS 128 // the length of HEAP.FreeLists
#define HEAP_MAXIMUM_SEGMENTS 64 // the length of HEAP.Segments

// allocated block header. Xbox uses 16 bytes and NT uses eight
typedef struct HEAP_ENTRY {
    // block size in granules including the header. for a separate reservation,
    // this counts bytes beyond the requested size
    unsigned short Size;
    unsigned short PreviousSize; // previous block size or zero
    unsigned char SegmentIndex; // index in HEAP.Segments
    unsigned char Flags; // HEAP_ENTRY_ bits
    // excess bytes including the header. zero for separate reservations
    unsigned char UnusedBytes;
    unsigned char SmallTagIndex;
    unsigned char unk_8[8];
} HEAP_ENTRY;

// free blocks share the HEAP_ENTRY layout up to FreeList
typedef struct HEAP_FREE_ENTRY {
    unsigned short Size;
    unsigned short PreviousSize;
    unsigned char SegmentIndex;
    unsigned char Flags;
    unsigned char UnusedBytes;
    unsigned char SmallTagIndex;
    LIST_ENTRY FreeList;
    unsigned char unk_10[8];
} HEAP_FREE_ENTRY;

// optional block metadata located by RtlpGetExtraStuffPointer
typedef struct HEAP_ENTRY_EXTRA {
    unsigned short AllocatorBackTraceIndex;
    unsigned short TagIndex;
    unsigned long Settable; // unused caller value
    unsigned char unk_8[8];
} HEAP_ENTRY_EXTRA;

// separate reservations put the allocation immediately after this header
typedef struct HEAP_VIRTUAL_ALLOC_ENTRY {
    LIST_ENTRY Entry; // link in HEAP.VirtualAllocdBlocks
    HEAP_ENTRY_EXTRA ExtraStuff;
    unsigned long CommitSize; // bytes including the header
    unsigned long ReserveSize; // bytes
    HEAP_ENTRY BusyBlock;
} HEAP_VIRTUAL_ALLOC_ENTRY;

// reserved pages awaiting commitment. the triple M follows the NT spelling
typedef struct HEAP_UNCOMMMTTED_RANGE {
    struct HEAP_UNCOMMMTTED_RANGE *Next; // next range in address order
    unsigned long Address;
    unsigned long Size; // bytes
    unsigned long filler;
} HEAP_UNCOMMMTTED_RANGE;

// reserved address range for heap blocks
typedef struct HEAP_SEGMENT {
    HEAP_ENTRY Entry; // the segment header occupies a busy block
    unsigned long Signature;
    unsigned long Flags; // HEAP_SEGMENT_USER_ALLOCATED
    struct HEAP *Heap;
    unsigned long LargestUnCommittedRange; // bytes
    void *BaseAddress;
    unsigned long NumberOfPages;
    HEAP_ENTRY *FirstEntry;
    HEAP_ENTRY *LastValidEntry; // end of the reservation
    unsigned long NumberOfUnCommittedPages;
    unsigned long NumberOfUnCommittedRanges;
    HEAP_UNCOMMMTTED_RANGE *UnCommittedRanges;
    unsigned short AllocatorBackTraceIndex;
    unsigned short Reserved;
    HEAP_ENTRY *LastEntryInSegment;
    unsigned long unk_44;
} HEAP_SEGMENT;

// request a commit at *address and update *size with the actual byte count,
// following NtAllocateVirtualMemory semantics
typedef NTSTATUS(__stdcall *PRTL_HEAP_COMMIT_ROUTINE)(void *base,
                                                      void **address,
                                                      unsigned long *size);

// the heap header starts the first segment
typedef struct HEAP {
    HEAP_ENTRY Entry;
    unsigned long Signature;
    unsigned long Flags;
    unsigned long ForceFlags; // added to the flags of every call
    // limit in granules. larger requests need a separate reservation and fail
    // unless HEAP_GROWABLE is set
    unsigned long VirtualMemoryThreshold;
    unsigned long SegmentReserve; // bytes
    unsigned long SegmentCommit; // bytes
    // minimum size in granules for decommit once the heap reaches
    // DeCommitTotalFreeThreshold
    unsigned long DeCommitFreeBlockThreshold;
    unsigned long DeCommitTotalFreeThreshold; // granules
    unsigned long TotalFreeSize; // granules, on the free lists
    unsigned long MaximumAllocationSize; // unused size in bytes
    unsigned short ProcessHeapsListIndex;
    unsigned short HeaderValidateLength;
    void *HeaderValidateCopy;
    unsigned short NextAvailableTagIndex;
    unsigned short MaximumTagIndex;
    void *TagEntries;
    struct HEAP_UCR_SEGMENT *UCRSegments;
    HEAP_UNCOMMMTTED_RANGE *UnusedUnCommittedRanges;
    unsigned long AlignRound;
    unsigned long AlignMask;
    LIST_ENTRY VirtualAllocdBlocks;
    HEAP_SEGMENT *Segments[HEAP_MAXIMUM_SEGMENTS];
    // bits 1 through 127 mark nonempty free lists by size
    union {
        unsigned long FreeListsInUseUlong[4];
        unsigned char FreeListsInUseBytes[16];
    } u;
    unsigned short FreeListsInUseTerminate;
    unsigned short AllocatorBackTraceIndex;
    unsigned long Reserved1[2];
    void *PseudoTagEntries;
    // FreeLists[n] holds blocks of exactly n granules. blocks of 128 granules
    // or more share FreeLists[0], sorted by increasing size
    LIST_ENTRY FreeLists[HEAP_MAXIMUM_FREELISTS];
    RTL_CRITICAL_SECTION *LockVariable; // null with HEAP_NO_SERIALIZE
    PRTL_HEAP_COMMIT_ROUTINE CommitRoutine;
    unsigned long unk_588[2];
} HEAP;

// optional RtlCreateHeap parameters in bytes. zero selects the default for
// fields from SegmentReserve through VirtualMemoryThreshold
typedef struct RTL_HEAP_PARAMETERS {
    // any length other than sizeof(RTL_HEAP_PARAMETERS) resets all fields
    unsigned long Length;
    unsigned long SegmentReserve;
    unsigned long SegmentCommit;
    unsigned long DeCommitFreeBlockThreshold;
    unsigned long DeCommitTotalFreeThreshold;
    unsigned long MaximumAllocationSize;
    unsigned long VirtualMemoryThreshold; // up to HEAP_MAXIMUM_BLOCK_BYTES
    // initial memory at heap_base, used only with a custom CommitRoutine
    unsigned long InitialCommit; // committed bytes
    unsigned long InitialReserve; // total bytes including InitialCommit
    PRTL_HEAP_COMMIT_ROUTINE CommitRoutine; // null for kernel commits
    unsigned long Reserved[2];
} RTL_HEAP_PARAMETERS;

#ifdef __cplusplus
extern "C" {
#endif

// create a heap with an initial commitment of commit_size bytes, defaulting to
// one page. if reserve_size is zero, round commit_size up to a multiple of 64
// KB. two zero sizes select a 64-page reservation. failure returns null
//
// pass a lock or let the heap create one. HEAP_NO_SERIALIZE requires a null
// lock
//
// a caller-supplied heap_base can already have committed memory. in that case
// the committed range and following reservation override both sizes. if the
// caller only reserved memory, the allocator commits one page. a custom
// CommitRoutine requires heap_base, InitialCommit and InitialReserve and
// excludes HEAP_GROWABLE
void *__stdcall RtlCreateHeap(unsigned long flags, void *heap_base,
                              unsigned long reserve_size,
                              unsigned long commit_size,
                              RTL_CRITICAL_SECTION *lock,
                              RTL_HEAP_PARAMETERS *parameters);
// free all blocks and destroy the heap. the caller retains ownership of
// heap_base. accepts a null heap and always returns null
void *__stdcall RtlDestroyHeap(HEAP *heap);

// each operation combines its flags with the heap defaults.
// HEAP_GENERATE_EXCEPTIONS raises STATUS_NO_MEMORY on allocation failure

// a zero-byte request allocates one byte. failure returns null. sizes from
// 0xffffffd1 up can wrap and produce an undersized allocation
void *__stdcall RtlAllocateHeap(void *heap_handle, unsigned long flags,
                                unsigned long size);
// freeing null succeeds. only failure to release a separate reservation returns
// FALSE
BOOLEAN __stdcall RtlFreeHeap(void *heap_handle, unsigned long flags,
                              void *block);
// resize in place or move if permitted. failure returns null and preserves the
// old block. a free block appears to resize successfully. a null block or size
// above 0x7fffffff returns null without raising. HEAP_ZERO_MEMORY clears only
// newly added bytes
void *__stdcall RtlReAllocateHeap(void *heap_handle, unsigned long flags,
                                  void *block, unsigned long size);
// requested byte count or 0xffffffff for a free block
unsigned long __stdcall RtlSizeHeap(HEAP *heap, unsigned long flags,
                                    void *block);

// index of the lowest set bit. requires a nonzero argument
char __fastcall RtlFindFirstSetRightMember(unsigned long set);

// the caller holds the heap lock for the internal operations below

// acquire an unused range descriptor or return null if the pool cannot grow
HEAP_UNCOMMMTTED_RANGE *__stdcall
RtlpCreateUnCommittedRange(HEAP_SEGMENT *segment);
// recycle a range descriptor
void __stdcall RtlpDestroyUnCommittedRange(HEAP_SEGMENT *segment,
                                           HEAP_UNCOMMMTTED_RANGE *range);
// add a range and merge adjacent gaps. if no descriptor is available the heap
// loses track of the pages. the caller updates NumberOfUnCommittedPages
void __stdcall RtlpInsertUnCommittedPages(HEAP_SEGMENT *segment,
                                          unsigned long address,
                                          unsigned long size);
// commit at address_wanted or use the first large enough range for a null
// address. return an unlisted free block and set *size to the committed byte
// count. return null if no range fits or the commit fails
HEAP_FREE_ENTRY *__stdcall RtlpFindAndCommitPages(HEAP *heap,
                                                  HEAP_SEGMENT *segment,
                                                  unsigned long *size,
                                                  void *address_wanted);
// merge free neighbors up to HEAP_MAXIMUM_BLOCK_SIZE and return the result with
// *size in granules. merged neighbors leave their lists and TotalFreeSize.
// remove_from_free_list removes block too, but only on a successful merge
HEAP_FREE_ENTRY *__stdcall
RtlpCoalesceFreeBlocks(HEAP *heap, HEAP_FREE_ENTRY *block, unsigned long *size,
                       BOOLEAN remove_from_free_list);
// split the free range into blocks of at most HEAP_MAXIMUM_BLOCK_SIZE and
// update TotalFreeSize. set PreviousSize, SegmentIndex and Flags first
void __stdcall RtlpInsertFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *block,
                                   unsigned long size);
// HEAP_ENTRY_EXTRA_PRESENT is required. metadata occupies the final granule or
// ExtraStuff in a separate reservation
HEAP_ENTRY_EXTRA *__stdcall RtlpGetExtraStuffPointer(HEAP_ENTRY *block);
// grow into adjacent free space. size counts requested bytes and
// allocation_index counts granules. insufficient space or a request above
// VirtualMemoryThreshold returns FALSE without resizing
BOOLEAN __stdcall RtlpGrowBlockInPlace(HEAP *heap, unsigned long flags,
                                       HEAP_ENTRY *block, unsigned long size,
                                       unsigned long allocation_index);

#ifdef __cplusplus
}
#endif

// the free list operations below leave TotalFreeSize to the caller

// mark FB's list not empty. FB->Size must be below HEAP_MAXIMUM_FREELISTS
#define SET_FREELIST_BIT(H, FB)                                                \
    {                                                                          \
        unsigned long index;                                                   \
        unsigned long bit;                                                     \
        index = (FB)->Size >> 3;                                               \
        bit = 1 << ((FB)->Size & 7);                                           \
        (H)->u.FreeListsInUseBytes[index] |= bit;                              \
    }

// FB->Size must already equal SIZE. insertion clears the busy, extra and fill
// flags
// @hack redundant: head duplicates next after the search. next alone could
// track the insertion point
#define RtlpInsertFreeBlockDirect(H, FB, SIZE)                                 \
    {                                                                          \
        LIST_ENTRY *head;                                                      \
        LIST_ENTRY *next;                                                      \
        HEAP_FREE_ENTRY *larger;                                               \
        (FB)->Flags &= ~(HEAP_ENTRY_FILL_PATTERN | HEAP_ENTRY_EXTRA_PRESENT |  \
                         HEAP_ENTRY_BUSY);                                     \
        if ((SIZE) < HEAP_MAXIMUM_FREELISTS) {                                 \
            head = &(H)->FreeLists[(SIZE)];                                    \
            if (head->Flink == head)                                           \
                SET_FREELIST_BIT(H, FB);                                       \
        } else {                                                               \
            head = &(H)->FreeLists[0];                                         \
            next = head->Flink;                                                \
            while (head != next) {                                             \
                larger = CONTAINING_RECORD(next, HEAP_FREE_ENTRY, FreeList);   \
                if ((SIZE) <= larger->Size)                                    \
                    break;                                                     \
                next = next->Flink;                                            \
            }                                                                  \
            head = next;                                                       \
        }                                                                      \
        InsertTailList(head, &(FB)->FreeList);                                 \
    }

// remove block from its free list
__forceinline void RtlpRemoveFreeBlock(HEAP *heap, HEAP_FREE_ENTRY *block)
{
    LIST_ENTRY *next = block->FreeList.Flink;
    LIST_ENTRY *previous = block->FreeList.Blink;

    previous->Flink = next;
    next->Blink = previous;
    if (next == previous && block->Size < HEAP_MAXIMUM_FREELISTS) {
        heap->u.FreeListsInUseBytes[block->Size >> 3] ^= 1 << (block->Size & 7);
    }
    if (block->Flags & HEAP_ENTRY_FILL_PATTERN) {
        unsigned long length =
            (block->Size << HEAP_GRANULARITY_SHIFT) - sizeof(HEAP_FREE_ENTRY);
        if ((block->Flags & HEAP_ENTRY_EXTRA_PRESENT) &&
            length > sizeof(unsigned long)) {
            length -= sizeof(unsigned long);
        }
        // the comparison result goes unused
        RtlCompareMemoryUlong(block + 1, length, FREE_HEAP_FILL);
    }
}

#endif
