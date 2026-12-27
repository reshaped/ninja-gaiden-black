// locks, per-thread data and a copy of the multibyte code page for
// the C runtime
#ifndef LIBCMT_MTDLL_H
#define LIBCMT_MTDLL_H
#include <limits.h>
#include <stdio.h>
#include "xboxkrnl/rtl.h"

struct _EXCEPTION_POINTERS;
struct EHExceptionRecord;
struct FRAMEINFO;

// the locks, as _lock takes them
#define _IOB_SCAN_LOCK 1 // the table of streams
#define _HEAP_LOCK 4
#define _EXIT_LOCK1 8 // _exit and atexit's table
// held while _lock or _lock_fhandle makes a lock on its first use
#define _LOCKTAB_LOCK 10
#define _MB_CP_LOCK 13 // the multibyte code page
#define _TYPEINFO_LOCK 14 // a type_info's _m_data
#define _STREAM_LOCKS 16 // the lock of _iob[i] is _STREAM_LOCKS + i
#define _TOTAL_LOCKS (_STREAM_LOCKS + _IOB_ENTRIES)

// what the runtime passes __crtInitCritSecAndSpinCount, which ignores it
#define _CRT_SPINCOUNT 4000

// the entries of _mbctype: EOF's at 0, and a byte's at its value plus 1
#define NUM_CHARS 257

// an exception's code, the signal it raises, and that signal's action
typedef struct _XCPT_ACTION {
    unsigned long XcptNum;
    int SigNum;
    void(__cdecl *XcptAction)(int);
} _XCPT_ACTION;

// a copy of the multibyte code page. each field but refcount copies the global
// it is named for
typedef struct threadmbcinfostruct {
    int refcount; // how many threads' mbcinfo point here
    int mbcodepage;
    int ismbcodepage;
    int mblcid;
    // __mbulinfo's first five words. the sixth is never set
    unsigned short mbulinfo[6];
    char mbctype[NUM_CHARS];
    char mbcasemap[UCHAR_MAX + 1];
} threadmbcinfostruct;

// what the runtime keeps of a thread. it is allocated zeroed
typedef struct _tiddata {
    unsigned long thread_id;
    unsigned long thread_handle; // always -1: the runtime keeps no handle
    int errno_value;
    unsigned long doserrno_value;
    unsigned char fpds[4];
    unsigned long seed; // rand's state: 1 at first, or 0 in _mtinit's data
    unsigned char *token; // where strtok goes on when it is passed null
    wchar_t *wtoken; // the same for wcstok and _mbstok. nothing calls either
    unsigned char *mtoken;
    // the library's buffers, each null or a block of the heap. nothing in the
    // game sets one. _freeptd frees all but the four wide ones
    char *errmsg;
    wchar_t *werrmsg;
    char *namebuf0;
    wchar_t *wnamebuf0;
    char *namebuf1;
    wchar_t *wnamebuf1;
    char *asctimebuf;
    wchar_t *wasctimebuf;
    void *gmtimebuf;
    char *cvtbuf;
    // a _beginthread thread's function and its argument. nothing sets either
    void *initaddr;
    void *initarg;
    // _XcptActTab, or null in _mtinit's data. any other table is a block of the
    // heap, which _freeptd frees
    _XCPT_ACTION *exception_actions;
    // a signal's exception, and its code from <float.h>. nothing sets either
    struct _EXCEPTION_POINTERS *xcptinfoptrs;
    int fpecode;
    // the code page's block that the thread holds, or null. nothing in the game
    // sets one. _freeptd lets go of it
    threadmbcinfostruct *mbcinfo;
    unsigned char unk_64[4];
    // per-thread handlers from <eh.h> and the pure virtual call handler from
    // <stdlib.h>. the game leaves all four null. _purecall reads __pPurecall
    void(__cdecl *terminate_handler)(void);
    void(__cdecl *unexpected_handler)(void);
    void(__cdecl *translator)(unsigned int code,
                              struct _EXCEPTION_POINTERS *pointers);
    void(__cdecl *purecall_handler)(void);
    // the exception of the catch block running on the thread, which a rethrow
    // throws again, and its context record. both are null outside a catch
    // block
    struct EHExceptionRecord *current_exception;
    void *current_context;
    int processing_throw; // how many frame unwinds the thread is inside
    // the catch blocks running on the thread, the latest first, or null
    struct FRAMEINFO *frame_info_chain;
} _tiddata;

#ifdef __cplusplus
extern "C" {
#endif

// the exceptions that the runtime maps to signals. nothing reads an entry
extern _XCPT_ACTION _XcptActTab[];
// the code page's block, from the heap, for the threads to share. it is null
// until _setmbcp first fills it. no thread in the game holds it, so _setmbcp
// fills the same block again
extern threadmbcinfostruct *__ptmbcinfo;

// at DISPATCH_LEVEL or above, _getptd and _freeptd call KeBugCheck

// return the calling thread's data, allocated the first time. the threads
// without TLS data share one. where it can't be allocated, the program ends
// with _RT_THREAD
_tiddata *__cdecl _getptd(void);
// free ptd through _freefls. a null ptd selects the calling thread's data.
// always clear the caller's slot, even if ptd belongs to another thread
void __cdecl _freeptd(_tiddata *ptd);
// XAPI passes nonzero at thread startup and zero at exit. the exit call frees
// the thread's data
void __stdcall _mtxthreadnotification(int create);

// initialize the static locks and return 1 on success or 0 on failure. _lock
// allocates the rest on first use
int __cdecl _mtinitlocks(void);
// free the locks that _lock made
void __cdecl _mtdeletelocks(void);
// take a lock, making it the first time. where it can't be made, the program
// ends with _RT_LOCK
void __cdecl _lock(int locknum);
void __cdecl _unlock(int locknum);
// initialize section. it returns 1, or 0 where that raises an exception
int __cdecl __crtInitCritSecAndSpinCount(RTL_CRITICAL_SECTION *section,
                                         unsigned long spin_count);

#ifdef __cplusplus
}
#endif

#endif
