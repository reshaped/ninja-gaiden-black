// memory unit block size checks

#include <xboxkrnl.h>
#include "xpp/mu/mu.h"
#include "xpp/section.h"

int mu_is_power_of_two(ULONG value)
{
    return value > 1 && !(value & (value - 1));
}

UCHAR mu_lowest_bit_index(ULONG value)
{
    UCHAR shift;
    ULONG bit;
    for (shift = 0, bit = 1; shift < 32; shift++, bit <<= 1) {
        if (value & bit) {
            break;
        }
    }
    return shift;
}
