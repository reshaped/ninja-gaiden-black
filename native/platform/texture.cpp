#include "xgraphics/swizzle.h"

// The recovered xgraphics/swizzle.cpp uses x86 BSF for this operation.
unsigned int xg_lowest_set_bit(unsigned int value)
{
    return __builtin_ctz(value);
}
