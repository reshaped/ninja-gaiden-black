// total and available space on a drive in bytes

#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

BOOL __stdcall GetDiskFreeSpaceExA(const char *directory,
                                   ULARGE_INTEGER *free_to_caller,
                                   ULARGE_INTEGER *total,
                                   ULARGE_INTEGER *total_free)
{
    STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    FILE_FS_SIZE_INFORMATION size;
    void *handle;
    NTSTATUS status;
    unsigned __int64 unit_bytes;
    unsigned __int64 free_bytes;
    unsigned __int64 all_bytes;

    RtlInitAnsiString(&name, directory);
    attributes.RootDirectory = ObDosDevicesDirectory();
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    attributes.ObjectName = &name;
    status = NtOpenFile(&handle, SYNCHRONIZE | FILE_LIST_DIRECTORY, &attributes,
                        &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_OPEN_FOR_FREE_SPACE_QUERY |
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        // a missing directory is a missing path to Win32
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            SetLastError(ERROR_PATH_NOT_FOUND);
        }
        return FALSE;
    }
    status = NtQueryVolumeInformationFile(handle, &io_status, &size,
                                          sizeof(size), FileFsSizeInformation);
    NtClose(handle);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    unit_bytes = size.BytesPerSector * size.SectorsPerAllocationUnit;
    free_bytes = size.AvailableAllocationUnits.QuadPart * unit_bytes;
    all_bytes = size.TotalAllocationUnits.QuadPart * unit_bytes;
    if (free_to_caller) {
        free_to_caller->QuadPart = free_bytes;
    }
    if (total) {
        total->QuadPart = all_bytes;
    }
    if (total_free) {
        total_free->QuadPart = free_bytes;
    }
    return TRUE;
}
