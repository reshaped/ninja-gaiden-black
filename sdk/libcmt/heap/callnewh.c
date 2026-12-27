#include "libcmt/heap/heap.h"

// a new handler, which <new.h> declares for C++ alone. it takes the size of the
// failed request, and returns nonzero to have it tried again
typedef int(__cdecl *_PNH)(size_t);

// the new handler, or null. nothing sets it
_PNH _pnhHeap = 0;

int _callnewh(size_t size)
{
    if (_pnhHeap == 0 || _pnhHeap(size) == 0) {
        return 0;
    }

    return 1;
}
