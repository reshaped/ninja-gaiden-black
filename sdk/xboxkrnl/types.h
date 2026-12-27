// shared kernel status codes, counted strings and object names
#ifndef XBOXKRNL_TYPES_H
#define XBOXKRNL_TYPES_H

// what a kernel call returns. the top two bits are its severity: success,
// information, warning or error. NT_SUCCESS passes the first two
typedef long NTSTATUS;

#define NT_SUCCESS(status) ((NTSTATUS)(status) >= 0)
#define NT_ERROR(status) (((unsigned long)(status) & 0xc0000000) == 0xc0000000)
#define NT_WARNING(status)                                                     \
    (((unsigned long)(status) & 0xc0000000) == 0x80000000)

// NT_SUCCESS passes all of these, even STATUS_TIMEOUT
#define STATUS_SUCCESS 0
#define STATUS_USER_APC 0xc0 // an APC ended an alertable wait
#define STATUS_ALERTED 0x101 // an alert ended an alertable wait
#define STATUS_TIMEOUT 0x102
#define STATUS_PENDING 0x103 // the request goes on after the call returns
// the object was there already, and OBJ_OPENIF opened it
#define STATUS_OBJECT_NAME_EXISTS 0x40000000
#define STATUS_NO_YIELD_PERFORMED 0x40000024

// a warning
#define STATUS_NO_MORE_FILES ((NTSTATUS)0x80000006)

// errors
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xc0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xc000000d)
#define STATUS_NO_SUCH_FILE ((NTSTATUS)0xc000000f)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xc0000010)
#define STATUS_END_OF_FILE ((NTSTATUS)0xc0000011)
#define STATUS_NO_MEMORY ((NTSTATUS)0xc0000017)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xc0000023)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xc0000035)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xc000003a)
#define STATUS_DATA_ERROR ((NTSTATUS)0xc000003e)
#define STATUS_LOGON_FAILURE ((NTSTATUS)0xc000006d)
#define STATUS_DISK_FULL ((NTSTATUS)0xc000007f)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xc000009a)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xc000009d)
#define STATUS_FILE_IS_A_DIRECTORY ((NTSTATUS)0xc00000ba)
#define STATUS_NOT_A_DIRECTORY ((NTSTATUS)0xc0000103)
#define STATUS_CANCELLED ((NTSTATUS)0xc0000120)
#define STATUS_UNRECOGNIZED_VOLUME ((NTSTATUS)0xc000014f)
#define STATUS_BIOS_FAILED_TO_CONNECT_INTERRUPT ((NTSTATUS)0xc000016e)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xc0000185)
#define STATUS_REQUEST_ABORTED ((NTSTATUS)0xc0000240)

// a counted string, which need not end in a zero
typedef struct STRING {
    unsigned short Length; // bytes in use
    unsigned short MaximumLength; // bytes in Buffer
    char *Buffer;
} STRING;

// which object an Nt call opens or makes
typedef struct OBJECT_ATTRIBUTES {
    // the handle of the directory that ObjectName starts from, or null when it
    // is a full path
    void *RootDirectory;
    STRING *ObjectName;
    unsigned long Attributes; // OBJ_ flags
} OBJECT_ATTRIBUTES;

#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_OPENIF 0x80 // open the object if it exists already

// fill *p with the name n, the OBJ_ flags a and the root directory r
#define InitializeObjectAttributes(p, n, a, r)                                 \
    {                                                                          \
        (p)->RootDirectory = (r);                                              \
        (p)->Attributes = (a);                                                 \
        (p)->ObjectName = (n);                                                 \
    }

// for RootDirectory
#define ObDosDevicesDirectory() ((void *)-3) // holds the drives' letters
#define ObWin32NamedObjectsDirectory() ((void *)-4)

#endif
