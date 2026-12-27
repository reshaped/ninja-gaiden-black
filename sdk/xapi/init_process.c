// XAPI startup includes volume checks, formatting, drive letter mapping and
// directory cleanup

#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/disk.h"
#include "xapi/error.h"
#include "xapi/image.h"
#include "xapi/init.h"
#include "xapi/meta_names.h"
#include "xapi/reboot.h"
#include "xapi/rtl_heap.h"
#include "xapi/init_process/text.inc"

// the header of a FATX volume, at the start of its partition
typedef struct FatxVolumeHeader {
    unsigned long Signature; // FATX_SIGNATURE
    unsigned long SerialNumber;
    unsigned long SectorsPerCluster;
    unsigned long RootDirFirstCluster;
    unsigned short VolumeName;
} FatxVolumeHeader;

const XapiMetaNames init_meta_names = {
#include "xapi/init_process/init_meta_names.inc"
};

STRING XapiDDrive = {sizeof(D_DRIVE_TEXT) - 1, sizeof(D_DRIVE_TEXT),
                     D_DRIVE_TEXT};

// the DVD drive, which D: is linked to
STRING XapiCdRom = {sizeof(CDROM_DEVICE_TEXT) - 1, sizeof(CDROM_DEVICE_TEXT),
                    CDROM_DEVICE_TEXT};

// the partition of XapiTitleDataPath and XapiUserDataPath
STRING XapiTitleDataPartition = {sizeof(TITLE_DATA_PARTITION_TEXT) - 1,
                                 sizeof(TITLE_DATA_PARTITION_TEXT),
                                 TITLE_DATA_PARTITION_TEXT};

// the object name of T:, the title's data
STRING XapiTDrive = {sizeof(TITLE_DATA_DRIVE_TEXT) - 1,
                     sizeof(TITLE_DATA_DRIVE_TEXT), TITLE_DATA_DRIVE_TEXT};

STRING XapiTitleDataPath = {sizeof(TITLE_DATA_PATH_TEXT) - 1,
                            sizeof(TITLE_DATA_PATH_TEXT), TITLE_DATA_PATH_TEXT};

// the object name of U:, the title's saves
STRING XapiUDrive = {sizeof(USER_DATA_DRIVE_TEXT) - 1,
                     sizeof(USER_DATA_DRIVE_TEXT), USER_DATA_DRIVE_TEXT};

STRING XapiUserDataPath = {sizeof(USER_DATA_PATH_TEXT) - 1,
                           sizeof(USER_DATA_PATH_TEXT), USER_DATA_PATH_TEXT};

void *XapiProcessHeap;

NTSTATUS __stdcall XapiValidateDiskPartitionEx(STRING *partition,
                                               unsigned long bytes_per_cluster)
{
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    FILE_FS_SIZE_INFORMATION size;
    void *handle;
    NTSTATUS status;

    InitializeObjectAttributes(&attributes, partition, OBJ_CASE_INSENSITIVE, 0);
    status = NtOpenFile(&handle, SYNCHRONIZE | FILE_LIST_DIRECTORY, &attributes,
                        &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_OPEN_FOR_FREE_SPACE_QUERY |
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_DIRECTORY_FILE);
    if (NT_SUCCESS(status)) {
        status = NtQueryVolumeInformationFile(
            handle, &io_status, &size, sizeof(size), FileFsSizeInformation);
        NtClose(handle);
        if (NT_SUCCESS(status) &&
            size.BytesPerSector * size.SectorsPerAllocationUnit !=
                bytes_per_cluster) {
            status = STATUS_UNRECOGNIZED_VOLUME;
        }
    }
    return status;
}

// append name to the directory in path, open the file and restore the original
// directory string. path holds path_size characters. write section only if the
// file is new or empty. return the file operation status. failure to load the
// section is ignored
NTSTATUS __stdcall XapiCopySectionToFile(void *section, char *path,
                                         int path_size, const char *name)
{
    OBJECT_ATTRIBUTES attributes;
    STRING file_name;
    IO_STATUS_BLOCK io_status;
    FILE_NETWORK_OPEN_INFORMATION information;
    void *file;
    void *data;
    char *end;
    NTSTATUS status;
    int length = strlen(path);

    end = path + length;
    lstrcpynA(end, name, path_size - length);
    RtlInitAnsiString(&file_name, path);
    InitializeObjectAttributes(&attributes, &file_name, OBJ_CASE_INSENSITIVE,
                               0);
    status = NtCreateFile(&file, GENERIC_WRITE | SYNCHRONIZE, &attributes,
                          &io_status, 0, FILE_ATTRIBUTE_SYSTEM, FILE_SHARE_READ,
                          FILE_OPEN_IF,
                          FILE_WRITE_THROUGH | FILE_SYNCHRONOUS_IO_NONALERT);
    *end = 0;
    if (NT_SUCCESS(status)) {
        status = NtQueryInformationFile(file, &io_status, &information,
                                        sizeof(information),
                                        FileNetworkOpenInformation);
        if (NT_SUCCESS(status) && information.EndOfFile.u.LowPart == 0 &&
            information.EndOfFile.u.HighPart == 0) {
            data = XLoadSectionByHandle(section);
            if (data) {
                status = NtWriteFile(file, 0, 0, 0, &io_status, data,
                                     XGetSectionSize(section), 0);
                XFreeSectionByHandle(section);
            }
        }
        NtClose(file);
    } else if (status == STATUS_OBJECT_NAME_COLLISION) {
        status = STATUS_SUCCESS;
    }
    return status;
}

// the size of a buffer for the text of a title's metadata, in characters
#define TITLE_META_TEXT_CHARS 0x8e

NTSTATUS __stdcall XapiMapLetterToDirectory(STRING *drive, STRING *root,
                                            const char *title, BOOL create,
                                            const WCHAR *title_name, BOOL touch)
{
    OBJECT_ATTRIBUTES attributes;
    STRING directory;
    STRING file_name;
    IO_STATUS_BLOCK io_status;
    char path[MAX_PATH];
    WCHAR text[TITLE_META_TEXT_CHARS];
    void *handle;
    void *data;
    NTSTATUS status;

    InitializeObjectAttributes(&attributes, root, OBJ_CASE_INSENSITIVE, 0);
    status = NtCreateFile(
        &handle, SYNCHRONIZE | FILE_LIST_DIRECTORY, &attributes, &io_status, 0,
        FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN_IF,
        FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT |
            FILE_DIRECTORY_FILE);
    if (NT_SUCCESS(status)) {
        NtClose(handle);
    } else if (status == STATUS_NOT_A_DIRECTORY) {
        status = STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(status)) {
        goto done;
    }

    strcpy(path, root->Buffer);
    if (path[root->Length - 1] != '\\') {
        path[root->Length] = '\\';
    } else {
        root->Length--;
    }
    strcpy(&path[root->Length + 1], title);
    RtlInitAnsiString(&directory, path);
    InitializeObjectAttributes(&attributes, &directory, OBJ_CASE_INSENSITIVE,
                               0);
    status = NtCreateFile(
        &handle, FILE_GENERIC_WRITE | FILE_LIST_DIRECTORY, &attributes,
        &io_status, 0, FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE, create ? FILE_OPEN_IF : FILE_OPEN,
        FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT |
            FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(status)) {
        goto done;
    }

    if (touch) {
        FILE_BASIC_INFORMATION basic;

        memset(&basic, 0, sizeof(basic));
        KeQuerySystemTime(&basic.LastWriteTime);
        NtSetInformationFile(handle, &io_status, &basic, sizeof(basic),
                             FileBasicInformation);
    }

    if (title_name) {
        void *meta;
        void *title_image;
        void *save_image;

        meta = XGetSectionHandleA(TITLE_META_SECTION_TEXT);
        title_image = XGetSectionHandleA(TITLE_IMAGE_SECTION_TEXT);
        save_image = XGetSectionHandleA(SAVE_IMAGE_SECTION_TEXT);
        // the title's metadata is written as XapiCopySectionToFile writes a
        // section, except that title_name stands in for one that is missing or
        // won't load
        if (meta != INVALID_HANDLE_VALUE || *title_name) {
            FILE_NETWORK_OPEN_INFORMATION information;
            void *file;
            char *end;
            int length;

            length = strlen(path);
            end = path + length;
            lstrcpynA(end, init_meta_names.title_meta_name,
                      sizeof(path) - length);
            RtlInitAnsiString(&file_name, path);
            InitializeObjectAttributes(&attributes, &file_name,
                                       OBJ_CASE_INSENSITIVE, 0);
            status = NtCreateFile(
                &file, GENERIC_WRITE | SYNCHRONIZE, &attributes, &io_status, 0,
                FILE_ATTRIBUTE_SYSTEM, FILE_SHARE_READ, FILE_OPEN_IF,
                FILE_WRITE_THROUGH | FILE_SYNCHRONOUS_IO_NONALERT);
            *end = 0;
            if (NT_SUCCESS(status)) {
                status = NtQueryInformationFile(file, &io_status, &information,
                                                sizeof(information),
                                                FileNetworkOpenInformation);
                if (NT_SUCCESS(status) &&
                    information.EndOfFile.u.LowPart == 0 &&
                    information.EndOfFile.u.HighPart == 0) {
                    if (meta != INVALID_HANDLE_VALUE &&
                        (data = XLoadSectionByHandle(meta)) != 0) {
                        status = NtWriteFile(file, 0, 0, 0, &io_status, data,
                                             XGetSectionSize(meta), 0);
                        XFreeSectionByHandle(meta);
                    } else {
                        length =
                            sizeof(WCHAR) *
                            _snwprintf(text, sizeof(text) / sizeof(text[0]),
                                       META_LINE_FORMAT_TEXT, UNICODE_SIGNATURE,
                                       init_meta_names.title_name_key, '=',
                                       title_name, init_meta_names.line_end);
                        status = NtWriteFile(file, 0, 0, 0, &io_status, text,
                                             length, 0);
                    }
                }
                NtClose(file);
            } else if (status == STATUS_OBJECT_NAME_COLLISION) {
                status = STATUS_SUCCESS;
            }
        }
        if (NT_SUCCESS(status) && title_image != INVALID_HANDLE_VALUE) {
            status = XapiCopySectionToFile(title_image, path, sizeof(path),
                                           init_meta_names.title_image_name);
        }
        if (NT_SUCCESS(status) && save_image != INVALID_HANDLE_VALUE) {
            status = XapiCopySectionToFile(save_image, path, sizeof(path),
                                           init_meta_names.save_image_name);
        }
    }
    NtClose(handle);
    if (NT_SUCCESS(status)) {
        status = IoCreateSymbolicLink(drive, &directory);
    }
done:
    return status;
}

// link T: to this title's data directory and U: to its save directory. create
// missing directories and install metadata and images in the save directory.
// return the first failure status
NTSTATUS __stdcall XapiSetupPerTitleDriveLetters(unsigned long title_id,
                                                 const WCHAR *title_name)
{
    char title[TITLE_DIRECTORY_SIZE];
    NTSTATUS status;

    sprintf(title, TITLE_ID_FORMAT_TEXT, title_id);
    status = XapiMapLetterToDirectory(&XapiTDrive, &XapiTitleDataPath, title,
                                      TRUE, 0, FALSE);
    if (NT_SUCCESS(status)) {
        status = XapiMapLetterToDirectory(&XapiUDrive, &XapiUserDataPath, title,
                                          TRUE, title_name, FALSE);
    }
    return status;
}

void __stdcall XapiBootToDash(unsigned long reason, unsigned long parameter_1,
                              unsigned long parameter_2)
{
    LD_LAUNCH_DASHBOARD launch;

    if (XeImageHeader()->certificate->title_id != XAPI_DASHBOARD_TITLE_ID) {
        memset(&launch, 0, sizeof(launch));
        launch.dwReason = reason;
        // @hack redundant: dwContext cleared again after the memset
        launch.dwContext = 0;
        launch.dwParameter1 = parameter_1;
        launch.dwParameter2 = parameter_2;
        XLaunchNewImageA(0, &launch);
    } else {
        HalReturnToFirmware(HalFatalErrorRebootRoutine);
    }
}

#define PARTITION_CLUSTER_SIZE 0x4000

NTSTATUS __stdcall XapiValidateDiskPartition(STRING *partition)
{
    return XapiValidateDiskPartitionEx(partition, PARTITION_CLUSTER_SIZE);
}

// the blocks the dashboard asks the player to free on T:'s partition when the
// title's directories don't fit
#define TITLE_DIRECTORIES_BLOCKS 16

void __stdcall XapiInitProcess(void)
{
    RTL_HEAP_PARAMETERS parameters;
    LAUNCH_DATA_PAGE *page = 0;
    unsigned long reason;
    unsigned long mount_utility;
    unsigned long parameter_1;
    unsigned long parameter_2 = 0;
    unsigned long rating;
    NTSTATUS status;
    XapiKeptMapping *kept;

    HalRegisterShutdownNotification(&XapiShutdownNotificationRegistration,
                                    TRUE);
    XapiInitAutoPowerDown();
    memset(&parameters, 0, sizeof(parameters));
    parameters.Length = sizeof(parameters);
    XapiProcessHeap =
        RtlCreateHeap(HEAP_GROWABLE, 0, XeImageHeader()->heap_reserve,
                      XeImageHeader()->heap_commit, 0, &parameters);
    if (!XapiProcessHeap) {
        reason = XLD_LAUNCH_DASHBOARD_ERROR;
        parameter_1 = XLD_ERROR_INVALID_XBE;
        goto boot;
    }
    if (!(XeImageHeader()->init_flags & XINIT_NO_SETUP_HARD_DISK) &&
        !NT_SUCCESS(XapiValidateDiskPartition(&XapiTitleDataPartition))) {
        reason = XLD_LAUNCH_DASHBOARD_ERROR;
        parameter_1 = XLD_ERROR_INVALID_HARD_DISK;
        goto boot;
    }
    if (!(XboxHardwareInfo.Flags & XBOX_HW_FLAG_ARCADE)) {
        status = IoCreateSymbolicLink(&XapiDDrive, &XapiCdRom);
        if (!NT_SUCCESS(status) && status != STATUS_OBJECT_NAME_COLLISION) {
            reason = XLD_LAUNCH_DASHBOARD_ERROR;
            parameter_1 = XLD_ERROR_INVALID_XBE;
            goto boot;
        }
    }
    if (!(XeImageHeader()->init_flags &
          (XINIT_NO_SETUP_HARD_DISK | XINIT_DONT_MODIFY_HARD_DISK))) {
        status = XapiSetupPerTitleDriveLetters(
            XeImageHeader()->certificate->title_id,
            XeImageHeader()->certificate->title_name);
        if (!NT_SUCCESS(status)) {
            if (status == STATUS_DISK_FULL) {
                reason = XLD_LAUNCH_DASHBOARD_MEMORY;
                parameter_1 = 'T';
                parameter_2 = TITLE_DIRECTORIES_BLOCKS;
                goto boot;
            }
            reason = XLD_LAUNCH_DASHBOARD_ERROR;
            parameter_1 = XLD_ERROR_INVALID_HARD_DISK;
            goto boot;
        }
    }
    mount_utility = XeImageHeader()->init_flags & XINIT_MOUNT_UTILITY_DRIVE;
    if (!(XeImageHeader()->init_flags & XINIT_NO_SETUP_HARD_DISK) &&
        mount_utility) {
        if (!XMountUtilityDrive(XeImageHeader()->init_flags &
                                XINIT_FORMAT_UTILITY_DRIVE)) {
            XapiBootToDash(XLD_LAUNCH_DASHBOARD_ERROR,
                           XLD_ERROR_INVALID_HARD_DISK, 0);
        }
    }
    rating = XeImageHeader()->certificate->game_ratings;
    if (rating < XGetParentalControlSetting()) {
        reason = XLD_LAUNCH_DASHBOARD_ERROR;
        parameter_1 = XLD_ERROR_XBE_PARENTAL_CONTROL;
        parameter_2 = rating;
        goto boot;
    }
    // @hack redundant: only LaunchDataPage can be null. &LaunchDataPage is the
    // address of a kernel export
    if (&LaunchDataPage && LaunchDataPage) {
        page = LaunchDataPage;
        kept = (XapiKeptMapping *)page->Pad;
        if (kept->flags & XAPI_MAPPING_KEPT) {
            page->dwLaunchDataType = kept->launch_data_type;
        }
    }
    XapipUpdateRebootIfNecessary();
    // a page that carried only the mapping has done its work
    if (page && page->dwLaunchDataType == LDT_NONE) {
        LaunchDataPage = 0;
        MmFreeContiguousMemory(page);
    }
    reason = 0;
boot:
    if (reason) {
        XapiBootToDash(reason, parameter_1, parameter_2);
    }
}

// FatxVolumeHeader.Signature, "FATX" in the file
#define FATX_SIGNATURE 'XTAF'

// minimum reserved bytes before the table. the volume header comes first
#define FATX_RESERVED_SIZE 0x1000

// smaller tables use 16-bit entries. at this limit and above, entries are 32
// bits
#define FATX16_ENTRIES_LIMIT 0xfff0

// the root directory's cluster, the volume's first
#define FATX_ROOT_CLUSTER 1

// values for table entry 0, which belongs to no cluster, and for the last entry
// in a chain
#define FATX16_MEDIA 0xfff8
#define FATX16_CHAIN_END 0xffff
#define FATX32_MEDIA 0xfffffff8
#define FATX32_CHAIN_END 0xffffffff

BOOL __stdcall XapiFormatFATVolumeEx(STRING *volume,
                                     unsigned long bytes_per_cluster)
{
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    DISK_GEOMETRY geometry;
    PARTITION_INFORMATION partition;
    LARGE_INTEGER offset;
    LARGE_INTEGER now;
    unsigned __int64 length;
    FatxVolumeHeader *header;
    unsigned char *buffer;
    unsigned long write_size;
    unsigned long reserved;
    unsigned long table_size;
    unsigned long left;
    unsigned long entries;
    unsigned long sector_shift;
    BOOLEAN fatx16;
    void *handle;
    NTSTATUS status;

    InitializeObjectAttributes(&attributes, volume, OBJ_CASE_INSENSITIVE, 0);
    status =
        NtOpenFile(&handle, SYNCHRONIZE | FILE_READ_DATA | FILE_WRITE_DATA,
                   &attributes, &io_status, 0,
                   FILE_SYNCHRONOUS_IO_ALERT | FILE_NO_INTERMEDIATE_BUFFERING);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    status = NtDeviceIoControlFile(handle, 0, 0, 0, &io_status,
                                   IOCTL_DISK_GET_DRIVE_GEOMETRY, 0, 0,
                                   &geometry, sizeof(geometry));
    if (!NT_SUCCESS(status)) {
        NtClose(handle);
        XapiSetLastNTError(status);
        return FALSE;
    }
    // @hack type: the index goes through unsigned char. the char from
    // RtlFindFirstSetRightMember is enough
    sector_shift =
        (unsigned char)RtlFindFirstSetRightMember(geometry.BytesPerSector);
    status = NtDeviceIoControlFile(handle, 0, 0, 0, &io_status,
                                   IOCTL_DISK_GET_PARTITION_INFO, 0, 0,
                                   &partition, sizeof(partition));
    if (!NT_SUCCESS(status)) {
        NtClose(handle);
        XapiSetLastNTError(status);
        return FALSE;
    }

    // each loop subtracts write_size until the remainder is zero. the reserved
    // area, table and root directory cluster must each span a whole number of
    // writes
    write_size = (geometry.BytesPerSector + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (bytes_per_cluster < write_size) {
        bytes_per_cluster = write_size;
    }
    reserved = FATX_RESERVED_SIZE;
    if (write_size > FATX_RESERVED_SIZE) {
        reserved = write_size;
    }
    length = partition.PartitionLength.QuadPart;
    if (reserved >= length) {
        NtClose(handle);
        SetLastError(ERROR_DISK_FULL);
        return FALSE;
    }
    // @hack type: the division reads signed PartitionLength although length
    // holds an unsigned copy
    entries = (unsigned long)(partition.PartitionLength.QuadPart /
                              bytes_per_cluster) +
              1;
    if (entries < FATX16_ENTRIES_LIMIT) {
        table_size = entries * sizeof(unsigned short);
        fatx16 = TRUE;
    } else {
        table_size = entries * sizeof(unsigned long);
        fatx16 = FALSE;
    }
    table_size = (table_size + write_size - 1) & ~(write_size - 1);
    length -= reserved;
    if (table_size > length) {
        NtClose(handle);
        SetLastError(ERROR_DISK_FULL);
        return FALSE;
    }
    length -= table_size;
    if (bytes_per_cluster > length) {
        NtClose(handle);
        SetLastError(ERROR_DISK_FULL);
        return FALSE;
    }

    buffer = XMemAllocDefault(write_size, XAPI_ALLOC_ATTRIBUTES);
    if (!buffer) {
        NtClose(handle);
        XapiSetLastNTError(STATUS_INSUFFICIENT_RESOURCES);
        return FALSE;
    }
    memset(buffer, 0xff, write_size);
    header = (FatxVolumeHeader *)buffer;
    header->Signature = FATX_SIGNATURE;
    header->RootDirFirstCluster = FATX_ROOT_CLUSTER;
    // @bug arithmetic: only the low byte of the count of sectors is kept, so
    // a cluster of 128 KB on sectors of 512 bytes is recorded as 0
    header->SectorsPerCluster =
        (unsigned char)(bytes_per_cluster >> sector_shift);
    header->VolumeName = 0;
    KeQuerySystemTime(&now);
    header->SerialNumber = now.u.LowPart;

    // the header, and 0xff through the rest of the reserved bytes
    offset.QuadPart = 0;
    left = reserved;
    do {
        status = NtWriteFile(handle, 0, 0, 0, &io_status, buffer, write_size,
                             &offset);
        if (!NT_SUCCESS(status)) {
            XMemFreeDefault(buffer, XAPI_ALLOC_ATTRIBUTES);
            goto dismount;
        }
        memset(buffer, 0, write_size);
        offset.QuadPart += write_size;
        left -= write_size;
    } while (left);

    // the table, whose other entries are 0, for free clusters
    // @hack redundant: a second memset of buffer, which the loop has cleared
    memset(buffer, 0, write_size);
    offset.QuadPart = reserved;
    left = table_size;
    if (fatx16) {
        ((unsigned short *)buffer)[0] = FATX16_MEDIA;
        ((unsigned short *)buffer)[FATX_ROOT_CLUSTER] = FATX16_CHAIN_END;
    } else {
        ((unsigned long *)buffer)[0] = FATX32_MEDIA;
        ((unsigned long *)buffer)[FATX_ROOT_CLUSTER] = FATX32_CHAIN_END;
    }
    do {
        status = NtWriteFile(handle, 0, 0, 0, &io_status, buffer, write_size,
                             &offset);
        if (!NT_SUCCESS(status)) {
            goto free;
        }
        memset(buffer, 0, 2 * sizeof(unsigned long));
        offset.QuadPart += write_size;
        left -= write_size;
    } while (left);

    // the root directory, empty
    memset(buffer, 0xff, write_size);
    left = bytes_per_cluster;
    do {
        status = NtWriteFile(handle, 0, 0, 0, &io_status, buffer, write_size,
                             &offset);
        if (!NT_SUCCESS(status)) {
            break;
        }
        offset.QuadPart += write_size;
        left -= write_size;
    } while (left);

free:
    XMemFreeDefault(buffer, XAPI_ALLOC_ATTRIBUTES);
dismount:
    NtFsControlFile(handle, 0, 0, 0, &io_status, FSCTL_DISMOUNT_VOLUME, 0, 0, 0,
                    0);
    NtClose(handle);
    if (NT_SUCCESS(status)) {
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

// the attributes an entry keeps as it is made writable to be deleted
#define DELETE_KEPT_ATTRIBUTES 0x3126

// the bytes of a record that a query may fill, which leave room for the null
// put after the name
#define DIRECTORY_QUERY_LENGTH (sizeof(FILE_DIRECTORY_INFORMATION) - 2)

// delete everything in directory, an open handle, and then the directory. the
// nested calls share information, a buffer for one entry. it returns what
// XapiNukeDirectory does
NTSTATUS __stdcall
XapiNukeDirectoryFromHandle(void *directory,
                            FILE_DIRECTORY_INFORMATION *information)
{
    OBJECT_ATTRIBUTES attributes;
    STRING name;
    IO_STATUS_BLOCK io_status;
    FILE_BASIC_INFORMATION basic;
    FILE_DISPOSITION_INFORMATION disposition;
    BOOLEAN restart = TRUE;
    BOOLEAN is_directory;
    void *handle;
    NTSTATUS status;

    do {
        status = NtQueryDirectoryFile(directory, 0, 0, 0, &io_status,
                                      information, DIRECTORY_QUERY_LENGTH,
                                      FileDirectoryInformation, 0, restart);
        restart = FALSE;
        if (!NT_SUCCESS(status)) {
            break;
        }
        is_directory =
            (information->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        information->FileName[information->FileNameLength] = 0;
        RtlInitAnsiString(&name, information->FileName);
        InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE,
                                   directory);
        status = NtOpenFile(
            &handle,
            (is_directory ? FILE_LIST_DIRECTORY : 0) | SYNCHRONIZE | DELETE |
                FILE_WRITE_ATTRIBUTES,
            &attributes, &io_status,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            (is_directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE) |
                FILE_OPEN_FOR_BACKUP_INTENT);
        if (!NT_SUCCESS(status)) {
            break;
        }
        if (is_directory) {
            XapiNukeDirectoryFromHandle(handle, information);
        } else {
            if (information->FileAttributes & FILE_ATTRIBUTE_READONLY) {
                memset(&basic, 0, sizeof(basic));
                basic.FileAttributes =
                    (information->FileAttributes & DELETE_KEPT_ATTRIBUTES) |
                    FILE_ATTRIBUTE_NORMAL;
                status =
                    NtSetInformationFile(handle, &io_status, &basic,
                                         sizeof(basic), FileBasicInformation);
            }
            if (NT_SUCCESS(status)) {
                disposition.DeleteFile = TRUE;
                status = NtSetInformationFile(handle, &io_status, &disposition,
                                              sizeof(disposition),
                                              FileDispositionInformation);
            }
        }
        NtClose(handle);
    } while (NT_SUCCESS(status));

    if (status == STATUS_NO_MORE_FILES || status == STATUS_NO_SUCH_FILE) {
        memset(&basic, 0, sizeof(basic));
        // @bug logic: information describes the last child read. copying its
        // attributes to the directory leaves them in place if deletion fails
        //
        // @bug uninitialized: an empty directory leaves information unset
        basic.FileAttributes =
            (information->FileAttributes & DELETE_KEPT_ATTRIBUTES) |
            FILE_ATTRIBUTE_NORMAL;
        NtSetInformationFile(directory, &io_status, &basic, sizeof(basic),
                             FileBasicInformation);
        disposition.DeleteFile = TRUE;
        status = NtSetInformationFile(directory, &io_status, &disposition,
                                      sizeof(disposition),
                                      FileDispositionInformation);
    }
    return status;
}

NTSTATUS __stdcall XapiNukeDirectory(const char *path, void *root)
{
    STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    FILE_DIRECTORY_INFORMATION information;
    void *handle;
    NTSTATUS status;

    RtlInitAnsiString(&name, path);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, root);
    status = NtOpenFile(
        &handle,
        SYNCHRONIZE | DELETE | FILE_WRITE_ATTRIBUTES | FILE_LIST_DIRECTORY,
        &attributes, &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT |
            FILE_DIRECTORY_FILE);
    if (NT_SUCCESS(status)) {
        status = XapiNukeDirectoryFromHandle(handle, &information);
        NtClose(handle);
    }
    return status;
}
