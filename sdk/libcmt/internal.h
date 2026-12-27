// declarations for the C runtime that the compiler headers leave out
#ifndef LIBCMT_INTERNAL_H
#define LIBCMT_INTERNAL_H

typedef void(__cdecl *_PVFV)(void);
typedef void(__cdecl *_PVFI)(int);

// the run-time errors, as _amsg_exit and _NMSG_WRITE take them
#define _RT_FLOAT 2 // floating point used before its package starts
#define _RT_THREAD 16 // no room for a thread's data
#define _RT_LOCK 17 // a lock that can't be made
#define _RT_ONEXIT 24 // no room for atexit's table
#define _RT_PUREVIRT 25 // a call of a pure virtual function
#define _RT_STDIOINIT 26 // no room for the table of streams
// the two banner messages, a line break and the banner text. _FF_MSGBANNER
// writes them before an error message
#define _RT_CRNL 252
#define _RT_BANNER 255

#ifdef __cplusplus
extern "C" {
#endif

// the tables of start-up and exit. each runs from its _a entry to its _z entry,
// and the linker gathers its other entries between them. null entries are
// skipped. what an initializer returns is dropped
extern _PVFV __xri_a[1]; // the runtime's own initializers, run by _rtinit
extern _PVFV __xri_z[1];
extern _PVFV __xc_a[1]; // the C++ initializers, run by _cinit last
extern _PVFV __xc_z[1];
extern _PVFV __xi_a[1]; // the C initializers, run by _cinit after _FPinit
extern _PVFV __xi_z[1];
extern _PVFV __xp_a[1]; // the pre-terminators, which nothing runs
extern _PVFV __xp_z[1];
extern _PVFV __xt_a[1]; // the terminators, run by _exit
extern _PVFV __xt_z[1];

// make the static locks and the calling thread's data, and register
// _mtxthreadnotification with XAPI. it always returns 0. where a lock can't be
// made, it makes no data and registers nothing. where the data can't be
// allocated, it writes through null
int __cdecl _mtinit(void);
// allocate the first block of low-level handles, with the standard three open.
// it returns 0, or -1 where it can't
int __cdecl _ioinit(void);
// allocate atexit's table. it returns 0, or _RT_ONEXIT where it can't
int __cdecl __onexitinit(void);
// allocate the table of streams and put _iob's in it. it returns 0, or
// _RT_STDIOINIT where it can't
int __cdecl __initstdio(void);
// set the single-byte code page, on the first call alone. it returns 0
int __cdecl __initmbctable(void);
// flush every stream, and close all but the standard three where _exitflag is
// set. it is one of the pre-terminators, which nothing runs
void __cdecl __endstdio(void);

// start floating point. a nonzero argument sets the default precision too
extern _PVFI _FPinit;
// called as each thread starts, and as each ends. both do nothing
extern _PVFV _FPmtinit;
extern _PVFV _FPmtterm;

// atexit's table, on the heap: its first entry, and one past its last. both are
// null until __onexitinit allocates it. _exit doesn't run the table, so no
// entry is ever called
extern _PVFV *__onexitbegin;
extern _PVFV *__onexitend;
// nonzero during an exit that will return to its caller. _exit never returns,
// so the flag stays 0
extern char _exitflag;
// take and give back _EXIT_LOCK1, which guards _exit and atexit's table
void __cdecl _lockexit(void);
void __cdecl _unlockexit(void);

// write the banner and the message of rterrnum to the debugger, and end the
// program through _exit
void __cdecl _amsg_exit(int rterrnum);
// write the message of rterrnum alone. rterrnum must have one, as each _RT_
// number above does
void __cdecl _NMSG_WRITE(int rterrnum);
void __cdecl _FF_MSGBANNER(void);

// the calling thread's errno, and _doserrno, the system's error behind it.
// <stdlib.h> declares them only for _MT or _DLL, and the runtime is built with
// neither
int *__cdecl _errno(void);
unsigned long *__cdecl __doserrno(void);
#define errno (*_errno())
#define _doserrno (*__doserrno())
// store the GetLastError code oserrno in _doserrno. set errno to the matching C
// error or EINVAL if there is no match
void __cdecl _dosmaperr(unsigned long oserrno);

// the stack cookie. a function compiled with /GS keeps a copy of it on its
// stack, and compares the two as it returns. __security_init_cookie mixes it
// before any such function runs
extern unsigned int __security_cookie;
// the exit code after a failed check of the cookie, the same as abort's. it has
// no effect, since _exit ignores its argument
#define SECURITY_FAILURE_EXIT_CODE 3
// end the program after a failed check, with nothing shown. code is
// <stdlib.h>'s _SECERR_BUFFER_OVERRUN. data isn't read
void __cdecl __security_error_handler(int code, void *data);

#ifdef __cplusplus
}
#endif

#endif
