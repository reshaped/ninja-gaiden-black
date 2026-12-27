// CRT allocations use the title heap returned by GetProcessHeap. see <malloc.h>
// for public entry points
#ifndef LIBCMT_HEAP_HEAP_H
#define LIBCMT_HEAP_HEAP_H
#include <stddef.h>

#define BYTES_PER_PARA 16
// size rounded up to a whole number of paragraphs
#define PARA_ROUND_UP(size)                                                    \
    (((size) + BYTES_PER_PARA - 1) & ~(BYTES_PER_PARA - 1))

// the values of __active_heap that the calls test for
#define __SYSTEM_HEAP 1 // no call rounds a size up
// malloc, calloc and realloc round a size up. free, realloc and _msize take
// _HEAP_LOCK, and drop it before they call the title's heap, so it guards
// nothing
#define __V6_HEAP 3

#ifdef __cplusplus
extern "C" {
#endif

// nothing writes it, so it stays 0, which is neither value above. only malloc
// then rounds a size up, and no call takes _HEAP_LOCK
extern int __active_heap;
// nonzero to have malloc, calloc and realloc call _callnewh when a request
// fails. nothing writes it, so it stays 0
extern int _newmode;

// allocate size bytes, or 1 for a size of 0. it returns null where it can't,
// and at once for a size above _HEAP_MAXREQ. where call_new_handler is
// nonzero, it first tries again for as long as _callnewh returns 1
void *__cdecl _nh_malloc(size_t size, int call_new_handler);
// call the new handler for a failed request of size bytes. it returns 1 to
// have the caller try again, else 0. nothing installs a handler, so it returns
// 0
int __cdecl _callnewh(size_t size);

#ifdef __cplusplus
}
#endif

#endif
