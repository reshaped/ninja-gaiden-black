// MFCI opens memory through CVFS (adx/cvfs.h). a filename contains an address
// and a size, each eight hex digits, separated by a dot. a wrong length or
// missing dot raises an error but the open continues. reads copy whole sectors,
// so the final sector must be readable in full
#ifndef ADX_MFCI_H
#define ADX_MFCI_H

#include "adx/cvfs.h"

#define MFCI_HANDLE_MAX 40
// a file's name, in bytes with its terminator. nothing tests that it fits
#define MFCI_FNAME_MAX 20

typedef struct MfCiHandle {
    char used;
    signed char stat; // a CVFS_STAT_, but never CVFS_STAT_ERROR
    char pad_02[2];
    int sector_size; // in bytes
    int size; // the file's bytes
    int sectors; // the file's sectors, rounded up
    int position; // the sector that the next read starts at
    // the bytes the last read wrote, counting the zeros past the file's end
    int transferred;
    int request; // the last read's sectors
    char name[MFCI_FNAME_MAX];
    int offset; // the byte of the file that the last read started at
    int bytes; // the last read's sectors, in bytes
} MfCiHandle;

#ifdef __cplusplus
extern "C" {
#endif

// return MFCI's calls, laid out as a CvFsInterface, for cvFsAddDev
void *mfCiGetInterface(void);

#ifdef __cplusplus
}
#endif

#endif
