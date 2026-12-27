// Win32 file deletion

#include <winbase.h>
#include <winnt.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

BOOL __stdcall DeleteFileA(const char *name)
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
    status = NtOpenFile(&handle, DELETE, &attributes, &io_status,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_NON_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT);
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
