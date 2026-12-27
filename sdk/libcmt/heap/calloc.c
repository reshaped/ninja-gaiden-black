#include <malloc.h>
#include <winbase.h>
#include "libcmt/heap/heap.h"
#include "xapi/rtl_heap.h"

void *calloc(size_t num, size_t size)
{
    // @bug arithmetic: a product past 32 bits wraps, and the block is then too
    // short for num elements
    size_t total = num * size;

    if (total == 0) {
        total = 1;
    }

    for (;;) {
        void *block = 0;

        if (total <= _HEAP_MAXREQ) {
            if (__active_heap == __V6_HEAP) {
                total = PARA_ROUND_UP(total);
            }

            block = RtlAllocateHeap(GetProcessHeap(), HEAP_ZERO_MEMORY, total);
        }

        if (block || _newmode == 0) {
            return block;
        }

        if (!_callnewh(total)) {
            return 0;
        }
    }
}
