#include <stdlib.h>
#include "libcmt/internal.h"

// how _amsg_exit ends the program. nothing changes it
_PVFI _aexit_rtn = _exit;

// the exit code of a run-time error, which _exit ignores
#define RUNTIME_ERROR_EXIT_CODE 255

void _amsg_exit(int rterrnum)
{
    _FF_MSGBANNER();
    _NMSG_WRITE(rterrnum);
    _aexit_rtn(RUNTIME_ERROR_EXIT_CODE);
}
