#include <malloc.h>
#include <winbase.h>
#include "libcmt/heap/heap.h"
#include "xapi/rtl_heap.h"

int __active_heap;

void *_heap_alloc(size_t size)
{
    if (size == 0) {
        size = 1;
    }
    if (__active_heap != __SYSTEM_HEAP) {
        size = PARA_ROUND_UP(size);
    }
    return RtlAllocateHeap(GetProcessHeap(), 0, size);
}

void *_nh_malloc(size_t size, int call_new_handler)
{
    if (size > _HEAP_MAXREQ) {
        return 0;
    }

    do {
        void *block = _heap_alloc(size);

        if (block || call_new_handler == 0) {
            return block;
        }
    } while (_callnewh(size));

    return 0;
}

void *malloc(size_t size)
{
    return _nh_malloc(size, _newmode);
}
