// CVFS selects a device by filename and dispatches file operations through that
// device's function table
#ifndef ADX_CVFS_H
#define ADX_CVFS_H

#define CVFS_FILE_MAX 40 // the files open at once
#define CVFS_DEVICE_MAX 32
#define CVFS_DEVNAME_MAX 9 // a device's name, in bytes with its terminator
#define CVFS_FNAME_MAX 297 // a file's name, in bytes with its terminator

// the states of a file
#define CVFS_STAT_STOP 0
#define CVFS_STAT_READEND 1 // its last read has ended
#define CVFS_STAT_READING 2
#define CVFS_STAT_ERROR 3 // its last read failed

#define CVFS_OPEN_READ 0 // cvFsOpen's rw, the only one a device here takes

// origin for sector offsets in cvFsSeek
#define CVFS_SEEK_SET 0 // the file's start
#define CVFS_SEEK_CUR 1 // its read position
#define CVFS_SEEK_END 2 // its end

// device queries and return values for OptFn1
#define CVFS_OPT_FULL_NAME 100 // 1 if Open's fname keeps its device's part
// the bytes transferred, as their high and low 32 bits
#define CVFS_OPT_NUM_TR_HIGH 200
#define CVFS_OPT_NUM_TR 201
#define CVFS_OPT_FILE_SIZE 300 // the low 32 bits of the file's bytes

#define CVFS_DEFAULT_SCT_LEN 2048 // a sector's bytes until SetSctLen

// takes an error's text. handle is the device's for the failed file, or null
typedef void (*CvFsErrorFunc)(void *obj, const char *msg, void *handle);

// a device's calls, or null for those it lacks. handle is what Open returned
typedef struct CvFsInterface {
    void (*ExecServer)(void);
    void (*EntryErrFunc)(CvFsErrorFunc func, void *obj);
    int (*GetFileSize)(const char *fname);
    int (*GetFreeSize)(void);
    void *(*Open)(const char *fname, void *dir, int rw);
    void (*Close)(void *handle);
    int (*Seek)(void *handle, int sct, int origin);
    int (*Tell)(void *handle);
    int (*ReqRd)(void *handle, int nsct, void *buf);
    int (*ReqWr)(void *handle, int nsct, void *buf);
    void (*StopTr)(void *handle);
    int (*GetStat)(void *handle);
    int (*GetSctLen)(void *handle);
    void (*SetSctLen)(void *handle, int len);
    int (*GetNumTr)(void *handle);
    void *ChangeDir;
    void *IsExistFile;
    void *GetNumFiles;
    void *LoadDirInfo;
    void *GetMaxByteRate;
    void *MakeDir;
    void *RemoveDir;
    void *DeleteFile;
    void *GetFileSizeEx;
    int (*OptFn1)(void *handle, int opt, int arg1, int arg2);
    void *OptFn2;
} CvFsInterface;

// returns a device's CvFsInterface, kept as an array of untyped pointers
typedef void *(*CvFsGetInterfaceFunc)(void);

typedef struct CvFsFile {
    CvFsInterface *vtbl;
    void *handle; // the device's own, or null while the file is free
} CvFsFile;

typedef struct CvFsDevice {
    CvFsInterface *vtbl;
    char name[CVFS_DEVNAME_MAX]; // in capitals, or empty while it is free
} CvFsDevice;

#ifdef __cplusplus
extern "C" {
#endif

// add the device whose calls get_if returns, unless name already begins a
// device's name. a device left out for that still reports its errors through
// CVFS. the call puts the caller's name in capitals. name must fit in
// CVFS_DEVNAME_MAX bytes, which nothing tests. obj is unused
void cvFsAddDev(char *name, CvFsGetInterfaceFunc get_if, void *obj);
// set the default device by name or prefix. the call uppercases name in place.
// an empty name clears the default. an unknown name leaves it unchanged
void cvFsSetDefDev(char *name);
// set the function told of each CVFS or device error, or null for none
void cvFsEntryErrFunc(CvFsErrorFunc func, void *obj);
// cleanup waits for the final user. the count never increments, so the files
// stay open
void cvFsFinish(void);
// run each device's ExecServer
void cvFsExecServer(void);

// a file's name is "device:path", where device may be the start of a device's
// name. the default device takes a path alone, and one that starts with a
// drive, as in "d:". it also takes the whole of a name whose device is unknown.
// a name must fit in CVFS_FNAME_MAX bytes, which nothing tests

// open a file. dir is a directory record to find it in, or null. no device here
// reads dir. rw is CVFS_OPEN_READ. it returns null when no file is free, or no
// device opens it
CvFsFile *cvFsOpen(const char *fname, void *dir, int rw);
// close an open file. a device without a Close leaves it open
void cvFsClose(CvFsFile *file);
// return the read position, in sectors
int cvFsTell(CvFsFile *file);
// move the read position to sct from origin, a CVFS_SEEK_, and return it
int cvFsSeek(CvFsFile *file, int sct, int origin);
// start reading up to nsct sectors into buf, which must last until the read has
// ended. it returns the sectors the read takes: fewer than nsct at the file's
// end, and at most 512 from the disc. it returns 0 when no read starts. on the
// disc none starts while another read is out.
//
// a buf for the disc must be aligned to 4 bytes. for one that isn't, the call
// reports an error and returns 0, but the server still starts the read
int cvFsReqRd(CvFsFile *file, int nsct, void *buf);
// return the file's CVFS_STAT_ state
int cvFsGetStat(CvFsFile *file);
// return the file's size in bytes, or 0 when its device can't give it. a
// soundtrack song's is negative. set a default device first: without one, a
// name that gives no device crashes the call
int cvFsGetFileSize(const char *fname);

#ifdef __cplusplus
}
#endif

#endif
