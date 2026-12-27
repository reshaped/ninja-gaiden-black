// the Z: drive and the table mapping titles to disk cache partitions

#include <stdio.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xbox.h>
#include "xapi/disk.h"
#include "xapi/error.h"
#include "xapi/image.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xapi/utility_drive/text.inc"
#include "xapi/utility_drive/values.inc"

// the bytes of the utility drive's clusters, as the image asks
#define UTILITY_CLUSTER_SIZE                                                   \
    (0x4000 << (XeImageHeader()->init_flags >> XINIT_UTILITY_CLUSTER_SHIFT))

// the first cache partition's number on the disk. the table counts from 0
#define FIRST_CACHE_PARTITION 3

// the table's place on the disk, in bytes, and the marks of a written table
#define CACHE_TABLE_OFFSET 0x800
#define CACHE_TABLE_SIGNATURE 0x97315286
#define CACHE_TABLE_VERSION 2
#define CACHE_TABLE_TERMINATOR 0xaa550000

#define CACHE_TABLE_ENTRIES 41

// a title's claim on a cache partition
typedef struct XapiCachePartitionEntry {
    unsigned long title_id;
    unsigned long partition; // partition number minus FIRST_CACHE_PARTITION
    unsigned long valid; // 0 for an expired claim
} XapiCachePartitionEntry;

// the disk's table of claims, a sector. the latest mounted comes first
typedef struct XapiCachePartitionTable {
    unsigned long signature;
    unsigned long version;
    XapiCachePartitionEntry entries[CACHE_TABLE_ENTRIES];
    unsigned long unk_1f4;
    unsigned long terminator;
    unsigned long unk_1fc;
} XapiCachePartitionTable;

const STRING XapiUtilityDrive = {sizeof(UTILITY_DRIVE_TEXT) - 1,
                                 sizeof(UTILITY_DRIVE_TEXT),
                                 UTILITY_DRIVE_TEXT};

// nothing reads it
const STRING XapiNDrive = {sizeof(UNREAD_DRIVE_TEXT) - 1,
                           sizeof(UNREAD_DRIVE_TEXT), UNREAD_DRIVE_TEXT};

// the whole disk, which holds the table
const STRING XapiCacheDisk = {sizeof(CACHE_DISK_TEXT) - 1,
                              sizeof(CACHE_DISK_TEXT), CACHE_DISK_TEXT};

#define CACHE_ENTRY_NONE 0xffffffff

// the title's entry in the table, or CACHE_ENTRY_NONE before its first mount
unsigned long XapiCacheEntry = CACHE_ENTRY_NONE;

unsigned long unread_4163a4 = UNREAD_WORD_INITIAL;

// choose the title's cache partition and record the claim on disk.
// always_format marks the new claim invalid. without a prior claim, set
// *force_format because the partition may still hold another title's files.
// return the open or read status. write failures are ignored
NTSTATUS XapiSelectCachePartition(BOOL always_format,
                                  unsigned long *partition_out,
                                  BOOL *force_format)
{
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER offset;
    // @hack type: buffer stores the table as bytes, with table and entries
    // pointing into it. one XapiCachePartitionTable local covers all three
    unsigned char buffer[sizeof(XapiCachePartitionTable)];
    XapiCachePartitionTable *table = (XapiCachePartitionTable *)buffer;
    XapiCachePartitionEntry *entries = table->entries;
    void *handle;
    NTSTATUS status;
    unsigned long title_id = XeImageHeader()->certificate->title_id;
    unsigned long dropped;
    unsigned long count;
    unsigned long last;
    unsigned long partition;
    unsigned long i;
    unsigned long j;
    unsigned long k;

    attributes.RootDirectory = 0;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    attributes.ObjectName = (STRING *)&XapiCacheDisk;
    status =
        NtOpenFile(&handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                   &attributes, &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
                   FILE_SYNCHRONOUS_IO_ALERT);
    if (NT_SUCCESS(status)) {
        offset.QuadPart = CACHE_TABLE_OFFSET;
        status = NtReadFile(handle, 0, 0, 0, &io_status, buffer, sizeof(buffer),
                            &offset);
        if (NT_SUCCESS(status)) {
            // @bug memory: only count is capped at CACHE_TABLE_ENTRIES. one
            // extra cache partition lets a new claim overwrite the terminator,
            // so the next mount resets the table. with two or more extra
            // partitions the move extends past the table buffer
            dropped = HalDiskCachePartitionCount - 1;
            if (table->signature != CACHE_TABLE_SIGNATURE ||
                table->terminator != CACHE_TABLE_TERMINATOR ||
                table->version != CACHE_TABLE_VERSION) {
                memset(buffer, 0, sizeof(buffer));
                table->signature = CACHE_TABLE_SIGNATURE;
                table->version = CACHE_TABLE_VERSION;
                table->terminator = CACHE_TABLE_TERMINATOR;
            }
            *force_format = TRUE;
            count = HalDiskCachePartitionCount;
            if (count > CACHE_TABLE_ENTRIES) {
                count = CACHE_TABLE_ENTRIES;
            }
            last = count - 1;
            partition = 0;
            for (i = 0; i < count; i++) {
                if (title_id == entries[i].title_id && entries[i].valid) {
                    partition = entries[i].partition + FIRST_CACHE_PARTITION;
                    dropped = i;
                    *force_format = FALSE;
                    break;
                }
            }
            // a title without a claim takes the highest partition that nobody
            // claims, or else the one mounted longest ago
            if (!partition) {
                for (j = 0; j < count; j++) {
                    for (k = 0; k < count; k++) {
                        if (entries[k].valid && entries[k].partition == j) {
                            break;
                        }
                    }
                    if (k == count) {
                        partition = j + FIRST_CACHE_PARTITION;
                    }
                }
                if (!partition) {
                    partition = entries[last].partition + FIRST_CACHE_PARTITION;
                }
            }
            if (partition >= count + FIRST_CACHE_PARTITION) {
                partition = count + FIRST_CACHE_PARTITION - 1;
            }
            *partition_out = partition;
            // replace the title's previous entry, or the final entry for a new
            // claim. shift intervening entries by one to open the new slot
            XapiCacheEntry = always_format ? last : 0;
            if (XapiCacheEntry < dropped) {
                memmove(&entries[1], &entries[0],
                        dropped * sizeof(XapiCachePartitionEntry));
            } else if (XapiCacheEntry > dropped) {
                memmove(&entries[dropped], &entries[dropped + 1],
                        (last - dropped) * sizeof(XapiCachePartitionEntry));
            }
            entries[XapiCacheEntry].title_id = title_id;
            entries[XapiCacheEntry].partition =
                partition - FIRST_CACHE_PARTITION;
            entries[XapiCacheEntry].valid = !always_format;
            NtWriteFile(handle, 0, 0, 0, &io_status, buffer, sizeof(buffer),
                        &offset);
        }
        NtClose(handle);
    }
    return status;
}

BOOL __stdcall XMountUtilityDrive(BOOL format_clean)
{
    NTSTATUS status;
    BOOL result;
    unsigned long cluster_size;
    char path[MAX_PATH];

    {
        unsigned long partition;
        BOOL force_format;

        status =
            XapiSelectCachePartition(format_clean, &partition, &force_format);
        if (NT_SUCCESS(status)) {
            format_clean = format_clean || force_format;
            cluster_size = UTILITY_CLUSTER_SIZE;
            _snprintf(path, sizeof(path), PARTITION_ROOT_FORMAT_TEXT,
                      partition);
        }
    }
    if (NT_SUCCESS(status)) {
        STRING root;
        STRING volume;

        // the trailing backslash distinguishes the root directory from the
        // partition itself
        RtlInitAnsiString(&root, path);
        RtlInitAnsiString(&volume, path);
        volume.Length--;
        result = TRUE;
        if (format_clean) {
            result = XapiFormatFATVolumeEx(&volume, cluster_size);
        }
        if (result) {
            status = XapiValidateDiskPartitionEx(&root, cluster_size);
            if (!NT_SUCCESS(status) && !format_clean) {
                if (XapiFormatFATVolumeEx(&volume, cluster_size)) {
                    status = XapiValidateDiskPartitionEx(&root, cluster_size);
                }
            }
            if (NT_SUCCESS(status)) {
                status =
                    IoCreateSymbolicLink((STRING *)&XapiUtilityDrive, &volume);
            }
            result = NT_SUCCESS(status);
            if (!result) {
                XapiSetLastNTError(status);
            }
        }
    } else {
        result = FALSE;
        XapiSetLastNTError(status);
    }
    return result;
}

BOOL __stdcall XFormatUtilityDrive(void)
{
    OBJECT_ATTRIBUTES attributes;
    STRING target;
    char buffer[MAX_PATH];
    void *handle;
    unsigned long length;
    NTSTATUS status;

    attributes.RootDirectory = 0;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    attributes.ObjectName = (STRING *)&XapiUtilityDrive;
    status = NtOpenSymbolicLinkObject(&handle, &attributes);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    target.Buffer = buffer;
    target.MaximumLength = sizeof(buffer);
    status = NtQuerySymbolicLinkObject(handle, &target, &length);
    NtClose(handle);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    return XapiFormatFATVolumeEx(&target, UTILITY_CLUSTER_SIZE);
}
