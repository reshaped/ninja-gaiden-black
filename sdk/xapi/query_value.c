// console settings indexed by XC_ constants

#include <xbox.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/rtl.h"

unsigned long __stdcall XQueryValue(unsigned long index, unsigned long *type,
                                    void *value, unsigned long length,
                                    unsigned long *result_length)
{
    return RtlNtStatusToDosError(
        ExQueryNonVolatileSetting(index, type, value, length, result_length));
}
