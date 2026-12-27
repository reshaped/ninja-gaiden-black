// Win32 file operations through the Xbox kernel

#include <limits.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/error.h"

// the bits of CreateFileA's flags that are a new file's attributes
#define FILE_ATTRIBUTE_VALID_FLAGS 0x7fa7

// setting this bit in OVERLAPPED.hEvent clears the APC context. otherwise the
// request uses the OVERLAPPED pointer as its context
#define EVENT_NO_APC_CONTEXT 1

void *__stdcall CreateFileA(const char *name, unsigned long access,
                            unsigned long share, void *security,
                            unsigned long creation, unsigned long flags,
                            void *template_file)
{
    void *handle;
    OBJECT_ATTRIBUTES attributes;
    STRING path;
    IO_STATUS_BLOCK io_status;
    NTSTATUS status;
    unsigned long disposition;
    unsigned long options;
    BOOL trailing_backslash;

    switch (creation) {
    case CREATE_NEW:
        disposition = FILE_CREATE;
        break;
    case CREATE_ALWAYS:
        disposition = FILE_OVERWRITE_IF;
        break;
    case OPEN_EXISTING:
        disposition = FILE_OPEN;
        break;
    case OPEN_ALWAYS:
        disposition = FILE_OPEN_IF;
        break;
    case TRUNCATE_EXISTING:
        disposition = FILE_OVERWRITE;
        if (access & GENERIC_WRITE) {
            break;
        }
        // fall through
    default:
        XapiSetLastNTError(STATUS_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    RtlInitAnsiString(&path, name);
    trailing_backslash = path.Length > 1 && name[path.Length - 1] == '\\';

    attributes.RootDirectory = ObDosDevicesDirectory();
    attributes.ObjectName = &path;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;

    options =
        (flags & FILE_FLAG_WRITE_THROUGH ? FILE_WRITE_THROUGH : 0) |
        (flags & FILE_FLAG_NO_BUFFERING ? FILE_NO_INTERMEDIATE_BUFFERING : 0) |
        (flags & FILE_FLAG_SEQUENTIAL_SCAN ? FILE_SEQUENTIAL_ONLY : 0) |
        (flags & FILE_FLAG_RANDOM_ACCESS ? FILE_RANDOM_ACCESS : 0) |
        (flags & FILE_FLAG_BACKUP_SEMANTICS ? FILE_OPEN_FOR_BACKUP_INTENT : 0) |
        (flags & FILE_FLAG_OVERLAPPED ? 0 : FILE_SYNCHRONOUS_IO_NONALERT);
    if (flags & FILE_FLAG_DELETE_ON_CLOSE) {
        options |= FILE_DELETE_ON_CLOSE;
        access |= DELETE;
    }
    if (!(flags & FILE_FLAG_BACKUP_SEMANTICS)) {
        options |= FILE_NON_DIRECTORY_FILE;
    }

    status = NtCreateFile(&handle, access | SYNCHRONIZE | FILE_READ_ATTRIBUTES,
                          &attributes, &io_status, 0,
                          flags & FILE_ATTRIBUTE_VALID_FLAGS, share,
                          disposition, options);
    if (!NT_SUCCESS(status)) {
        // @hack redundant: two statuses overwrite the error that
        // XapiSetLastNTError just set
        XapiSetLastNTError(status);
        if (status == STATUS_OBJECT_NAME_COLLISION) {
            SetLastError(ERROR_FILE_EXISTS);
        } else if (status == STATUS_FILE_IS_A_DIRECTORY) {
            if (trailing_backslash) {
                SetLastError(ERROR_PATH_NOT_FOUND);
            } else {
                SetLastError(ERROR_ACCESS_DENIED);
            }
        }
        return INVALID_HANDLE_VALUE;
    }
    if ((creation == CREATE_ALWAYS &&
         io_status.Information == FILE_OVERWRITTEN) ||
        (creation == OPEN_ALWAYS && io_status.Information == FILE_OPENED)) {
        SetLastError(ERROR_ALREADY_EXISTS);
    } else {
        SetLastError(ERROR_SUCCESS);
    }
    return handle;
}

BOOL __stdcall ReadFile(void *file, void *buffer, unsigned long length,
                        unsigned long *read, OVERLAPPED *overlapped)
{
    NTSTATUS status;
    LARGE_INTEGER offset;
    IO_STATUS_BLOCK io_status;

    if (read) {
        *read = 0;
    }
    if (overlapped) {
        offset.u.LowPart = overlapped->Offset;
        offset.u.HighPart = overlapped->OffsetHigh;
        overlapped->Internal = STATUS_PENDING;
        status =
            NtReadFile(file, overlapped->hEvent, 0,
                       (unsigned long)overlapped->hEvent & EVENT_NO_APC_CONTEXT
                           ? 0
                           : overlapped,
                       (IO_STATUS_BLOCK *)overlapped, buffer, length, &offset);
        if (NT_SUCCESS(status) && status != STATUS_PENDING) {
            if (read) {
                *read = overlapped->InternalHigh;
            }
            return TRUE;
        }
        // @hack redundant: end of file has a separate branch. the store at the
        // top and the call below already cover it
        if (status == STATUS_END_OF_FILE) {
            if (read) {
                *read = 0;
            }
            XapiSetLastNTError(STATUS_END_OF_FILE);
            return FALSE;
        }
        XapiSetLastNTError(status);
        return FALSE;
    } else {
        status = NtReadFile(file, 0, 0, 0, &io_status, buffer, length, 0);
        if (status == STATUS_PENDING) {
            status = NtWaitForSingleObject(file, 0, 0);
            if (NT_SUCCESS(status)) {
                status = io_status.Status;
            }
        }
        if (NT_SUCCESS(status)) {
            *read = io_status.Information;
            return TRUE;
        }
        if (status == STATUS_END_OF_FILE) {
            // @hack redundant: a store of the 0 that *read holds already
            *read = 0;
            return TRUE;
        }
        if (NT_WARNING(status)) {
            *read = io_status.Information;
        }
        XapiSetLastNTError(status);
        return FALSE;
    }
}

BOOL __stdcall WriteFile(void *file, const void *buffer, unsigned long length,
                         unsigned long *written, OVERLAPPED *overlapped)
{
    NTSTATUS status;
    LARGE_INTEGER offset;
    IO_STATUS_BLOCK io_status;

    if (written) {
        *written = 0;
    }
    if (overlapped) {
        offset.u.LowPart = overlapped->Offset;
        offset.u.HighPart = overlapped->OffsetHigh;
        overlapped->Internal = STATUS_PENDING;
        status =
            NtWriteFile(file, overlapped->hEvent, 0,
                        (unsigned long)overlapped->hEvent & EVENT_NO_APC_CONTEXT
                            ? 0
                            : overlapped,
                        (IO_STATUS_BLOCK *)overlapped, buffer, length, &offset);
        if (!NT_ERROR(status) && status != STATUS_PENDING) {
            if (written) {
                *written = overlapped->InternalHigh;
            }
            return TRUE;
        }
        XapiSetLastNTError(status);
        return FALSE;
    } else {
        status = NtWriteFile(file, 0, 0, 0, &io_status, buffer, length, 0);
        if (status == STATUS_PENDING) {
            status = NtWaitForSingleObject(file, 0, 0);
            if (NT_SUCCESS(status)) {
                status = io_status.Status;
            }
        }
        if (NT_SUCCESS(status)) {
            *written = io_status.Information;
            return TRUE;
        }
        if (NT_WARNING(status)) {
            *written = io_status.Information;
        }
        XapiSetLastNTError(status);
        return FALSE;
    }
}

BOOL __stdcall SetEndOfFile(void *file)
{
    NTSTATUS status;
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER position;
    LARGE_INTEGER end;
    LARGE_INTEGER allocation;

    status = NtQueryInformationFile(file, &io_status, &position,
                                    sizeof(position), FilePositionInformation);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    // @hack redundant: end and allocation both copy position
    end = position;
    status = NtSetInformationFile(file, &io_status, &end, sizeof(end),
                                  FileEndOfFileInformation);
    if (NT_SUCCESS(status)) {
        allocation = position;
        status =
            NtSetInformationFile(file, &io_status, &allocation,
                                 sizeof(allocation), FileAllocationInformation);
        if (NT_SUCCESS(status)) {
            return TRUE;
        }
    }
    XapiSetLastNTError(status);
    return FALSE;
}

unsigned long __stdcall SetFilePointer(void *file, long distance,
                                       long *distance_high,
                                       unsigned long method)
{
    NTSTATUS status;
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER position;
    LARGE_INTEGER move;
    FILE_NETWORK_OPEN_INFORMATION information;

    if (distance_high) {
        move.u.HighPart = *distance_high;
        move.u.LowPart = distance;
    } else {
        move.QuadPart = distance;
    }

    switch (method) {
    case FILE_BEGIN:
        position = move;
        break;
    default:
        // @hack spelling: keep the empty statement between the case labels
        ;
    case FILE_CURRENT:
        status =
            NtQueryInformationFile(file, &io_status, &position,
                                   sizeof(position), FilePositionInformation);
        if (!NT_SUCCESS(status)) {
            XapiSetLastNTError(status);
            return INVALID_SET_FILE_POINTER;
        }
        position.QuadPart += move.QuadPart;
        break;
    case FILE_END:
        status = NtQueryInformationFile(file, &io_status, &information,
                                        sizeof(information),
                                        FileNetworkOpenInformation);
        if (!NT_SUCCESS(status)) {
            XapiSetLastNTError(status);
            return INVALID_SET_FILE_POINTER;
        }
        position.QuadPart = information.EndOfFile.QuadPart + move.QuadPart;
        break;
    }

    if (position.QuadPart < 0) {
        SetLastError(ERROR_NEGATIVE_SEEK);
        return INVALID_SET_FILE_POINTER;
    }
    // @hack redundant: the high half's sign bit masked off, though the test
    // above has shown it clear
    if (!distance_high && (position.u.HighPart & LONG_MAX)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_SET_FILE_POINTER;
    }

    status = NtSetInformationFile(file, &io_status, &position, sizeof(position),
                                  FilePositionInformation);
    if (NT_SUCCESS(status)) {
        if (distance_high) {
            *distance_high = position.u.HighPart;
        }
        if (position.u.LowPart == INVALID_SET_FILE_POINTER) {
            SetLastError(ERROR_SUCCESS);
        }
        return position.u.LowPart;
    } else {
        XapiSetLastNTError(status);
        if (distance_high) {
            *distance_high = -1;
        }
        return INVALID_SET_FILE_POINTER;
    }
}

BOOL __stdcall SetFilePointerEx(void *file, LARGE_INTEGER distance,
                                LARGE_INTEGER *new_position,
                                unsigned long method)
{
    NTSTATUS status;
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER position;
    FILE_NETWORK_OPEN_INFORMATION information;

    switch (method) {
    case FILE_BEGIN:
        position = distance;
        break;
    case FILE_END:
        status = NtQueryInformationFile(file, &io_status, &information,
                                        sizeof(information),
                                        FileNetworkOpenInformation);
        if (!NT_SUCCESS(status)) {
            XapiSetLastNTError(status);
            return FALSE;
        }
        position.QuadPart = information.EndOfFile.QuadPart + distance.QuadPart;
        break;
    default:
        // @hack spelling: keep the empty statement as in SetFilePointer
        ;
    case FILE_CURRENT:
        status =
            NtQueryInformationFile(file, &io_status, &position,
                                   sizeof(position), FilePositionInformation);
        if (!NT_SUCCESS(status)) {
            XapiSetLastNTError(status);
            return FALSE;
        }
        position.QuadPart += distance.QuadPart;
        break;
    }

    if (position.QuadPart < 0) {
        SetLastError(ERROR_NEGATIVE_SEEK);
        return FALSE;
    }
    status = NtSetInformationFile(file, &io_status, &position, sizeof(position),
                                  FilePositionInformation);
    if (NT_SUCCESS(status)) {
        if (new_position) {
            *new_position = position;
        }
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

BOOL __stdcall FlushFileBuffers(void *file)
{
    IO_STATUS_BLOCK io_status;
    NTSTATUS status = NtFlushBuffersFile(file, &io_status);
    if (NT_SUCCESS(status)) {
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

BOOL __stdcall GetFileSizeEx(void *file, LARGE_INTEGER *size)
{
    IO_STATUS_BLOCK io_status;
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status;

    status =
        NtQueryInformationFile(file, &io_status, &information,
                               sizeof(information), FileNetworkOpenInformation);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    *size = information.EndOfFile;
    return TRUE;
}

unsigned long __stdcall GetFileSize(void *file, unsigned long *size_high)
{
    LARGE_INTEGER size;

    if (GetFileSizeEx(file, &size)) {
        if (size_high) {
            *size_high = size.u.HighPart;
        }
        if (size.u.LowPart == INVALID_FILE_SIZE) {
            SetLastError(ERROR_SUCCESS);
        }
    } else {
        size.u.LowPart = INVALID_FILE_SIZE;
    }
    return size.u.LowPart;
}
