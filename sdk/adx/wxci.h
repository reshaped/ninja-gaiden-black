// WXCI handles Xbox files for CVFS. WXFIC hooks let the server reuse open files
#ifndef ADX_WXCI_H
#define ADX_WXCI_H

#include <winbase.h>

#define WXCI_HANDLE_MAX 40
// a full name, in bytes with its terminator. nothing tests that one fits
#define WXCI_FNAME_MAX 260
#define WXCI_ERROR_TEXT_LEN 320 // an error's text, with its terminator

// WXCI tries drive Z first, then falls back to the original path
#define WXCI_KIND_DRIVE_Z 2

// the hooks, which take a file's full name

// returns the file's size in bytes, or a negative number for a file that the
// hook doesn't know
typedef int (*WxCiSizeHook)(const char *fullname);
// returns an open handle on the file, or null. *size takes its size in bytes,
// and *kind takes 0 or WXCI_KIND_DRIVE_Z. WXCI never closes the handle, which
// must stay open until WXCI's file is closed
typedef void *(*WxCiOpenHook)(const char *fullname, int *size, int *kind);
// returns an open handle on the file, or null. nothing calls one
typedef void *(*WxCiHandleHook)(const char *fullname);

// an open file
typedef struct WxCiHandle {
    char used;
    signed char stat; // a CVFS_STAT_
    char pad_02[2];
    void *buffer; // where the read writes
    int sector_size; // in bytes
    int pad_0c;
    __int64 size; // in bytes
    int sectors; // its size in sectors, rounded up
    int position; // the sector that the next read starts at
    __int64 transferred; // the read's sectors in bytes, or 0 until it ends
    int request; // the read's sectors
    int from_hook; // 1 for a file that is the open hook's
    void *file;
    OVERLAPPED overlapped;
    __int64 offset; // the byte of the file that the read starts at
    // requested byte count, replaced on completion by the actual byte count
    int bytes;
    int start_request; // 1 until the server starts the read
    int reading; // 1 while the read is out
    int busy; // 1 while a pass of the server has the file
    char name[WXCI_FNAME_MAX]; // the full name
    int kind; // what the open hook gave: 0 or WXCI_KIND_DRIVE_Z
} WxCiHandle;

#ifdef __cplusplus
extern "C" {
#endif

// 1 has the server wait for each read to end. nothing sets it
extern int wxci_sync_mode;
// the hooks that WXCI asks before the file system, or null
extern WxCiHandleHook wxci_handle_hook;
extern WxCiSizeHook wxci_size_hook;
extern WxCiOpenHook wxci_open_hook;
// a buffer for the texts that wxci_error is given
extern char wxci_error_text[WXCI_ERROR_TEXT_LEN];

// return WXCI's calls, laid out as a CvFsInterface, for cvFsAddDev
void *wxCiGetInterface(void);
// set WXCI up. this forgets the root and every file, but closes none
void wxCiInit(void);
// close every file before this. with one still open, it runs the server 25,000
// times, and gives up with a report
void wxCiFinish(void);
// set the root, the directory that names are taken from. a root without a drive
// is on the game's own drive, and a null or empty root is that drive's top
// directory. the root gets a backslash at its end
void wxCiSetRootDir(const char *root);
// write the name that WXCI opens for name to full, which has WXCI_FNAME_MAX
// bytes. a name with a drive stands as it is. one that starts with a backslash
// takes the root's drive, and any other the whole root. a null name gives the
// root
void wxCiGetFullName(char *full, const char *name);
// report msg through CVFS. handle is the WxCiHandle that failed, or null
void wxci_error(void *handle, const char *msg);

// SVM_TestAndSet, by another name
int wxci_test_and_set(int *flag);
// called before a wait, to release SVM's lock in a thread at
// THREAD_PRIORITY_TIME_CRITICAL. such a thread is stuck in the call until
// another lowers its priority. any other keeps the lock and gets 0. the result
// is the count to give wxci_lock_again
int wxci_unlock_while_time_critical(void);
// take SVM's lock again, count times
void wxci_lock_again(int count);

#ifdef __cplusplus
}
#endif

#endif
