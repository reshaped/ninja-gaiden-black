// Win32 directory operations through the Xbox kernel

#include <winbase.h>
#include <winnt.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

BOOL __stdcall CreateDirectoryA(const char *name, void *security)
{
    STRING path;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    void *handle;
    NTSTATUS status;

    RtlInitAnsiString(&path, name);
    attributes.RootDirectory = ObDosDevicesDirectory();
    attributes.ObjectName = &path;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    status = NtCreateFile(&handle, FILE_LIST_DIRECTORY | SYNCHRONIZE,
                          &attributes, &io_status, 0, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE,
                          FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT |
                              FILE_OPEN_FOR_BACKUP_INTENT);
    if (NT_SUCCESS(status)) {
        NtClose(handle);
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

BOOL __stdcall RemoveDirectoryA(const char *name)
{
    STRING path;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    void *handle;
    NTSTATUS status;
    FILE_DISPOSITION_INFORMATION disposition;

    RtlInitAnsiString(&path, name);
    attributes.RootDirectory = ObDosDevicesDirectory();
    attributes.ObjectName = &path;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    status = NtOpenFile(&handle, DELETE | SYNCHRONIZE, &attributes, &io_status,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT |
                            FILE_OPEN_FOR_BACKUP_INTENT);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    disposition.DeleteFile = TRUE;
    status =
        NtSetInformationFile(handle, &io_status, &disposition,
                             sizeof(disposition), FileDispositionInformation);
    NtClose(handle);
    if (NT_SUCCESS(status)) {
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}
