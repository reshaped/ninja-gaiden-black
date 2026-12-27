#include <stdlib.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

ioinfo __badioinfo = {
#include "libcmt/lowio/ioinit/__badioinfo.inc"
};

int _nhandle;

ioinfo *__pioinfo[IOINFO_ARRAYS];

#define STANDARD_HANDLES 3

int _ioinit(void)
{
    ioinfo *entry;
    int fh;

    entry = malloc(IOINFO_ARRAY_ELTS * sizeof(ioinfo));
    if (entry == NULL) {
        return -1;
    }

    __pioinfo[0] = entry;
    _nhandle = IOINFO_ARRAY_ELTS;

    for (; entry < __pioinfo[0] + IOINFO_ARRAY_ELTS; entry++) {
        entry->osfile = 0;
        entry->osfhnd = -1;
        entry->pipech = LF;
        entry->lockinitflag = 0;
    }

    for (fh = 0; fh < STANDARD_HANDLES; fh++) {
        entry = __pioinfo[0] + fh;
        entry->osfile = FOPEN | FTEXT;
        entry->osfile |= FDEV;
    }

    return 0;
}
