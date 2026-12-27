// launch data and reboot hook for the dashboard and title updates
#ifndef XONLINE_LAUNCH_H
#define XONLINE_LAUNCH_H

#include <xbox.h>
#include <xonline.h>

// XoLaunchData.reason where a launch hands the dashboard an XoDashLogonInfo
#define XO_DASH_REASON_LOGON_INFO 8

#define XO_DASH_LOGON_INFO_TYPE 0x4c
#define XO_DASH_LOGON_INFO_VERSION 1
#define XO_DASH_SERVICES 16

// who is logged on, and to what. it is all zeros without a logon
struct XoDashLogonInfo {
    BYTE type; // XO_DASH_LOGON_INFO_TYPE
    BYTE version; // XO_DASH_LOGON_INFO_VERSION
    WORD size; // sizeof(XoDashLogonInfo)
    XONLINE_USER users[XONLINE_MAX_LOGON_USERS];
    // requested service IDs excluding XO_SERVICE_PRESENCE and 0xe. unused slots
    // hold zero. xo_launch_hook moves services[12] to the last slot, so a zero
    // can precede a valid ID
    DWORD services[XO_DASH_SERVICES];
};

// LAUNCH_DATA's bytes, as the library fills them
struct XoLaunchData {
    DWORD reason;
    DWORD context;
    DWORD parameter_1;
    DWORD parameter_2;
    union {
        DWORD title_id; // the title an update is for
        // the offset of the XoDashLogonInfo in this record, or 0 for none
        DWORD logon_info_offset;
    };
    BOOL has_data; // data is the title's own, for its update
    // the running title's version. an update must list it to be used
    DWORD title_version;
    BYTE data[MAX_LAUNCH_DATA_SIZE - 0x1c];
};

// the XoDashLogonInfo goes at the end of the launch data
#define XO_DASH_LOGON_OFFSET (sizeof(XoLaunchData) - sizeof(XoDashLogonInfo))

// XAPI calls this hook to close library tasks and reboot into path. optional
// data supplies launch data of the specified type. only failure returns, with a
// Win32 error. if launch page allocation fails, the hook faults except for a
// null path or a D: path without data.
//
// accepted paths begin with D:\, T:\$U\ for a title update or Y:\ with
// XAPI_LAUNCH_ALLOW_DASHBOARD. invalid paths and overlong T: or Y: paths return
// ERROR_INVALID_PARAMETER. long D: paths are truncated.
//
// a null path launches the dashboard using LDT_LAUNCH_DASHBOARD regardless of
// type. the hook can rewrite data. if the dashboard launch fails, the closed
// tasks leave dangling handles
DWORD __stdcall xo_launch_hook(const char *path, XoLaunchData *data,
                               DWORD flags, DWORD type);

#endif
