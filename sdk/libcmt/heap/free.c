#include <malloc.h>
#include <winbase.h>
#include "libcmt/heap/heap.h"
#include "libcmt/mtdll.h"

void free(void *block)
{
    if (block == 0) {
        return;
    }

    if (__active_heap == __V6_HEAP) {
        void *stub;

        // @hack redundant: stub stays 0, so the test after the unlock
        // never succeeds
        _lock(_HEAP_LOCK);
        __try {
            stub = 0;
        } __finally {
            _unlock(_HEAP_LOCK);
        }
        if (stub != 0) {
            return;
        }
    }

    HeapFree(GetProcessHeap(), 0, block);
}
