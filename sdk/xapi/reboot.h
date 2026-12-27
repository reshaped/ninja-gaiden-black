// XLaunchNewImageA passes data across a reboot. launch hooks can redirect
// control to title or dashboard updates
#ifndef XAPI_REBOOT_H
#define XAPI_REBOOT_H
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

// a launch stores the D: link target in the page Pad so the title started by
// the reboot can restore the link
typedef struct XapiKeptMapping {
    unsigned short flags; // XAPI_MAPPING_KEPT, or 0 when nothing is kept
    unsigned short mapping_size; // characters including the terminator
    // original dwLaunchDataType. saving the mapping changes LDT_NONE to
    // LDT_TITLE on the page
    unsigned long launch_data_type;
    char mapping[1]; // original D: target followed by the launch path
} XapiKeptMapping;

#define XAPI_MAPPING_KEPT 0x1

// character capacity of the launch path and D: mapping buffers
#define LAUNCH_PATH_SIZE 360
// length of the drive letter, colon and backslash
#define DRIVE_PREFIX_LENGTH 3

// only launch hooks honor the request to update the dashboard first
#define XAPI_LAUNCH_UPDATE_DASHBOARD 0x1
#define XAPI_LAUNCH_ALLOW_DASHBOARD 0x2 // path may lie on Y:

// XLaunchNewImageA delegates the launch to the hook and returns its result.
// type identifies the LDT_* format of data
typedef unsigned long(__stdcall *XapiLaunchHook)(const char *path, void *data,
                                                 unsigned long flags,
                                                 unsigned long type);

#ifdef __cplusplus
extern "C" {
#endif

// the linker gathers the launch hooks between these two, which hold null.
// XLaunchNewImageA calls only the first hook
extern XapiLaunchHook XapiLaunchHooksStart[1];
extern XapiLaunchHook XapiLaunchHooksEnd[1];

// data in the calls below is MAX_LAUNCH_DATA_SIZE bytes, whatever its type

// prepare the launch page for the next reboot. truncate path to fit or leave it
// empty for a null path. with_d_drive prefixes the path with d_drive and a
// semicolon, defaulting to the DVD drive. data may be null only for LDT_NONE.
// failure to allocate a page returns STATUS_NO_MEMORY without writing
NTSTATUS __stdcall
XWriteTitleInfoNoReboot(const char *path, const char *d_drive,
                        BOOL with_d_drive, unsigned long type,
                        unsigned long title_id, const void *data);
// write the launch page with d_drive before path and reboot. only failures
// return, with a Win32 error
unsigned long __stdcall XWriteTitleInfoAndRebootA(const char *path,
                                                  const char *d_drive,
                                                  unsigned long type,
                                                  unsigned long title_id,
                                                  const void *data);

// launch an executable on D:, in the update directory on T:, or on Y: with
// XAPI_LAUNCH_ALLOW_DASHBOARD. a null path launches the dashboard. data is
// optional and has type LD_LAUNCH_DASHBOARD for a dashboard launch.
//
// only failures return a Win32 error. unsupported paths and object names longer
// than LAUNCH_PATH_SIZE on T: or Y: give ERROR_INVALID_PARAMETER. names exactly
// at the limit can acquire stray trailing characters. page allocation failure
// causes a fault except for a null path or a D: launch without data
unsigned long __stdcall XapipLaunchNewImageInternal(const char *path,
                                                    const void *data,
                                                    unsigned long flags,
                                                    unsigned long type);

// at startup, launch a matching update on T: with the title's launch data.
// otherwise restore any saved D: mapping and return 0
unsigned long __stdcall XapipUpdateRebootIfNecessary(void);
// mount the dashboard partition as Y:. if either dashboard executable there is
// older or unreadable, reboot into the dashboard update on D:. data must point
// to an LD_LAUNCH_DASHBOARD. return if no update is needed or reboot fails
void __stdcall XapipUpdateDashIfNecessary(const void *data);
// check that the T: update directory holds an update for version of title
// title_id and that the executable called name there belongs to that title. it
// returns S_OK, or HRESULT_FROM_WIN32(ERROR_INVALID_DATA) for any failure
HRESULT __stdcall XapipUpdateDetectAndVerify(const char *name,
                                             unsigned long title_id,
                                             unsigned long version,
                                             unsigned long unused);
// copy the target of D: into mapping, allowing size characters including the
// terminator. default to the DVD drive if the link is absent
void __stdcall XapipUpdateGetCurrentDDriveMapping(char *mapping,
                                                  unsigned long size);
// save the D: target and path in an existing launch page if both strings fit
void __stdcall XapipUpdateSaveDDriveMappingToLaunchPage(const char *mapping,
                                                        const char *path);
// write the path of name, in T:'s update directory, into path, which holds
// *size characters. *size becomes the characters the path needs, its null
// included. it returns FALSE with ERROR_INSUFFICIENT_BUFFER when the path
// doesn't fit. a path that fills all *size characters returns TRUE, but is left
// without its null
BOOL __stdcall BuildUpdateFilePath(const char *name, char *path,
                                   unsigned long *size);

#ifdef __cplusplus
}
#endif

#endif
