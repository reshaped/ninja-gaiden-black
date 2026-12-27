#include <float.h>
#include "libcmt/math/trans.h"

void _setdefaultprecision(void)
{
    _controlfp(_PC_53, _MCW_PC);
}
