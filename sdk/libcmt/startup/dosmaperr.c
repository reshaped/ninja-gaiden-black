#include <errno.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

struct ErrorEntry {
    unsigned long code; // a GetLastError code
    int mapped_errno;
};

struct ErrorEntry errtable[45] = {
#include "libcmt/startup/dosmaperr/errtable.inc"
};

int *_errno(void)
{
    return &_getptd()->errno_value;
}

unsigned long *__doserrno(void)
{
    return &_getptd()->doserrno_value;
}

// two runs of codes, most of them not in errtable: the first maps to EACCES,
// and the second to ENOEXEC
#define EACCES_FIRST ERROR_WRITE_PROTECT
#define EACCES_LAST ERROR_SHARING_BUFFER_EXCEEDED
#define ENOEXEC_FIRST ERROR_INVALID_STARTING_CODESEG
#define ENOEXEC_LAST ERROR_INFLOOP_IN_RELOC_CHAIN

void _dosmaperr(unsigned long oserrno)
{
    int i;

    _doserrno = oserrno;

    for (i = 0; i < sizeof(errtable) / sizeof(errtable[0]); ++i) {
        if (oserrno == errtable[i].code) {
            errno = errtable[i].mapped_errno;
            return;
        }
    }

    if (oserrno >= EACCES_FIRST && oserrno <= EACCES_LAST) {
        errno = EACCES;
    } else if (oserrno >= ENOEXEC_FIRST && oserrno <= ENOEXEC_LAST) {
        errno = ENOEXEC;
    } else {
        errno = EINVAL;
    }
}
