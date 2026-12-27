// CRefCount provides shared reference counting for DirectSound objects
#ifndef DSOUND_REF_COUNT_H
#define DSOUND_REF_COUNT_H
#include <xboxkrnl.h>

#include "dsound/memory.h"

// an object that is deleted as its last reference goes. new gives its maker the
// first reference
class CRefCount
{
  public:
    ULONG m_ulRefCount;

    CRefCount(ULONG ulRefCount = 1)
    {
        m_ulRefCount = ulRefCount;
    }
    virtual ~CRefCount()
    {
    }
    // both return the count they leave. at 0 the object is gone
    virtual ULONG __stdcall AddRef();
    virtual ULONG __stdcall Release();
    // delete the object, whatever its count
    virtual void __stdcall FinalRelease();

    // new returns zeroed memory or null on allocation failure. members without
    // initializers start at zero
    static void *__cdecl operator new(DSOUND_OBJECT_SIZE size);
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }
};

// add a reference to object, which may be null, and return object
CRefCount *dsound_add_ref(CRefCount *object);

// release p and make it null. p may be null already
#define RELEASE(p)                                                             \
    do {                                                                       \
        if (p) {                                                               \
            (p)->Release();                                                    \
            (p) = 0;                                                           \
        }                                                                      \
    } while (0)

#endif
