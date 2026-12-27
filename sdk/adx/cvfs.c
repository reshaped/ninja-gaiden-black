// CVFS file handles and device selection by filename

#include <stdio.h>
#include <string.h>
#include "adx/cvfs.h"
#include "adx/cvfs/text.inc"

const char *const volatile cvfs_build = CVFS_BUILD_TEXT;

char cvfs_default_device[CVFS_DEVNAME_MAX] = {0};

CvFsFile cvfs_files[CVFS_FILE_MAX] = {0};

// cvfs_prefix_device's copy of a path, while it writes over the path
char cvfs_path_copy[CVFS_FNAME_MAX] = {0};

CvFsDevice cvfs_devices[CVFS_DEVICE_MAX] = {0};

CvFsErrorFunc cvfs_error_func = 0;

void *cvfs_error_object = 0;

int cvfs_init_cnt = 0; // never incremented

// the error function of every device
static void cvFsCallUsrErrFn(void *obj, const char *msg, void *handle)
{
    if (cvfs_error_func != 0) {
        cvfs_error_func(cvfs_error_object, msg, handle);
    }
}

void cvFsError(const char *msg)
{
    if (cvfs_error_func != 0) {
        cvfs_error_func(cvfs_error_object, msg, 0);
    }
}

void cvFsFinish(void)
{
    int i;
    if (--cvfs_init_cnt != 0) {
        return;
    }
    for (i = 0; i < CVFS_FILE_MAX; i++) {
        if (cvfs_files[i].vtbl != 0) {
            cvfs_files[i].vtbl->Close(cvfs_files[i].handle);
        }
        cvfs_files[i].vtbl = 0;
        cvfs_files[i].handle = 0;
    }
    for (i = 0; i < CVFS_DEVICE_MAX; i++) {
        cvfs_devices[i].name[0] = '\0';
    }
    memset(cvfs_default_device, 0, sizeof(cvfs_default_device));
    // @hack redundant: the first byte cleared again after the memset
    cvfs_default_device[0] = '\0';
}

// the calls of the first device whose name starts with name, or null
CvFsInterface *cvfs_get_device(const char *name)
{
    unsigned int length = strlen(name);
    unsigned int i;
    for (i = 0; i < CVFS_DEVICE_MAX; i++) {
        if (strncmp(name, cvfs_devices[i].name, length) == 0) {
            return cvfs_devices[i].vtbl;
        }
    }
    return 0;
}

static void cvfs_to_upper(char *name)
{
    // @hack redundant: a pass over the terminator, which is never a letter
    unsigned int length = strlen(name) + 1;
    unsigned int i;
    for (i = 0; i < length; i++) {
        if (name[i] >= 'a' && name[i] <= 'z') {
            name[i] -= 'a' - 'A';
        }
    }
}

// the first free file, or null
static CvFsFile *cvfs_find_free_file(void)
{
    int i;
    for (i = 0; i < CVFS_FILE_MAX; i++) {
        if (cvfs_files[i].handle == 0) {
            break;
        }
    }
    if (i == CVFS_FILE_MAX) {
        return 0;
    }
    return &cvfs_files[i];
}

#define DRIVE_PART_LEN 2 // a drive's letter and its colon

// split name into its device, in capitals, and its path. a name with no device,
// or with a drive in its place, is all path and leaves devname empty
void cvfs_split_name(char *devname, char *path, const char *name)
{
    int i;
    int j;
    if (name == 0) {
        return;
    }
    // @bug memory: a copy that reaches CVFS_FNAME_MAX characters writes its
    // terminator a byte past devname or path
    for (i = 0; i < CVFS_FNAME_MAX; i++) {
        if (name[i] == ':' || name[i] == '\0') {
            break;
        }
        devname[i] = name[i];
    }
    if (name[i] == '\0') {
        devname[i] = '\0';
        memcpy(path, devname, strlen(devname) + 1);
        devname[0] = '\0';
        return;
    }
    devname[i] = '\0';
    i++;
    if (i == DRIVE_PART_LEN) {
        i = 0;
        devname[0] = '\0';
    }
    for (j = i; j < CVFS_FNAME_MAX; j++) {
        if (name[j] == '\0') {
            break;
        }
        path[j - i] = name[j];
    }
    path[j - i] = '\0';
    cvfs_to_upper(devname);
}

static void cvfs_copy_default_device(char *devname)
{
    // @hack spelling: take length before the empty-string test instead of
    // calling strlen in the later memcpy
    unsigned int length = strlen(cvfs_default_device);
    if (cvfs_default_device[0] == '\0') {
        devname[0] = '\0';
        return;
    }
    memcpy(devname, cvfs_default_device, length + 1);
}

static void cvfs_free_file(CvFsFile *file)
{
    file->handle = 0;
    file->vtbl = 0;
}

void cvFsClose(CvFsFile *file)
{
    if (file == 0) {
        cvFsError(CLOSE_NULL_FILE_TEXT);
        return;
    }
    if (file->vtbl->Close != 0) {
        file->vtbl->Close(file->handle);
        cvfs_free_file(file);
    } else {
        cvFsError(CLOSE_NO_CALL_TEXT);
    }
}

int cvFsTell(CvFsFile *file)
{
    int result;
    if (file == 0) {
        cvFsError(TELL_NULL_FILE_TEXT);
        return 0;
    }
    if (file->vtbl->Tell != 0) {
        result = file->vtbl->Tell(file->handle);
    } else {
        result = 0;
        cvFsError(TELL_NO_CALL_TEXT);
    }
    return result;
}

int cvFsSeek(CvFsFile *file, int sct, int origin)
{
    int result;
    if (file == 0) {
        cvFsError(SEEK_NULL_FILE_TEXT);
        return 0;
    }
    if (file->vtbl->Seek != 0) {
        result = file->vtbl->Seek(file->handle, sct, origin);
    } else {
        result = 0;
        cvFsError(SEEK_NO_CALL_TEXT);
    }
    return result;
}

int cvFsReqRd(CvFsFile *file, int nsct, void *buf)
{
    int result;
    if (file == 0) {
        cvFsError(REQ_RD_NULL_FILE_TEXT);
        return 0;
    }
    if (file->vtbl->ReqRd != 0) {
        result = file->vtbl->ReqRd(file->handle, nsct, buf);
    } else {
        result = 0;
        cvFsError(REQ_RD_NO_CALL_TEXT);
    }
    return result;
}

void cvFsExecServer(void)
{
    int i;
    for (i = 0; i < CVFS_DEVICE_MAX; i++) {
        if (cvfs_devices[i].vtbl != 0 &&
            cvfs_devices[i].vtbl->ExecServer != 0) {
            cvfs_devices[i].vtbl->ExecServer();
        }
    }
}

int cvFsGetStat(CvFsFile *file)
{
    int result = CVFS_STAT_ERROR;
    if (file == 0) {
        cvFsError(GET_STAT_NULL_FILE_TEXT);
        return CVFS_STAT_ERROR;
    }
    if (file->vtbl->GetStat != 0) {
        result = file->vtbl->GetStat(file->handle);
    } else {
        cvFsError(GET_STAT_NO_CALL_TEXT);
    }
    return result;
}

void cvFsEntryErrFunc(CvFsErrorFunc func, void *obj)
{
    if (func == 0) {
        cvfs_error_func = 0;
        cvfs_error_object = 0;
    } else {
        cvfs_error_func = func;
        cvfs_error_object = obj;
    }
}

// put devname and a colon before path, for a device whose Open wants them
static void cvfs_prefix_device(char *devname, char *path)
{
    CvFsInterface *vtbl;
    if (devname == 0) {
        devname = cvfs_default_device;
    }
    vtbl = cvfs_get_device(devname);
    if (vtbl == 0 || vtbl->OptFn1 == 0) {
        return;
    }
    if (vtbl->OptFn1(0, CVFS_OPT_FULL_NAME, 0, 0) == 1) {
        strcpy(cvfs_path_copy, path);
        sprintf(path, FULL_NAME_FORMAT_TEXT, devname, cvfs_path_copy);
    }
}

// add the device, unless name already begins a device's name. it returns the
// calls get_if gives, or null when no device is free
static CvFsInterface *cvfs_add_device(char *name, CvFsGetInterfaceFunc get_if)
{
    CvFsInterface *vtbl;
    int i;
    cvfs_to_upper(name);
    vtbl = get_if();
    if (cvfs_get_device(name) != 0) {
        return vtbl;
    }
    for (i = 0; i < CVFS_DEVICE_MAX; i++) {
        if (cvfs_devices[i].name[0] == '\0') {
            break;
        }
    }
    if (i == CVFS_DEVICE_MAX) {
        return 0;
    }
    cvfs_devices[i].vtbl = vtbl;
    memcpy(cvfs_devices[i].name, name, strlen(name) + 1);
    return vtbl;
}

void cvFsSetDefDev(char *name)
{
    unsigned int length;
    int i;
    if (name == 0) {
        cvFsError(SET_DEF_DEV_NULL_TEXT);
        return;
    }
    length = strlen(name);
    if (length == 0) {
        cvfs_default_device[0] = '\0';
        return;
    }
    cvfs_to_upper(name);
    for (i = 0; i < CVFS_DEVICE_MAX; i++) {
        if (strncmp(name, cvfs_devices[i].name, length) == 0) {
            memcpy(cvfs_default_device, name, length + 1);
            return;
        }
    }
    cvFsError(SET_DEF_DEV_UNKNOWN_TEXT);
}

// return the device callbacks for a split name or null if no device accepts it.
// the default device takes paths with no device prefix and the full name if the
// prefix is unknown
static CvFsInterface *cvfs_resolve_device(char *devname, char *path,
                                          const char *name)
{
    CvFsInterface *vtbl;
    if (devname[0] == '\0') {
        cvfs_copy_default_device(devname);
        if (devname[0] == '\0') {
            return 0;
        }
    }
    cvfs_prefix_device(devname, path);
    vtbl = cvfs_get_device(devname);
    if (vtbl == 0) {
        cvfs_copy_default_device(devname);
        // @bug logic: with no default device, devname is empty here, and the
        // first device added matches it and takes the name
        vtbl = cvfs_get_device(devname);
        if (vtbl == 0) {
            return 0;
        }
        strcpy(path, name);
    }
    return vtbl;
}

CvFsFile *cvFsOpen(const char *fname, void *dir, int rw)
{
    char path[CVFS_FNAME_MAX];
    char devname[CVFS_FNAME_MAX];
    CvFsFile *file;
    CvFsInterface *vtbl;
    if (fname == 0) {
        cvFsError(OPEN_ILLEGAL_NAME_TEXT);
        return 0;
    }
    cvfs_split_name(devname, path, fname);
    if (path[0] == '\0') {
        cvFsError(OPEN_ILLEGAL_NAME_TEXT);
        return 0;
    }
    // @hack redundant: a test of devname, an array that is never null
    if (devname == 0) {
        return 0;
    }
    file = cvfs_find_free_file();
    if (file == 0) {
        cvFsError(OPEN_FULL_TEXT);
        return 0;
    }
    vtbl = cvfs_resolve_device(devname, path, fname);
    file->vtbl = vtbl;
    if (vtbl == 0) {
        cvfs_free_file(file);
        cvFsError(OPEN_NO_DEVICE_TEXT);
        return 0;
    }
    if (vtbl->Open != 0) {
        file->handle = vtbl->Open(path, dir, rw);
        if (file->handle == 0) {
            cvfs_free_file(file);
            cvFsError(OPEN_FAILED_TEXT);
            return 0;
        }
        return file;
    }
    cvfs_free_file(file);
    cvFsError(OPEN_NO_CALL_TEXT);
    return 0;
}

int cvFsGetFileSize(const char *fname)
{
    char path[CVFS_FNAME_MAX];
    char devname[CVFS_FNAME_MAX];
    CvFsInterface *vtbl;
    if (fname == 0) {
        cvFsError(GET_FILE_SIZE_ILLEGAL_NAME_TEXT);
        return 0;
    }
    cvfs_split_name(devname, path, fname);
    if (path[0] == '\0') {
        cvFsError(GET_FILE_SIZE_ILLEGAL_NAME_TEXT);
        return 0;
    }
    vtbl = cvfs_resolve_device(devname, path, fname);
    if (vtbl == 0) {
        cvFsError(GET_FILE_SIZE_NO_DEVICE_TEXT);
    }
    // @bug memory: the call goes on without a device, and reads GetFileSize
    // through the null vtbl
    if (vtbl->GetFileSize != 0) {
        return vtbl->GetFileSize(path);
    }
    cvFsError(GET_FILE_SIZE_NO_CALL_TEXT);
    return 0;
}

void cvFsAddDev(char *name, CvFsGetInterfaceFunc get_if, void *obj)
{
    CvFsInterface *vtbl;
    // @hack redundant: a read of cvfs_build, which nothing uses, and the
    // volatile that keeps it
    cvfs_build;
    if (name == 0) {
        cvFsError(ADD_DEV_NULL_NAME_TEXT);
        return;
    }
    if (get_if == 0) {
        cvFsError(ADD_DEV_NULL_GET_IF_TEXT);
        return;
    }
    vtbl = cvfs_add_device(name, get_if);
    if (vtbl == 0) {
        cvFsError(ADD_DEV_FULL_TEXT);
        return;
    }
    if (vtbl->EntryErrFunc != 0) {
        vtbl->EntryErrFunc(cvFsCallUsrErrFn, 0);
    }
}
