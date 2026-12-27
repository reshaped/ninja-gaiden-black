#include <io.h>
#include "libcmt/lowio/ioinfo.h"

int _isatty(int fh)
{
    if ((unsigned int)fh >= (unsigned int)_nhandle) {
        return 0;
    }

    return _osfile(fh) & FDEV;
}
