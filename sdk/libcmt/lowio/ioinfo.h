// CRT descriptor table for <io.h>. only the three standard descriptors are
// open, each as a device with no system handle
#ifndef LIBCMT_LOWIO_IOINFO_H
#define LIBCMT_LOWIO_IOINFO_H
#include "xboxkrnl/rtl.h"

// ioinfo.osfile
#define FOPEN 0x01
// a read in text mode met a CTRL-Z. reads give nothing more until a seek. a
// device never has it
#define FEOFLAG 0x02
// the last read in text mode began with an LF. nothing reads the bit
#define FCRLF 0x04
#define FPIPE 0x08 // nothing sets it
#define FAPPEND 0x20 // each write goes to the file's end. nothing sets it
#define FDEV 0x40
#define FTEXT 0x80 // a read turns CR-LF into LF, and a write LF into CR-LF

#define CR '\r'
#define LF '\n'
#define CTRLZ 0x1a // the end of a file in text mode

// the table is blocks of IOINFO_ARRAY_ELTS entries
#define IOINFO_L2E 5
#define IOINFO_ARRAY_ELTS (1 << IOINFO_L2E)
#define IOINFO_ARRAYS 64

typedef struct ioinfo {
    long osfhnd; // the system's handle, or -1 for none
    char osfile; // FOPEN and the other flags
    // the byte that followed a CR, read ahead by a read in text mode from a
    // pipe or a device. the next read gives it first. LF means none
    char pipech;
    int lockinitflag; // nonzero once lock is made
    RTL_CRITICAL_SECTION lock;
} ioinfo;

#ifdef __cplusplus
extern "C" {
#endif

// the blocks. _ioinit allocates the first, and the rest stay null
extern ioinfo *__pioinfo[IOINFO_ARRAYS];
extern int _nhandle; // the entries allocated
// the entry for handle -1, the _file of a stream with no handle. the entry is
// in text mode and has no system handle
extern ioinfo __badioinfo;

// the entry of a handle from 0 to below _nhandle
#define _pioinfo(i)                                                            \
    (__pioinfo[(i) >> IOINFO_L2E] + ((i) & (IOINFO_ARRAY_ELTS - 1)))
// the same, or __badioinfo for -1
#define _pioinfo_safe(i) ((i) != -1 ? _pioinfo(i) : &__badioinfo)
#define _osfhnd(i) (_pioinfo(i)->osfhnd)
#define _osfile(i) (_pioinfo(i)->osfile)
#define _pipech(i) (_pioinfo(i)->pipech)

// take the system handle out of fh's entry, without closing it, and return 0.
// the entry keeps its flags. where fh isn't open or has no system handle, it
// returns -1 with errno EBADF and _doserrno 0
int __cdecl _free_osfhnd(int fh);
// take fh's lock, making it on its first use, and return 1. where the lock
// can't be made, it returns 0 and holds nothing. fh must be from 0 to below
// _nhandle
int __cdecl _lock_fhandle(int fh);
void __cdecl _unlock_fhandle(int fh);

// move fh's position to offset bytes from origin, one of <stdio.h>'s SEEK_
// values, and return it in bytes from the file's start. a success clears
// FEOFLAG. a failure returns -1 with errno set, to EBADF where fh has no system
// handle. the caller holds fh's lock. a position of 2 GB or more comes back
// from _lseek_lk below 0
long __cdecl _lseek_lk(int fh, long offset, int origin);
__int64 __cdecl _lseeki64_lk(int fh, __int64 offset, int origin);

#ifdef __cplusplus
}
#endif

#endif
