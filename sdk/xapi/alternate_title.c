// mount another title's data and saved games on drives W: and X: respectively

#include <stdio.h>
#include <windef.h>
#include <winerror.h>
#include <xbox.h>
#include "xapi/disk.h"
#include "xapi/image.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xapi/alternate_title/text.inc"

// the bit that makes an ASCII letter lower case
#define LOWER_CASE_BIT 0x20

STRING XapiAlternateTitleDriveW = {sizeof(ALTERNATE_TITLE_DATA_DRIVE_TEXT) - 1,
                                   sizeof(ALTERNATE_TITLE_DATA_DRIVE_TEXT),
                                   ALTERNATE_TITLE_DATA_DRIVE_TEXT};

STRING XapiAlternateTitleDriveX = {sizeof(ALTERNATE_USER_DATA_DRIVE_TEXT) - 1,
                                   sizeof(ALTERNATE_USER_DATA_DRIVE_TEXT),
                                   ALTERNATE_USER_DATA_DRIVE_TEXT};

// drive letter of the memory unit mounted as X:, or 0. never read
char XapiMountedMemoryUnit = 0;

// a backslash and the eight hex digits of a title ID
#define TITLE_DIRECTORY_LENGTH 9

unsigned long __stdcall
XMountAlternateTitleA(const char *root, unsigned long title_id, char *drive)
{
    XbeCertificate *certificate = XeImageHeader()->certificate;
    char letter = *root;
    BOOL create = FALSE;
    char upper = letter & ~LOWER_CASE_BIT;
    BOOL memory_unit = upper >= 'F' && upper <= 'M';
    BOOL title_drive = upper == 'T';
    BOOL low_word_all_ones = (title_id & 0xffff) == 0xffff;
    unsigned long i;
    char link_name[MAX_PATH];
    char target_buffer[MAX_PATH];
    char title[TITLE_DIRECTORY_SIZE];
    STRING name;
    STRING target;
    STRING *path;
    OBJECT_ATTRIBUTES attributes;
    void *handle;
    unsigned long length;
    NTSTATUS status;

    for (i = 0; i < XBE_ALTERNATE_TITLE_COUNT; i++) {
        if (!certificate->alternate_title_ids[i]) {
            return ERROR_ACCESS_DENIED;
        }
        if (title_id == certificate->alternate_title_ids[i]) {
            break;
        }
    }
    if (i >= XBE_ALTERNATE_TITLE_COUNT) {
        return ERROR_ACCESS_DENIED;
    }
    // the high word identifies the publisher. a low word of 0xffff marks the
    // publisher's shared directory. only the running title's publisher can get
    // a new shared directory here
    if (low_word_all_ones) {
        if (!title_drive) {
            return ERROR_INVALID_DRIVE;
        }
        if (!((certificate->title_id ^ title_id) & 0xffff0000) &&
            !(XeImageHeader()->init_flags &
              (XINIT_NO_SETUP_HARD_DISK | XINIT_DONT_MODIFY_HARD_DISK))) {
            create = TRUE;
        }
    }
    // a memory unit's letter links to the running title's directory there. the
    // other title's lies beside it
    if (memory_unit) {
        sprintf(link_name, DRIVE_FORMAT_TEXT, letter);
        RtlInitAnsiString(&name, link_name);
        attributes.RootDirectory = 0;
        attributes.Attributes = OBJ_CASE_INSENSITIVE;
        attributes.ObjectName = &name;
        status = NtOpenSymbolicLinkObject(&handle, &attributes);
        if (!NT_SUCCESS(status)) {
            return RtlNtStatusToDosError(status);
        }
        target.Buffer = target_buffer;
        target.MaximumLength = sizeof(target_buffer);
        status = NtQuerySymbolicLinkObject(handle, &target, &length);
        NtClose(handle);
        if (!NT_SUCCESS(status)) {
            return RtlNtStatusToDosError(status);
        }
        if (length < TITLE_DIRECTORY_LENGTH ||
            target_buffer[length - TITLE_DIRECTORY_LENGTH] != '\\') {
            return ERROR_INVALID_DRIVE;
        }
        target.Length -= TITLE_DIRECTORY_LENGTH;
        path = &target;
    } else {
        path = title_drive ? &XapiTitleDataPath : &XapiUserDataPath;
    }
    sprintf(title, TITLE_ID_FORMAT_TEXT, title_id);
    status = XapiMapLetterToDirectory(title_drive ? &XapiAlternateTitleDriveW
                                                  : &XapiAlternateTitleDriveX,
                                      path, title, create, 0, FALSE);
    if (NT_SUCCESS(status)) {
        *drive = title_drive ? 'W' : 'X';
        if (memory_unit) {
            XapiMountedMemoryUnit = upper;
        }
    }
    return RtlNtStatusToDosError(status);
}

unsigned long __stdcall XUnmountAlternateTitleA(char drive)
{
    char link_name[MAX_PATH];
    STRING name;
    NTSTATUS status;

    drive &= ~LOWER_CASE_BIT;
    sprintf(link_name, DRIVE_FORMAT_TEXT, drive);
    RtlInitAnsiString(&name, link_name);
    status = IoDeleteSymbolicLink(&name);
    if (drive == 'X' && NT_SUCCESS(status)) {
        XapiMountedMemoryUnit = 0;
    }
    return RtlNtStatusToDosError(status);
}
