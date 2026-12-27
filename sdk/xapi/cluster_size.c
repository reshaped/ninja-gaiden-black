// drive cluster size in bytes

#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

unsigned long __stdcall XGetDiskClusterSizeA(const char *root)
{
    STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    FILE_FS_SIZE_INFORMATION size;
    void *handle;
    NTSTATUS status;

    RtlInitAnsiString(&name, root);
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
        return 0;
    }
    status = NtQueryVolumeInformationFile(handle, &io_status, &size,
                                          sizeof(size), FileFsSizeInformation);
    NtClose(handle);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return 0;
    }
    return size.BytesPerSector * size.SectorsPerAllocationUnit;
}
