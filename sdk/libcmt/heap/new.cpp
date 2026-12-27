// operator new returns null on allocation failure and never throws

#include "libcmt/heap/heap.h"

void *operator new(size_t size)
{
    return _nh_malloc(size, true);
}
