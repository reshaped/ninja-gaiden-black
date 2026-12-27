// run the C runtime and title initializers before main

#include "libcmt/internal.h"
#include "xapi/init.h"

static __inline void _initterm(_PVFV *begin, _PVFV *end)
{
    while (begin < end) {
        if (*begin != 0 && *begin != (_PVFV)-1) {
            // @bug logic: the entries of __xri_a and of __xi_a return an error
            // that this drops. when __onexitinit can't allocate atexit's
            // table, the first atexit asks for the size of a null block, whose
            // header RtlSizeHeap reads at 0xfffffff0
            (**begin)();
        }
        ++begin;
    }
}

void __stdcall _cinit(void)
{
    if (_FPinit) {
        // @bug mismatched-call: _fpmath expects a precision flag. this call
        // supplies no argument, so _fpmath reads _cinit's return address as the
        // flag. its nonzero value always selects the default precision
        (*(_PVFV)_FPinit)();
    }
    _initterm(__xi_a, __xi_z);
    _initterm(__xc_a, __xc_z);
}

void __stdcall _rtinit(void)
{
    _initterm(__xri_a, __xri_z);
}
