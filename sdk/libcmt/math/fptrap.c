#include "libcmt/convert/fltintrn.h"

// a conversion of floating point by printf or scanf before the package starts
// is a run-time error
void _fptrap(void)
{
    _amsg_exit(_RT_FLOAT);
}
