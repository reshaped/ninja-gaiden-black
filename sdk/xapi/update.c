// check and launch title and dashboard updates, and keep the D: mapping
// across a launch

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/content.h"
#include "xapi/debug.h"
#include "xapi/disk.h"
#include "xapi/image.h"
#include "xapi/init.h"
#include "xapi/reboot.h"
#include "xapi/update/text.inc"

// the size of a buffer for what D: is linked to, in characters
#define LINK_TARGET_SIZE 520

// the data of a title update's content header: the versions it updates
#define UPDATE_VERSION_COUNT 16
typedef struct XapiUpdateBaseVersions {
    unsigned long count; // at most UPDATE_VERSION_COUNT
    unsigned long versions[UPDATE_VERSION_COUNT];
} XapiUpdateBaseVersions;

// the root directory of the dashboard's partition, a backslash at its end
char XapiDashPartition[] = DASH_PARTITION_TEXT;

// the format of a path in a title's update directory: the title's id, then the
// file's path there
char XapiTitleUpdatePath[] = TITLE_UPDATE_PATH_FORMAT_TEXT;

// the object name of Y:
STRING XapiYDrive = {sizeof(DASH_DRIVE_TEXT) - 1, sizeof(DASH_DRIVE_TEXT),
                     DASH_DRIVE_TEXT};

// link Y: to the dashboard's partition, when that holds a volume
HRESULT __stdcall XapipUpdateMountDashPartition(void)
{
    STRING partition;
    STRING target;
    NTSTATUS status;
    HRESULT result = S_OK;

    RtlInitAnsiString(&partition, XapiDashPartition);
    RtlInitAnsiString(&target, XapiDashPartition);
    target.Length--; // the partition, not its root directory
    status = XapiValidateDiskPartition(&partition);
    if (NT_SUCCESS(status)) {
        IoDeleteSymbolicLink(&XapiYDrive);
        status = IoCreateSymbolicLink(&XapiYDrive, &target);
    }
    if (!NT_SUCCESS(status)) {
        result = HRESULT_FROM_WIN32(RtlNtStatusToDosError(status));
    }
    return result;
}

// the bytes read of an executable's header and of its certificate, short of
// each record's last fields
#define XBE_HEADER_SIZE offsetof(XbeHeader, unk_178)
#define XBE_CERTIFICATE_SIZE offsetof(XbeCertificate, original_size)

// read the certificate from the executable at path up to the original_size
// field. skip the magic check. failures return an HRESULT. a short read or a
// certificate address below the image base gives
// HRESULT_FROM_WIN32(ERROR_INVALID_DATA)
HRESULT __stdcall XoUpdateLoadXBEInfo(const char *path,
                                      XbeCertificate *certificate)
{
    XbeHeader header;
    unsigned long count;
    HRESULT result = S_OK;
    void *file =
        CreateFileA(path, GENERIC_READ, 0, 0, OPEN_EXISTING,
                    FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL, 0);

    if (file == INVALID_HANDLE_VALUE) {
        goto failed;
    }
    if (!ReadFile(file, &header, XBE_HEADER_SIZE, &count, 0)) {
        goto failed;
    }
    if (count != XBE_HEADER_SIZE ||
        (unsigned long)header.certificate < header.base_address) {
        goto invalid;
    }
    // @hack spelling: count holds the certificate's offset instead of a local
    // of its own
    count = (unsigned long)header.certificate - header.base_address;
    // @bug logic: SetFilePointer fails with INVALID_SET_FILE_POINTER, not 0.
    // after a failed seek, the certificate is read from just past the header.
    // a seek to 0 counts as a failure, but the last error is still
    // CreateFileA's ERROR_SUCCESS, so S_OK is returned with *certificate
    // unread
    if (!SetFilePointer(file, count, 0, FILE_BEGIN)) {
        goto failed;
    }
    if (!ReadFile(file, certificate, XBE_CERTIFICATE_SIZE, &count, 0)) {
        goto failed;
    }
    if (count == XBE_CERTIFICATE_SIZE) {
        goto done;
    }
invalid:
    SetLastError(ERROR_INVALID_DATA);
failed:
    result = HRESULT_FROM_WIN32(GetLastError());
done:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    return result;
}

// inline version of XapipUpdateGetCurrentDDriveMapping
__forceinline void XapipUpdateGetCurrentDDriveMapping_inline(char *mapping,
                                                             unsigned long size)
{
    OBJECT_ATTRIBUTES attributes;
    STRING target;
    char buffer[LINK_TARGET_SIZE];
    void *link;
    NTSTATUS status;

    *mapping = 0;
    InitializeObjectAttributes(&attributes, &XapiDDrive, OBJ_CASE_INSENSITIVE,
                               0);
    status = NtOpenSymbolicLinkObject(&link, &attributes);
    if (NT_SUCCESS(status)) {
        target.Length = 0;
        target.MaximumLength = sizeof(buffer);
        target.Buffer = buffer;
        status = NtQuerySymbolicLinkObject(link, &target, 0);
        NtClose(link);
        if (NT_SUCCESS(status)) {
            lstrcpynA(mapping, buffer,
                      size < target.Length + 1U ? size : target.Length + 1U);
            return;
        }
    }
    lstrcpynA(mapping, CDROM_DEVICE_TEXT, size);
}

// reboot into the executable at path on D: while preserving the drive mapping.
// type specifies the launch data format. only failures return a Win32 error
unsigned long __stdcall
XoRebootToUpdaterWhilePreservingDDrive(const char *path, unsigned long type,
                                       const void *data)
{
    char mapping[LINK_TARGET_SIZE];

    XapipUpdateGetCurrentDDriveMapping_inline(mapping, sizeof(mapping));
    return XWriteTitleInfoAndRebootA(path + DRIVE_PREFIX_LENGTH, mapping, type,
                                     XeImageHeader()->certificate->title_id,
                                     data);
}

// read the original launch type into *type. copy the launch data unless the
// type is LDT_NONE. return TRUE if the page includes a saved D: mapping and
// point *mapping at that string in the page
BOOL __stdcall XoUpdateGetSavedDataFromLaunchPage(char **mapping,
                                                  unsigned long *type,
                                                  void *data)
{
    LAUNCH_DATA_PAGE *page;
    unsigned char *saved;
    BOOL found = FALSE;

    *type = LDT_NONE;
    *mapping = 0;
    // @hack redundant: only LaunchDataPage can be null. &LaunchDataPage is the
    // address of a kernel export
    if (&LaunchDataPage && LaunchDataPage) {
        page = LaunchDataPage;
        saved = page->Pad;
        // @hack spelling: saved walks the XapiKeptMapping one field at a time
        // to read it, bypassing the record fields
        if (*(unsigned short *)saved & XAPI_MAPPING_KEPT) {
            saved += 2 * sizeof(unsigned short);
            *type = *(unsigned long *)saved;
            saved += sizeof(unsigned long);
            *mapping = (char *)saved;
            found = TRUE;
        } else {
            *type = page->dwLaunchDataType;
        }
    }
    if (*type != LDT_NONE) {
        memcpy(data, page->LaunchData, sizeof(page->LaunchData));
    }
    return found;
}

void __stdcall XapipUpdateGetCurrentDDriveMapping(char *mapping,
                                                  unsigned long size)
{
    XapipUpdateGetCurrentDDriveMapping_inline(mapping, size);
}

void __stdcall XapipUpdateSaveDDriveMappingToLaunchPage(const char *mapping,
                                                        const char *path)
{
    LAUNCH_DATA_PAGE *page = LaunchDataPage;
    unsigned long mapping_size = strlen(mapping) + 1;
    unsigned char *saved;

    if (mapping_size + strlen(path) + offsetof(XapiKeptMapping, mapping) <
        sizeof(page->Pad)) {
        saved = page->Pad;
        // @hack spelling: saved walks the XapiKeptMapping one field at a time
        // to write it, bypassing the record fields
        *(unsigned short *)saved = XAPI_MAPPING_KEPT;
        saved += sizeof(unsigned short);
        *(unsigned short *)saved = (unsigned short)mapping_size;
        saved += sizeof(unsigned short);
        *(unsigned long *)saved = page->dwLaunchDataType;
        saved += sizeof(unsigned long);
        if (page->dwLaunchDataType == LDT_NONE) {
            page->dwLaunchDataType = LDT_TITLE;
        }
        strcpy((char *)saved, mapping);
        strcpy((char *)saved + mapping_size, path);
    }
}

HRESULT __stdcall XapipUpdateDetectAndVerify(const char *name,
                                             unsigned long title_id,
                                             unsigned long version,
                                             unsigned long unused)
{
    XapiContentHeader header;
    XapiUpdateBaseVersions versions;
    OVERLAPPED overlapped;
    XbeCertificate certificate;
    unsigned char context[XC_SHA_CONTEXT_SIZE];
    unsigned char digest[XC_SERVICE_DIGEST_SIZE];
    char path[MAX_PATH];
    unsigned long size;
    unsigned long i;
    void *file = INVALID_HANDLE_VALUE;
    HRESULT result;

    size = sizeof(path);
    if (!BuildUpdateFilePath(CONTENT_META_NAME_TEXT, path, &size)) {
        goto invalid;
    }
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0,
                       0);
    if (file == INVALID_HANDLE_VALUE) {
        goto invalid;
    }
    if (!XapiLoadContentMetadataHeader(file, title_id, TRUE, &header)) {
        goto invalid;
    }
    if (!(header.flags & XAPI_CONTENT_FLAG_UPDATE)) {
        goto invalid;
    }
    memset(&overlapped, 0, sizeof(overlapped));
    overlapped.Offset = header.data_offset;
    if (header.data_size != sizeof(versions)) {
        goto invalid;
    }
    if (!ReadFile(file, &versions, sizeof(versions), &size, &overlapped) ||
        size != sizeof(versions)) {
        goto invalid;
    }
    XcSHAInit(context);
    XcSHAUpdate(context, (unsigned char *)&versions, sizeof(versions));
    XcSHAFinal(context, digest);
    if (memcmp(digest, header.data_digest, sizeof(digest))) {
        goto invalid;
    }
    if (versions.count > UPDATE_VERSION_COUNT) {
        goto invalid;
    }
    for (i = 0; i < versions.count; i++) {
        if (versions.versions[i] == version) {
            break;
        }
    }
    if (i == versions.count) {
        goto invalid;
    }
    size = sizeof(path);
    if (!BuildUpdateFilePath(name, path, &size)) {
        // @bug logic: the invalid label replaces this error with
        // ERROR_INVALID_DATA
        result = HRESULT_FROM_WIN32(GetLastError());
        goto invalid;
    }
    result = XoUpdateLoadXBEInfo(path, &certificate);
    if (SUCCEEDED(result) && certificate.title_id == title_id) {
        goto done;
    }
invalid:
    result = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
done:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    return result;
}

void __stdcall XapipUpdateDashIfNecessary(const void *data)
{
    XbeCertificate certificate;
    unsigned long version;

    XapipUpdateMountDashPartition();
    if (SUCCEEDED(XoUpdateLoadXBEInfo(DASH_UPDATE_PATH_TEXT, &certificate))) {
        version = certificate.version;
        if (FAILED(XoUpdateLoadXBEInfo(DASH_PATH_TEXT, &certificate)) ||
            certificate.version < version ||
            FAILED(XoUpdateLoadXBEInfo(ONLINE_DASH_PATH_TEXT, &certificate)) ||
            certificate.version < version) {
            XoRebootToUpdaterWhilePreservingDDrive(DASH_UPDATE_PATH_TEXT,
                                                   LDT_LAUNCH_DASHBOARD, data);
        }
    }
}

unsigned long __stdcall XapipLaunchNewImageInternal(const char *path,
                                                    const void *data,
                                                    unsigned long flags,
                                                    unsigned long type)
{
    char mapping[LAUNCH_PATH_SIZE];
    char full[LAUNCH_PATH_SIZE];
    const char *launch;
    const char *d_drive;
    BOOL with_d_drive;
    BOOL on_d_drive;
    unsigned long title_id;
    int length;
    NTSTATUS status;
    DebugMonitor *monitor;

    if (!path) {
        return XWriteTitleInfoAndRebootA(
            0, 0, data ? LDT_LAUNCH_DASHBOARD : LDT_NONE,
            XeImageHeader()->certificate->title_id, data);
    }
    title_id = XeImageHeader()->certificate->title_id;
    on_d_drive = FALSE;
    with_d_drive = TRUE;
    XapipUpdateGetCurrentDDriveMapping(mapping, sizeof(mapping));
    if ((path[0] == 'D' || path[0] == 'd') && path[1] == ':' &&
        path[2] == '\\') {
        launch = path + DRIVE_PREFIX_LENGTH;
        path = launch;
        d_drive = mapping;
        on_d_drive = TRUE;
    } else {
        if ((path[0] == 'T' || path[0] == 't') && path[1] == ':' &&
            path[2] == '\\' && path[3] == '$' &&
            (path[4] == 'U' || path[4] == 'u') && path[5] == '\\') {
            path += sizeof(UPDATE_DIRECTORY_TEXT) - 1;
            length = _snprintf(full, sizeof(full), XapiTitleUpdatePath,
                               title_id, path);
        } else if ((flags & XAPI_LAUNCH_ALLOW_DASHBOARD) &&
                   (path[0] == 'Y' || path[0] == 'y') && path[1] == ':' &&
                   path[2] == '\\') {
            path += DRIVE_PREFIX_LENGTH;
            length = _snprintf(full, sizeof(full), PATH_JOIN_FORMAT_TEXT,
                               XapiDashPartition, path);
        } else {
            return ERROR_INVALID_PARAMETER;
        }
        // @bug memory: an exact fit passes this check but leaves full
        // unterminated. XWriteTitleInfoNoReboot then copies additional bytes
        // from the stack
        if (length < 0) {
            return ERROR_INVALID_PARAMETER;
        }
        d_drive = 0;
        launch = full;
        with_d_drive = FALSE;
    }
    status = XWriteTitleInfoNoReboot(launch, d_drive, with_d_drive,
                                     data ? type : LDT_NONE, title_id, data);
    // @bug memory: status isn't tested first. when the page couldn't be
    // allocated, the mapping is written through the null LaunchDataPage
    if (!on_d_drive || data) {
        XapipUpdateSaveDDriveMappingToLaunchPage(mapping, path);
    }
    if (NT_SUCCESS(status)) {
        monitor = KeGetCurrentPrcb()->DebugMonitorData;
        if (monitor) {
            monitor->notify(DEBUG_MONITOR_REBOOT, 0);
        }
        HalReturnToFirmware(HalQuickRebootRoutine);
    }
    return RtlNtStatusToDosError(status);
}

unsigned long __stdcall XapipUpdateRebootIfNecessary(void)
{
    unsigned char data[MAX_LAUNCH_DATA_SIZE];
    char mapping_buffer[LAUNCH_PATH_SIZE];
    char path[LAUNCH_PATH_SIZE];
    char name[LAUNCH_PATH_SIZE];
    STRING target;
    char *mapping;
    unsigned long type;
    unsigned long title_id;
    unsigned long length;
    BOOL saved;

    title_id = XeImageHeader()->certificate->title_id;
    if (title_id == XAPI_DASHBOARD_TITLE_ID) {
        return 0;
    }
    saved = XoUpdateGetSavedDataFromLaunchPage(&mapping, &type, data);
    if (!saved) {
        XapipUpdateGetCurrentDDriveMapping(mapping_buffer,
                                           sizeof(mapping_buffer));
        mapping = mapping_buffer;
    }
    length = strlen(mapping);
    if (XeImageFileName.Length > length &&
        !_strnicmp(XeImageFileName.Buffer, mapping, length)) {
        length++; // the backslash after the mapping
        // @bug memory: nothing bounds the copy by sizeof(name), so a longer
        // name runs over the stack
        strncpy(name, XeImageFileName.Buffer + length,
                XeImageFileName.Length - length);
        name[XeImageFileName.Length - length] = 0;
        if (_snprintf(path, sizeof(path), PATH_JOIN_FORMAT_TEXT,
                      UPDATE_DIRECTORY_TEXT, name) < 0) {
            // @bug logic: D: isn't linked back to the mapping kept
            return 0;
        }
        if (SUCCEEDED(XapipUpdateDetectAndVerify(
                name, title_id, XeImageHeader()->certificate->version, 0))) {
            XapipLaunchNewImageInternal(path, type != LDT_NONE ? data : 0, 0,
                                        type);
        }
    }
    if (saved) {
        target.MaximumLength = target.Length = (unsigned short)strlen(mapping);
        target.Buffer = mapping;
        IoDeleteSymbolicLink(&XapiDDrive);
        IoCreateSymbolicLink(&XapiDDrive, &target);
    }
    return 0;
}
