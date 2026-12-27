// in-memory file handles and CVFS callbacks

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "adx/adx_crs.h"
#include "adx/cvfs.h"
#include "adx/mfci.h"
#include "adx/svm.h"
#include "adx/mfci/text.inc"

// the calls in mfci_functions
void mfCiEntryErrFunc(CvFsErrorFunc func, void *obj);
int mfCiGetFileSize(char *fname);
MfCiHandle *mfCiOpen(char *fname, void *dir, int rw);
int mfCiSeek(MfCiHandle *handle, int sct, int origin);
int mfCiTell(MfCiHandle *handle);
int mfCiReqRd(MfCiHandle *handle, int nsct, void *buf);
void mfCiStopTr(MfCiHandle *handle);
int mfCiGetStat(MfCiHandle *handle);
int mfCiGetSctLen(MfCiHandle *handle);
void mfCiSetSctLen(MfCiHandle *handle, int len);
int mfCiGetNumTr(MfCiHandle *handle);
int mfCiOptFn1(void *obj, int opt);
void mfCiClose(MfCiHandle *handle);

const char *const volatile mfci_build = MFCI_BUILD_TEXT;

// laid out as a CvFsInterface. MFCI reads at once and needs no server, so
// ADXCRS_Lock, which does nothing, stands in for one
void *mfci_functions[sizeof(CvFsInterface) / sizeof(void *)] = {
    ADXCRS_Lock,
    mfCiEntryErrFunc,
    mfCiGetFileSize,
    0,
    mfCiOpen,
    mfCiClose,
    mfCiSeek,
    mfCiTell,
    mfCiReqRd,
    0,
    mfCiStopTr,
    mfCiGetStat,
    mfCiGetSctLen,
    mfCiSetSctLen,
    mfCiGetNumTr,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    mfCiOptFn1,
    0,
};

CvFsErrorFunc mfci_error_func = 0;

void *mfci_error_object = 0;

char mfci_error_text[320];

MfCiHandle mfci_handles[MFCI_HANDLE_MAX];

static void mfci_error(void *handle, const char *msg)
{
    if (mfci_error_func != 0) {
        mfci_error_func(mfci_error_object, msg, handle);
    }
}

void *mfCiGetInterface(void)
{
    // @hack redundant: a read of mfci_build, which nothing uses, and the
    // volatile that keeps it
    mfci_build;
    return mfci_functions;
}

// a file's name: its address, a dot, and its size
#define NAME_DIGITS 8 // of the address or the size, in hexadecimal
#define NAME_LEN (NAME_DIGITS + 1 + NAME_DIGITS)

// return the address that name gives. *size takes the size, unless size is
// null
char *mfci_get_adr_size(char *name, int *size)
{
    char *p;
    char *address;
    if (strlen(name) != NAME_LEN) {
        sprintf(mfci_error_text, NAME_LENGTH_TEXT, name);
        mfci_error(0, mfci_error_text);
    }
    if (name[NAME_DIGITS] != '.') {
        sprintf(mfci_error_text, NAME_FORMAT_TEXT, name);
        mfci_error(0, mfci_error_text);
    }
    p = name;
    address = (char *)strtoul(p, &p, 16);
    if (*p != '\0') {
        p++;
    }
    if (size != 0) {
        *size = strtoul(p, &p, 16);
    }
    return address;
}

void mfCiEntryErrFunc(CvFsErrorFunc func, void *obj)
{
    mfci_error_func = func;
    mfci_error_object = obj;
}

int mfCiGetFileSize(char *fname)
{
    int size;
    mfci_get_adr_size(fname, &size);
    return size;
}

MfCiHandle *mfci_find_free_handle(void)
{
    MfCiHandle *handle = 0;
    int i;
    for (i = 0; i < MFCI_HANDLE_MAX; i++) {
        if (mfci_handles[i].used == 0) {
            handle = &mfci_handles[i];
            break;
        }
    }
    return handle;
}

void mfci_init_handle(MfCiHandle *handle)
{
    int size;
    handle->sector_size = CVFS_DEFAULT_SCT_LEN;
    mfci_get_adr_size(handle->name, &size);
    handle->size = size;
    handle->sectors = (handle->sector_size + size - 1) / handle->sector_size;
    handle->used = 1;
    handle->position = 0;
    handle->request = 0;
    handle->transferred = 0;
    handle->stat = CVFS_STAT_STOP;
}

MfCiHandle *mfCiOpen(char *fname, void *dir, int rw)
{
    MfCiHandle *handle;
    if (fname == 0) {
        mfci_error(0, OPEN_NULL_FNAME_TEXT);
        return 0;
    }
    if (rw != CVFS_OPEN_READ) {
        mfci_error(0, OPEN_RW_TEXT);
        return 0;
    }
    handle = mfci_find_free_handle();
    if (handle == 0) {
        mfci_error(0, OPEN_NO_HANDLE_TEXT);
        return 0;
    }
    // @bug memory: a name of MFCI_FNAME_MAX characters or more runs past name,
    // and in the end into the next handle
    strcpy(handle->name, fname);
    mfci_init_handle(handle);
    return handle;
}

int mfCiSeek(MfCiHandle *handle, int sct, int origin)
{
    if (handle == 0) {
        mfci_error(handle, SEEK_NULL_HANDLE_TEXT);
        return 0;
    }
    SVM_Lock();
    if (origin == CVFS_SEEK_SET) {
        handle->position = sct;
    } else if (origin == CVFS_SEEK_END) {
        handle->position = handle->sectors + sct;
    } else if (origin == CVFS_SEEK_CUR) {
        handle->position += sct;
    }
    handle->position = min(handle->position, handle->sectors);
    handle->position = max(handle->position, 0);
    SVM_Unlock();
    return handle->position;
}

int mfCiTell(MfCiHandle *handle)
{
    if (handle == 0) {
        mfci_error(0, TELL_NULL_HANDLE_TEXT);
        return 0;
    }
    return handle->position;
}

// the whole read is made here, with zeros for what lies past the file's end
int mfCiReqRd(MfCiHandle *handle, int nsct, void *buf)
{
    char *address;
    int size;
    int file_bytes;
    int count;
    int bytes;
    int offset;
    if (handle == 0) {
        mfci_error(handle, REQ_RD_NULL_HANDLE_TEXT);
        return 0;
    }
    if (nsct < 0) {
        mfci_error(handle, REQ_RD_NEGATIVE_NSCT_TEXT);
        return 0;
    }
    if (buf == 0) {
        mfci_error(handle, REQ_RD_NULL_BUF_TEXT);
        return 0;
    }
    if (nsct == 0) {
        handle->stat = CVFS_STAT_READEND;
        return 0;
    }
    if (handle->stat == CVFS_STAT_READING) {
        return 0;
    }
    SVM_Lock();
    handle->transferred = 0;
    count = min(nsct, handle->sectors - handle->position);
    handle->request = count;
    offset = handle->sector_size * handle->position;
    bytes = handle->sector_size * count;
    if (bytes == 0) {
        handle->stat = CVFS_STAT_READEND;
        SVM_Unlock();
        return 0;
    }
    handle->bytes = bytes;
    handle->offset = offset;
    handle->stat = CVFS_STAT_READING;
    address = mfci_get_adr_size(handle->name, &size);
    file_bytes = handle->bytes;
    if (file_bytes > size - handle->offset) {
        file_bytes = size - handle->offset;
    }
    SVM_Unlock();
    // @bug memory: memcpy reads past EOF when the last sector is partial.
    // memset zeroes those extra bytes after the read
    memcpy(buf, address + handle->offset, handle->bytes);
    memset((char *)buf + file_bytes, 0, handle->bytes - file_bytes);
    SVM_Lock();
    handle->transferred = handle->sector_size * handle->request;
    handle->position += handle->request;
    handle->stat = CVFS_STAT_READEND;
    SVM_Unlock();
    return handle->request;
}

void mfCiStopTr(MfCiHandle *handle)
{
    if (handle == 0) {
        mfci_error(handle, NULL_HANDLE_TEXT);
        return;
    }
    SVM_Lock();
    handle->stat = CVFS_STAT_STOP;
    SVM_Unlock();
}

int mfCiGetStat(MfCiHandle *handle)
{
    if (handle == 0) {
        mfci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    return handle->stat;
}

int mfCiGetSctLen(MfCiHandle *handle)
{
    if (handle == 0) {
        mfci_error(0, GET_SCT_LEN_NULL_TEXT);
        return 0;
    }
    return handle->sector_size;
}

// align the position down to a new sector boundary. transferred stays in bytes
// but uses the new sector size regardless of the previous read
void mfCiSetSctLen(MfCiHandle *handle, int len)
{
    int offset;
    if (handle == 0) {
        mfci_error(handle, SET_SCT_LEN_NULL_TEXT);
        return;
    }
    offset = handle->sector_size * handle->position;
    handle->sector_size = len;
    handle->sectors = (handle->size + len - 1) / len;
    handle->position = offset / len;
    handle->transferred = handle->request * len;
}

int mfCiGetNumTr(MfCiHandle *handle)
{
    if (handle == 0) {
        mfci_error(0, NULL_HANDLE_TEXT);
        return 0;
    }
    return handle->transferred;
}

// obj is a handle, or for the options 203 and 205 a file's name. CVFS itself
// asks only for CVFS_OPT_FULL_NAME, which gets 0
int mfCiOptFn1(void *obj, int opt)
{
    int result = 0;
    if (obj == 0) {
        return 0;
    }
    switch (opt) {
    case CVFS_OPT_NUM_TR_HIGH:
        return 0;
    case CVFS_OPT_NUM_TR:
        result = mfCiGetNumTr(obj);
        break;
    case 202:
    case 204:
        return 0;
    case 203:
        result = mfCiGetFileSize(obj);
        break;
    case 205:
        result = mfCiGetFileSize(obj);
        break;
    case 299:
        return 0;
    }
    return result;
}

void mfCiClose(MfCiHandle *handle)
{
    if (handle == 0) {
        return;
    }
    SVM_Lock();
    handle->stat = CVFS_STAT_STOP;
    SVM_Unlock();
    if (handle->used == 1) {
        // @hack redundant: the store to used, which the memset clears
        handle->used = 0;
        memset(handle, 0, sizeof(*handle));
    }
}
