// DirectSound tracks bytes in kernel pool and contiguous allocations
// separately. most callers use dsound_alloc
#ifndef DSOUND_MEMORY_H
#define DSOUND_MEMORY_H
#include <windef.h>
#include <xboxkrnl.h>

// the pool tags of the library's objects and of the data they hold, "DSob" and
// "DSda" in memory
#define DSOUND_TAG_OBJECT 'boSD'
#define DSOUND_TAG_DATA 'adSD'

// the type of operator new's size, which is as wide as an address
#ifdef NGB_ARM64
#define DSOUND_OBJECT_SIZE unsigned long
#else
#define DSOUND_OBJECT_SIZE unsigned int
#endif

// each allocation returns null when there is no room, and clears its memory
// when zero is set. the free declared after it takes the memory back, and
// doesn't check for null
// allocate size bytes of the kernel's pool, under tag
void *dsound_pool_alloc(ULONG tag, ULONG size, BOOL zero);
void dsound_pool_free(void *memory);
// allocate size bytes of physically contiguous memory at a multiple of
// alignment, whose pages have the PAGE_ bits of protect
void *dsound_contiguous_alloc(ULONG size, ULONG alignment, ULONG protect,
                              BOOL zero);
void dsound_contiguous_free(void *memory);
// allocate size bytes from the slop heap. if the heap is full, use the pool
// with the supplied tag
void *dsound_alloc(ULONG tag, ULONG size, BOOL zero);
void dsound_free(void *memory);

// return the physical address of *ppvBuffer, and step *ppvBuffer to its next
// page, or to the buffer's end. *pdwSize, the bytes left in the buffer, drops
// by the step. *pdwLength, unless pdwLength is null, takes the step in bytes
ULONG dsound_next_physical_page(void **ppvBuffer, DWORD *pdwSize,
                                DWORD *pdwLength);

// a global MemoryCountLink sets *ppulCounter to pulCount as the program starts.
// the library keeps its counts of bytes through such pointers
struct MemoryCountLink {
    MemoryCountLink(ULONG **ppulCounter, ULONG *pulCount)
    {
        *ppulCounter = pulCount;
    }
};

#endif
