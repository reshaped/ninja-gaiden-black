// the launch data page carries the executable path and arguments across a
// reboot

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <xbox.h>
#include "xapi/debug.h"
#include "xapi/image.h"
#include "xapi/reboot.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "xboxkrnl/types.h"
#include "xapi/launch/text.inc"

unsigned long __stdcall XLaunchNewImageA(const char *path, void *data)
{
    XapiLaunchHook *hook;

    for (hook = XapiLaunchHooksStart; hook < XapiLaunchHooksEnd; hook++) {
        if (*hook) {
            return (*hook)(path, data, XAPI_LAUNCH_UPDATE_DASHBOARD, LDT_TITLE);
        }
    }
    return XapipLaunchNewImageInternal(path, data, 0, LDT_TITLE);
}

NTSTATUS __stdcall
XWriteTitleInfoNoReboot(const char *path, const char *d_drive,
                        BOOL with_d_drive, unsigned long type,
                        unsigned long title_id, const void *data)
{
    LAUNCH_DATA_PAGE *page;
    char *launch_path;
    int length;

    if (!LaunchDataPage) {
        LaunchDataPage = MmAllocateContiguousMemory(PAGE_SIZE);
    }
    page = LaunchDataPage;
    if (!page) {
        return STATUS_NO_MEMORY;
    }
    MmPersistContiguousMemory(page, PAGE_SIZE, TRUE);
    if (!d_drive) {
        d_drive = CDROM_DEVICE_TEXT;
    }
    launch_path = LaunchDataPage->szLaunchPath;
    memset(LaunchDataPage, 0, PAGE_SIZE);
    LaunchDataPage->dwLaunchDataType = type;
    LaunchDataPage->dwTitleId = title_id;
    if (type != LDT_NONE) {
        memcpy(LaunchDataPage->LaunchData, data,
               sizeof(LaunchDataPage->LaunchData));
    }
    length = 0;
    if (path) {
        // @hack redundant: a test of d_drive, which is never null here
        if (d_drive && with_d_drive) {
            // room is kept for the semicolon
            lstrcpynA(launch_path, d_drive,
                      sizeof(LaunchDataPage->szLaunchPath) - 1);
            length = strlen(launch_path);
            launch_path[length++] = ';';
        }
        lstrcpynA(launch_path + length, path,
                  sizeof(LaunchDataPage->szLaunchPath) - length);
    }
    return STATUS_SUCCESS;
}

unsigned long __stdcall XGetLaunchInfo(unsigned long *type, void *data)
{
    LAUNCH_DATA_PAGE *page;

    if (LaunchDataPage &&
        (LaunchDataPage->dwLaunchDataType == LDT_FROM_DASHBOARD ||
         LaunchDataPage->dwLaunchDataType == LDT_FROM_DEBUGGER_CMDLINE ||
         LaunchDataPage->dwTitleId == XeImageHeader()->certificate->title_id)) {
        *type = LaunchDataPage->dwLaunchDataType;
        memcpy(data, LaunchDataPage->LaunchData,
               sizeof(LaunchDataPage->LaunchData));
        page = LaunchDataPage;
        LaunchDataPage = 0;
        MmFreeContiguousMemory(page);
        return ERROR_SUCCESS;
    }
    return ERROR_NOT_FOUND;
}

unsigned long __stdcall XWriteTitleInfoAndRebootA(const char *path,
                                                  const char *d_drive,
                                                  unsigned long type,
                                                  unsigned long title_id,
                                                  const void *data)
{
    DebugMonitor *monitor;
    NTSTATUS status =
        XWriteTitleInfoNoReboot(path, d_drive, TRUE, type, title_id, data);

    if (NT_SUCCESS(status)) {
        monitor = KeGetCurrentPrcb()->DebugMonitorData;
        if (monitor) {
            monitor->notify(DEBUG_MONITOR_REBOOT, 0);
        }
        HalReturnToFirmware(HalQuickRebootRoutine);
    }
    return RtlNtStatusToDosError(status);
}
