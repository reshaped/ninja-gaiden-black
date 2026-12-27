// types and constants shared by Win32 and the NT kernel
#ifndef WINNT_H
#define WINNT_H

struct CONTEXT;
struct EXCEPTION_RECORD;

typedef long LONG;
typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;

#define MAXULONG_PTR 0xffffffff

#if defined(NGB_ARM64) && defined(__cplusplus)
typedef char16_t WCHAR; // keep Darwin wchar_t at its system ABI width
#else
typedef unsigned short WCHAR; // in UTF-16
#endif

typedef void *HANDLE;

typedef long HRESULT; // negative for a failure

typedef union LARGE_INTEGER {
    struct {
        unsigned long LowPart;
        long HighPart;
    };
    struct {
        unsigned long LowPart;
        long HighPart;
    } u;
    __int64 QuadPart;
} LARGE_INTEGER;

typedef union ULARGE_INTEGER {
    struct {
        unsigned long LowPart;
        unsigned long HighPart;
    };
    struct {
        unsigned long LowPart;
        unsigned long HighPart;
    } u;
    unsigned __int64 QuadPart;
} ULARGE_INTEGER;

#define Int32x32To64(a, b) ((LONGLONG)(LONG)(a) * (LONGLONG)(LONG)(b))

// a link of a circular list, whose head is a LIST_ENTRY too. an empty list's
// head points at itself
typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY;

#define FIELD_OFFSET(type, field) ((long)&(((type *)0)->field))

// the record of type whose field is at address
#define CONTAINING_RECORD(address, type, field)                                \
    ((type *)((char *)(address) - (unsigned long)(&((type *)0)->field)))

// what an open file may do
#define FILE_READ_DATA 0x1
#define FILE_LIST_DIRECTORY 0x1
#define FILE_WRITE_DATA 0x2
#define FILE_READ_ATTRIBUTES 0x80
#define FILE_WRITE_ATTRIBUTES 0x100
#define DELETE 0x10000
#define SYNCHRONIZE 0x100000
#define FILE_GENERIC_WRITE 0x120116
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000

// what other handles of an open file may do
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define FILE_SHARE_DELETE 0x4

#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_SYSTEM 0x4
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define FILE_ATTRIBUTE_NORMAL 0x80

#define PAGE_READONLY 0x2
#define PAGE_READWRITE 0x4
#define PAGE_WRITECOMBINE 0x400 // or in with another

#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_DECOMMIT 0x4000
#define MEM_RELEASE 0x8000
#define MEM_FREE 0x10000 // an address that nothing holds
// or in with MEM_COMMIT, to leave pages as they are
#define MEM_NOZERO 0x800000

#define STATUS_BREAKPOINT 0x80000003
#define STATUS_FLOAT_DIVIDE_BY_ZERO 0xc000008e
#define STATUS_FLOAT_INEXACT_RESULT 0xc000008f
#define STATUS_FLOAT_INVALID_OPERATION 0xc0000090
#define STATUS_FLOAT_OVERFLOW 0xc0000091
#define STATUS_FLOAT_UNDERFLOW 0xc0000093
#define STATUS_UNHANDLED_EXCEPTION 0xc0000144

// for an exception record's flags
#define EXCEPTION_NONCONTINUABLE 0x1
#define EXCEPTION_UNWINDING 0x2
#define EXCEPTION_STACK_INVALID 0x8
#define EXCEPTION_UNWIND 0x66 // all the bits that mark an unwind

typedef struct _EXCEPTION_POINTERS {
    struct EXCEPTION_RECORD *ExceptionRecord;
    struct CONTEXT *ContextRecord;
} EXCEPTION_POINTERS;

#endif
