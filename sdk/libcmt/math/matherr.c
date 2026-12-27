#include <math.h>
#include "libcmt/math/trans.h"
#include "libcmt/math/matherr/values.inc"

int _matherr_flag = MATHERR_FLAG_INITIAL;

// leave every error to _set_errno
int _matherr(struct _exception *exc)
{
    return 0;
}
