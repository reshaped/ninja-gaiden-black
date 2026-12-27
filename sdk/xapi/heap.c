// Win32 heap functions. local allocations use the title heap

#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include "xapi/init.h"
#include "xapi/rtl_heap.h"
#include "xboxkrnl/memory.h"

// a private heap's class, which nothing tests
#define HEAP_CLASS_1 0x1000

void *__stdcall HeapCreate(unsigned long options, unsigned long initial_size,
                           unsigned long maximum_size)
{
    unsigned long flags =
        (options & (HEAP_NO_SERIALIZE | HEAP_GENERATE_EXCEPTIONS)) |
        HEAP_CLASS_1;
    BOOL growable = FALSE;
    void *heap;

    if (maximum_size < PAGE_SIZE) {
        if (maximum_size == 0) {
            growable = TRUE;
            flags |= HEAP_GROWABLE;
        } else {
            maximum_size = PAGE_SIZE;
        }
    }
    if (!growable && initial_size > maximum_size) {
        maximum_size = initial_size;
    }
    heap = RtlCreateHeap(flags, 0, maximum_size, initial_size, 0, 0);
    if (!heap) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    return heap;
}

BOOL __stdcall HeapDestroy(void *heap)
{
    if (!RtlDestroyHeap(heap)) {
        return TRUE;
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL __stdcall HeapFree(void *heap, unsigned long flags, void *block)
{
    return RtlFreeHeap(heap, flags, block);
}

void *__stdcall GetProcessHeap(void)
{
    return XapiProcessHeap;
}

void *__stdcall LocalAlloc(unsigned int flags, unsigned int size)
{
    return RtlAllocateHeap(XapiProcessHeap,
                           flags & LMEM_ZEROINIT ? HEAP_ZERO_MEMORY : 0, size);
}

void *__stdcall LocalFree(void *block)
{
    return RtlFreeHeap(XapiProcessHeap, 0, block) ? 0 : block;
}
