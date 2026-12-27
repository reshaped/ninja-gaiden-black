// default XMemAlloc allocator, for physical memory or the title heap

#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include <xbox.h>
#include "xboxkrnl/memory.h"

// two special dwAlignment values select page alignment for physical memory.
// ALIGNMENT_LOW_PAGE also restricts the allocation to the first 16 MB
#define ALIGNMENT_DEFAULT 0
#define ALIGNMENT_LOW_PAGE 1

// the highest address below 16 MB
#define LOW_MEMORY_HIGHEST 0xffffff

// the PAGE_ protection of each XALLOC_ATTRIBUTES.dwMemoryProtect
unsigned long XapiMemoryProtect[4] = {
#include "xapi/xmem/XapiMemoryProtect.inc"
};

void *__stdcall XMemAllocDefault(unsigned long size, unsigned long attributes)
{
    XALLOC_ATTRIBUTES *fields = (XALLOC_ATTRIBUTES *)&attributes;
    void *block;

    if (fields->dwMemoryType) {
        if (fields->dwAlignment == ALIGNMENT_DEFAULT) {
            fields->dwAlignment = PAGE_SHIFT;
        }
        if (fields->dwAlignment == ALIGNMENT_LOW_PAGE) {
            block =
                XPhysicalAllocEx(size, 0, LOW_MEMORY_HIGHEST, PAGE_SIZE,
                                 XapiMemoryProtect[fields->dwMemoryProtect]);
        } else {
            block = XPhysicalAlloc(size, MAXULONG_PTR, 1 << fields->dwAlignment,
                                   XapiMemoryProtect[fields->dwMemoryProtect]);
        }
        if (block && fields->dwZeroInitialize) {
            memset(block, 0, size);
        }
    } else {
        block = LocalAlloc(fields->dwZeroInitialize ? LMEM_ZEROINIT : 0, size);
    }
    return block;
}

void __stdcall XMemFreeDefault(void *address, unsigned long attributes)
{
    XALLOC_ATTRIBUTES *fields = (XALLOC_ATTRIBUTES *)&attributes;

    if (fields->dwMemoryType) {
        XPhysicalFree(address);
    } else {
        LocalFree(address);
    }
}
