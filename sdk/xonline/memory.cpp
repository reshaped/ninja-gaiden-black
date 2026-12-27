// XOnline uses XMemAllocDefault and a per-object heap

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <xbox.h>
#include "xapi/rtl_heap.h"
#include "xonline/client.h"
#include "xonline/section.h"

void *xo_mem_alloc(DWORD size, DWORD tag)
{
    return XMemAllocDefault(size, tag | XO_ALLOC_ATTRIBUTES);
}

void xo_mem_free(void *memory, DWORD tag)
{
    if (memory != 0) {
        XMemFreeDefault(memory,
                        tag ? tag | XO_ALLOC_ATTRIBUTES : XO_FREE_ATTRIBUTES);
    }
}

void *CXo::mem_alloc(DWORD size, DWORD tag)
{
    return xo_mem_alloc(size, tag);
}

void *CXo::mem_alloc_zero(DWORD size, DWORD tag)
{
    void *memory = xo_mem_alloc(size, tag);
    if (memory != 0) {
        memset(memory, 0, size);
    }
    return memory;
}

void CXo::mem_free(void *memory, DWORD tag)
{
    xo_mem_free(memory, tag);
}

void CXo::mem_free_untagged(void *memory)
{
    xo_mem_free(memory, 0);
}

void *CXo::heap_alloc(DWORD size, DWORD tag)
{
    return RtlAllocateHeap(heap, 0, size);
}

void *CXo::heap_alloc_zero(DWORD size, DWORD tag)
{
    return RtlAllocateHeap(heap, HEAP_ZERO_MEMORY, size);
}

void CXo::heap_free(void *memory)
{
    if (memory != 0) {
        HeapFree(heap, 0, memory);
    }
}
