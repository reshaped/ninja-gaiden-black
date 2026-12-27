#include <malloc.h>
#include <winbase.h>
#include "libcmt/heap/heap.h"
#include "libcmt/mtdll.h"
#include "xapi/rtl_heap.h"

void *realloc(void *block, size_t size)
{
    if (block == 0) {
        return malloc(size);
    }

    if (size == 0) {
        free(block);
        return 0;
    }

    if (__active_heap == __V6_HEAP) {
        for (;;) {
            void *resized = 0;

            if (size <= _HEAP_MAXREQ) {
                void *stub;

                // @hack redundant: stub is always 0, so _lock and _unlock alone
                // are enough
                _lock(_HEAP_LOCK);
                __try {
                    stub = 0;
                } __finally {
                    _unlock(_HEAP_LOCK);
                }

                if (stub == 0) {
                    // @hack redundant: realloc already returned for size 0
                    if (size == 0) {
                        size = 1;
                    }
                    size = PARA_ROUND_UP(size);
                    resized =
                        RtlReAllocateHeap(GetProcessHeap(), 0, block, size);
                }
            }

            if (resized || _newmode == 0) {
                return resized;
            }
            if (!_callnewh(size)) {
                return 0;
            }
        }
    } else {
        for (;;) {
            void *resized = 0;

            if (size <= _HEAP_MAXREQ) {
                // @hack redundant: realloc already returned for size 0
                if (size == 0) {
                    size = 1;
                }
                resized = RtlReAllocateHeap(GetProcessHeap(), 0, block, size);
            }

            if (resized || _newmode == 0) {
                return resized;
            }
            if (!_callnewh(size)) {
                return 0;
            }
        }
    }
}
