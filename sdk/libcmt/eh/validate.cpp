// C++ runtime pointer checks using the Win32 functions in <winbase.h>

#include <winbase.h>
#include <windef.h>
#include "libcmt/eh/trnsctrl.h"

int _ValidateRead(const void *data, unsigned int size)
{
    int valid = 1;

    if (IsBadReadPtr(data, size)) {
        valid = 0;
    }
    return valid;
}

int _ValidateWrite(void *data, unsigned int size)
{
    int valid = 1;

    if (IsBadWritePtr(data, size)) {
        valid = 0;
    }
    return valid;
}

int _ValidateExecute(FARPROC function)
{
    int valid = 1;

    if (IsBadCodePtr(function)) {
        valid = 0;
    }
    return valid;
}
