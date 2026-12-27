// Win32 directory searches built on kernel directory queries

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

void __stdcall
XapiDirectoryInformationToFindData(FILE_DIRECTORY_INFORMATION *information,
                                   WIN32_FIND_DATAA *data)
{
    data->dwFileAttributes = information->FileAttributes;
    // @hack type: a FILETIME cast copies each time whole. copying the two
    // halves avoids the cast
    data->ftCreationTime = *(FILETIME *)&information->CreationTime;
    data->ftLastAccessTime = *(FILETIME *)&information->LastAccessTime;
    data->ftLastWriteTime = *(FILETIME *)&information->LastWriteTime;
    data->nFileSizeHigh = information->EndOfFile.u.HighPart;
    data->nFileSizeLow = information->EndOfFile.u.LowPart;
    memcpy(data->cFileName, information->FileName, information->FileNameLength);
    data->cFileName[information->FileNameLength] = 0;
    data->cAlternateFileName[0] = 0;
}

void *__stdcall FindFirstFileA(const char *name, WIN32_FIND_DATAA *data)
{
    void *handle;
    NTSTATUS status;
    STRING path;
    STRING mask;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    FILE_DIRECTORY_INFORMATION information;
    unsigned long directory_length;

    RtlInitAnsiString(&path, name);
    attributes.RootDirectory = ObDosDevicesDirectory();
    attributes.ObjectName = &path;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;

    // the mask is what follows the last backslash
    directory_length = path.Length;
    while (directory_length > 0 && path.Buffer[directory_length - 1] != '\\') {
        directory_length--;
    }
    mask.MaximumLength = mask.Length =
        (unsigned short)(path.Length - directory_length);
    mask.Buffer = path.Buffer + directory_length;
    path.MaximumLength = path.Length = (unsigned short)directory_length;
    if (!path.Length || !mask.Length) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    // "*.*" matches names without a dot too, as an empty mask does
    if (mask.Length == 3 && mask.Buffer[0] == '*' && mask.Buffer[1] == '.' &&
        mask.Buffer[2] == '*') {
        mask.Length = 0;
    }

    status = NtOpenFile(&handle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes,
                        &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT |
                            FILE_OPEN_FOR_BACKUP_INTENT);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return INVALID_HANDLE_VALUE;
    }
    status = NtQueryDirectoryFile(handle, 0, 0, 0, &io_status, &information,
                                  sizeof(information), FileDirectoryInformation,
                                  &mask, 0);
    if (!NT_SUCCESS(status)) {
        NtClose(handle);
        XapiSetLastNTError(status);
        return INVALID_HANDLE_VALUE;
    }
    XapiDirectoryInformationToFindData(&information, data);
    return handle;
}

BOOL __stdcall FindNextFileA(void *handle, WIN32_FIND_DATAA *data)
{
    NTSTATUS status;
    IO_STATUS_BLOCK io_status;
    FILE_DIRECTORY_INFORMATION information;

    status = NtQueryDirectoryFile(handle, 0, 0, 0, &io_status, &information,
                                  sizeof(information), FileDirectoryInformation,
                                  0, 0);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    XapiDirectoryInformationToFindData(&information, data);
    return TRUE;
}
