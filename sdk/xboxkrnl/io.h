// kernel file operations and symbolic links. this header uses built-in C types
// because <xboxkrnl.h> includes it before declaring ULONG and related types
#ifndef XBOXKRNL_IO_H
#define XBOXKRNL_IO_H
#include <winnt.h>

#include "xboxkrnl/types.h"

// what a file call writes back as it finishes
typedef struct IO_STATUS_BLOCK {
    NTSTATUS Status;
    // the bytes moved, or FILE_OPENED and the like from NtCreateFile
    unsigned long Information;
} IO_STATUS_BLOCK;

// NtCreateFile dispositions. all except FILE_OPEN and FILE_OVERWRITE create the
// file if it doesn't exist
#define FILE_SUPERSEDE 0
#define FILE_OPEN 1
#define FILE_CREATE 2 // fail if the file exists
#define FILE_OPEN_IF 3
#define FILE_OVERWRITE 4
#define FILE_OVERWRITE_IF 5

// NtCreateFile's answer in Information
#define FILE_OPENED 1
#define FILE_OVERWRITTEN 3

// for the options of NtOpenFile and NtCreateFile
#define FILE_DIRECTORY_FILE 0x1
#define FILE_WRITE_THROUGH 0x2
#define FILE_SEQUENTIAL_ONLY 0x4
#define FILE_NO_INTERMEDIATE_BUFFERING 0x8
#define FILE_SYNCHRONOUS_IO_ALERT 0x10
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define FILE_NON_DIRECTORY_FILE 0x40
#define FILE_RANDOM_ACCESS 0x800
#define FILE_DELETE_ON_CLOSE 0x1000
#define FILE_OPEN_FOR_BACKUP_INTENT 0x4000
#define FILE_OPEN_FOR_FREE_SPACE_QUERY 0x800000

// for the information_class of NtQueryInformationFile, NtSetInformationFile and
// NtQueryDirectoryFile, each with its record
#define FileDirectoryInformation 1 // FILE_DIRECTORY_INFORMATION
#define FileBasicInformation 4 // FILE_BASIC_INFORMATION
#define FileDispositionInformation 13 // FILE_DISPOSITION_INFORMATION
#define FilePositionInformation 14 // a LARGE_INTEGER
#define FileAllocationInformation 19 // a LARGE_INTEGER
#define FileEndOfFileInformation 20 // a LARGE_INTEGER
#define FileNetworkOpenInformation 34 // FILE_NETWORK_OPEN_INFORMATION

// for NtQueryVolumeInformationFile's information_class
#define FileFsSizeInformation 3 // FILE_FS_SIZE_INFORMATION

// for NtFsControlFile's code
#define FSCTL_DISMOUNT_VOLUME 0x90020

// a file's times are in 100 ns units since 1601. setting this record leaves a
// time or the attributes alone where the field is 0
typedef struct FILE_BASIC_INFORMATION {
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    unsigned long FileAttributes;
} FILE_BASIC_INFORMATION;

typedef struct FILE_DIRECTORY_INFORMATION {
    unsigned long NextEntryOffset;
    unsigned long FileIndex;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER EndOfFile;
    LARGE_INTEGER AllocationSize;
    unsigned long FileAttributes;
    unsigned long FileNameLength;
    char FileName[260]; // FileNameLength bytes, with no zero after them
} FILE_DIRECTORY_INFORMATION;

typedef struct FILE_DISPOSITION_INFORMATION {
    unsigned char DeleteFile; // 1 deletes the file as its last handle closes
} FILE_DISPOSITION_INFORMATION;

// an allocation unit is a cluster of the volume
typedef struct FILE_FS_SIZE_INFORMATION {
    LARGE_INTEGER TotalAllocationUnits;
    LARGE_INTEGER AvailableAllocationUnits;
    unsigned long SectorsPerAllocationUnit;
    unsigned long BytesPerSector;
} FILE_FS_SIZE_INFORMATION;

typedef struct FILE_NETWORK_OPEN_INFORMATION {
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    unsigned long FileAttributes;
} FILE_NETWORK_OPEN_INFORMATION;

#ifdef __cplusplus
extern "C" {
#endif

// each call returns its status. a failure may leave *handle and *io_status as
// they were. the caller closes each handle with NtClose.
//
// a call on a file opened without a FILE_SYNCHRONOUS_ option may return
// STATUS_PENDING. io_status and the buffers must then last until the call
// finishes. it then signals event, or the file's handle if event is null.
//
// share takes FILE_SHARE_ bits, and length is in bytes
__declspec(dllimport) NTSTATUS __stdcall
NtOpenFile(void **handle, unsigned long access, OBJECT_ATTRIBUTES *attributes,
           IO_STATUS_BLOCK *io_status, unsigned long share,
           unsigned long options);
__declspec(dllimport) NTSTATUS __stdcall
NtCreateFile(void **handle, unsigned long access, OBJECT_ATTRIBUTES *attributes,
             IO_STATUS_BLOCK *io_status, LARGE_INTEGER *allocation_size,
             unsigned long file_attributes, unsigned long share,
             unsigned long disposition, unsigned long options);
__declspec(dllimport) NTSTATUS __stdcall NtClose(void *handle);
// a null offset means the file's position
__declspec(dllimport) NTSTATUS __stdcall
NtReadFile(void *handle, void *event, void *apc_routine, void *apc_context,
           IO_STATUS_BLOCK *io_status, void *buffer, unsigned long length,
           LARGE_INTEGER *offset);
__declspec(dllimport) NTSTATUS __stdcall
NtWriteFile(void *handle, void *event, void *apc_routine, void *apc_context,
            IO_STATUS_BLOCK *io_status, const void *buffer,
            unsigned long length, LARGE_INTEGER *offset);
__declspec(dllimport) NTSTATUS __stdcall
NtFlushBuffersFile(void *handle, IO_STATUS_BLOCK *io_status);
__declspec(dllimport) NTSTATUS __stdcall
NtQueryInformationFile(void *handle, IO_STATUS_BLOCK *io_status,
                       void *information, unsigned long length,
                       int information_class);
__declspec(dllimport) NTSTATUS __stdcall
NtSetInformationFile(void *handle, IO_STATUS_BLOCK *io_status,
                     void *information, unsigned long length,
                     int information_class);
__declspec(dllimport) NTSTATUS __stdcall
NtQueryVolumeInformationFile(void *handle, IO_STATUS_BLOCK *io_status,
                             void *information, unsigned long length,
                             int information_class);
// read the directory's next entry whose name matches mask. the first call on a
// handle sets the mask, and a null or empty mask matches every name. restart
// goes back to the first entry. it returns STATUS_NO_SUCH_FILE when no name
// matches, and STATUS_NO_MORE_FILES past the last
__declspec(dllimport) NTSTATUS __stdcall NtQueryDirectoryFile(
    void *handle, void *event, void *apc_routine, void *apc_context,
    IO_STATUS_BLOCK *io_status, void *information, unsigned long length,
    int information_class, STRING *mask, unsigned char restart);
__declspec(dllimport) NTSTATUS __stdcall NtDeviceIoControlFile(
    void *handle, void *event, void *apc_routine, void *apc_context,
    IO_STATUS_BLOCK *io_status, unsigned long code, void *input,
    unsigned long input_length, void *output, unsigned long output_length);
__declspec(dllimport) NTSTATUS __stdcall
NtFsControlFile(void *handle, void *event, void *apc_routine, void *apc_context,
                IO_STATUS_BLOCK *io_status, unsigned long code, void *input,
                unsigned long input_length, void *output,
                unsigned long output_length);
__declspec(dllimport) NTSTATUS __stdcall
NtDeleteFile(OBJECT_ATTRIBUTES *attributes);
__declspec(dllimport) NTSTATUS __stdcall
NtOpenSymbolicLinkObject(void **handle, OBJECT_ATTRIBUTES *attributes);
// copy the link's target into target, whose Buffer and MaximumLength the caller
// sets. target's Length and *length get its size in bytes. length may be
// null
__declspec(dllimport) NTSTATUS __stdcall
NtQuerySymbolicLinkObject(void *handle, STRING *target, unsigned long *length);
__declspec(dllimport) NTSTATUS __stdcall IoCreateSymbolicLink(STRING *link,
                                                              STRING *target);
__declspec(dllimport) NTSTATUS __stdcall IoDeleteSymbolicLink(STRING *link);

#ifdef __cplusplus
}
#endif

#endif
