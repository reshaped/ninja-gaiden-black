// _msize returns the rounded allocation size

#include <malloc.h>
#include <winbase.h>
#include "libcmt/heap/heap.h"
#include "libcmt/mtdll.h"
#include "xapi/rtl_heap.h"

size_t _msize(void *block)
{
    size_t size;

    if (__active_heap == __V6_HEAP) {
        void *stub;

        // @hack redundant: stub is always 0. _lock and _unlock alone are
        // enough, with one call of RtlSizeHeap after both arms
        _lock(_HEAP_LOCK);
        __try {
            stub = 0;
        } __finally {
            _unlock(_HEAP_LOCK);
        }
        if (stub == 0) {
            size = RtlSizeHeap(GetProcessHeap(), 0, block);
        }
    } else {
        size = RtlSizeHeap(GetProcessHeap(), 0, block);
    }

    return size;
}
