// each loaded section's handle points to its header

#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/error.h"
#include "xapi/image.h"

// a section's header, one of XbeHeader.sections
typedef struct XbeSectionHeader {
    unsigned long flags;
    void *virtual_address; // where the section is loaded
    unsigned long virtual_size; // bytes, in memory
    unsigned long raw_address; // bytes from the file's start
    unsigned long raw_size; // bytes, in the file
    const char *name;
    unsigned long reference_count;
    unsigned short *head_reference_count;
    unsigned short *tail_reference_count;
    unsigned char digest[XC_SERVICE_DIGEST_SIZE];
} XbeSectionHeader;

void *__stdcall XGetSectionHandleA(const char *name)
{
    STRING wanted;
    STRING have;
    XbeSectionHeader *section;
    XbeSectionHeader *end;

    RtlInitAnsiString(&wanted, name);
    section = XeImageHeader()->sections;
    end = section + XeImageHeader()->section_count;
    for (; section < end; section++) {
        RtlInitAnsiString(&have, section->name);
        if (RtlEqualString(&wanted, &have, TRUE)) {
            return section;
        }
    }
    SetLastError(ERROR_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}

void *__stdcall XLoadSectionByHandle(void *handle)
{
    XbeSectionHeader *section = handle;
    NTSTATUS status = XeLoadSection(section);

    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return 0;
    }
    return section->virtual_address;
}

BOOL __stdcall XFreeSectionByHandle(void *handle)
{
    NTSTATUS status = XeUnloadSection(handle);

    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return FALSE;
    }
    return TRUE;
}

unsigned long __stdcall XGetSectionSize(void *handle)
{
    XbeSectionHeader *section = handle;

    return section->virtual_size;
}
