// XOnline lifetime, title update launch and common task operations

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include <xonline.h>
#include "xapi/debug.h"
#include "xapi/image.h"
#include "xapi/reboot.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "xboxkrnl/types.h"
#include "xnet/config.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/kerberos_asn1.h"
#include "xonline/launch.h"
#include "xonline/logon.h"
#include "xonline/notify.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/users.h"
#include "xonline/startup/text.inc"

#define OBJECT_TAG 0x8001 // the object's allocation

char *xo_server_name_formats[XO_SERVERS] = {SERVER_NAME_FORMAT_0_TEXT,
                                            SERVER_NAME_FORMAT_1_TEXT,
                                            SERVER_NAME_FORMAT_2_TEXT};

char xo_dash_partition[] = DASH_PARTITION_TEXT;

// nothing in the game reads either name
STRING xo_f_drive = {sizeof(F_DRIVE_TEXT) - 1, sizeof(F_DRIVE_TEXT),
                     F_DRIVE_TEXT};
STRING xo_title_data_path = {sizeof(TITLE_DATA_PATH_TEXT) - 1,
                             sizeof(TITLE_DATA_PATH_TEXT),
                             TITLE_DATA_PATH_TEXT};

// takes the title's id, and the path in its update directory
char xo_title_update_path_format[] = TITLE_UPDATE_PATH_FORMAT_TEXT;

// a spin lock, 1 while XOnlineStartup or XOnlineCleanup runs
LONG xo_startup_lock;

#define HEAP_INITIAL_SIZE 0x1000
// the heap's largest size, unless the title gives one
#define HEAP_DEFAULT_SIZE 0x20000

HRESULT CXo::startup(XONLINE_STARTUP_PARAMS *params)
{
    BYTE sector[XN_CONFIG_DATA_SIZE];

    if (params != 0 && params->heap_size != 0) {
        heap = HeapCreate(0, HEAP_INITIAL_SIZE, params->heap_size);
    } else {
        heap = HeapCreate(0, HEAP_INITIAL_SIZE, HEAP_DEFAULT_SIZE);
    }
    if (heap == 0) {
        return E_OUTOFMEMORY;
    }
    XbeCertificate *certificate = XeImageHeader()->certificate;
    title_id = certificate->title_id;
    title_version = certificate->version;
    game_region = certificate->game_region;
    if (certificate->online_service != 0) {
        *(DWORD *)service_name = certificate->online_service;
    }
    memcpy(serial_number, SERIAL_NUMBER_TEXT, sizeof(serial_number));
    unk_1850 = title_id;
    unk_1858 = title_id;
    title_count = 0;
    for (DWORD i = 0; i < XO_SERVERS; i++) {
        xo_snprintf(
            servers[i].name, sizeof(servers[i].name), xo_server_name_formats[i],
            service_name[0] == 0 ? "" : SERVICE_SEPARATOR_TEXT, service_name);
    }
    config = xnet_config_open();
    if (config == INVALID_HANDLE_VALUE) {
        return E_FAIL;
    }
    if (cache_open(XO_CACHE_USERS, 0, 0, FALSE, &users_cache.cache,
                   &users_cache.task) < 0) {
        users_cache_close();
    } else {
        users_cache.state = XO_CACHE_SLOT_OPENING;
    }
    if (xo_config_read(config, xo_config_base(service_name) + XO_CONFIG_MACHINE,
                       sector)) {
        memcpy(&machine, sector, sizeof(machine));
        // hr isn't cleared, since it keeps a region, not a result
        if (!stored_user_unseal((XoStoredUser *)&machine,
                                (const BYTE *)MACHINE_CHAIN_TEXT)) {
            memset(&machine, 0, sizeof(XoStoredUser));
        }
    }
    krb_asn1_module_init(&kerb_module);
    xnet_xonline_set(this);
    startup_count = 1;
    return S_OK;
}

BOOL CXo::tasks_close()
{
    BOOL slots_only = TRUE;
    if (users_cache.task != 0) {
        task_close(users_cache.task);
    }
    if (account_ticket_cache.task != 0) {
        task_close(account_ticket_cache.task);
    }
    if (service_ticket_cache.task != 0) {
        task_close(service_ticket_cache.task);
    }
    if (friends_cache_task != 0) {
        task_close(friends_cache_task);
        slots_only = FALSE;
    }
    if (mutelists_cache_task != 0) {
        task_close(mutelists_cache_task);
        slots_only = FALSE;
    }
    if (task_record != 0 && task_record->task != 0) {
        task_close(task_record->task);
        slots_only = FALSE;
    }
    // @hack spelling: both arms close the first task. one close above the test
    // can cover both
    if (task_pair != 0) {
        if (!close_first_only) {
            if (task_pair->first != 0) {
                task_close(task_pair->first);
                slots_only = FALSE;
            }
            if (task_pair->second != 0) {
                task_close(task_pair->second);
                slots_only = FALSE;
            }
        } else if (task_pair->first != 0) {
            task_close(task_pair->first);
            slots_only = FALSE;
        }
    }
    for (int i = 0; i < XO_CACHES; i++) {
        if (caches[i] != 0) {
            // a busy cache can't close. its request must end first, and then
            // write and close it
            if (cache_close(caches[i]) < 0) {
                XONLINETASK_HANDLE task = cache_open_task(caches[i]);
                if (task != 0 && cache_save_and_close(
                                     caches[i], (CXoCacheRequest *)task) >= 0) {
                    while (task_continue(task) == XONLINETASK_S_RUNNING)
                        ;
                }
            }
            caches[i] = 0;
        }
    }
    return slots_only;
}

HRESULT CXo::serial_number_read(char *serial)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    // @hack redundant: hr is a spare local, as the status can be
    // returned directly
    HRESULT hr = S_OK;
    DWORD type;
    DWORD length;
    NTSTATUS status =
        ExQueryNonVolatileSetting(XC_FACTORY_SERIAL_NUMBER, &type, serial,
                                  sizeof(serial_number), &length);
    if (status != STATUS_SUCCESS) {
        hr = status;
    }
    return hr;
}

void CXo::cleanup()
{
    if (config != INVALID_HANDLE_VALUE) {
        xnet_config_close(config);
    }
    users_cache_close();
    tasks_close();
    HeapDestroy(heap);
    heap = 0;
    xnet_xonline_set(0);
}

// 0.2, since the low byte is the major version. XNet doesn't check it
#define WINSOCK_VERSION_ASKED 0x200

HRESULT __stdcall XOnlineStartup(XONLINE_STARTUP_PARAMS *params)
{
    while (InterlockedCompareExchange(&xo_startup_lock, 1, 0) != 0) {
        Sleep(0);
    }
    HRESULT hr = S_OK;
    WSADATA data;
    if (WSAStartup(WINSOCK_VERSION_ASKED, &data) != 0) {
        hr = HRESULT_FROM_WIN32(GetLastError());
        if (hr >= 0) {
            hr = E_FAIL;
        }
    }
    if (hr == S_OK) {
        CXo *xo = xo_object;
        if (xo == 0) {
            xo = (CXo *)xo_mem_alloc(sizeof(CXo), OBJECT_TAG);
            if (xo == 0) {
                hr = E_OUTOFMEMORY;
            } else {
                memset(xo, 0, sizeof(CXo));
                hr = xo->startup(params);
                if (hr < 0) {
                    xo->cleanup();
                    xo_mem_free(xo, OBJECT_TAG);
                    xo = 0;
                } else {
                    xo_object = xo;
                }
            }
        } else {
            xo->startup_count++;
        }
        if (hr < 0) {
            WSACleanup();
        } else {
            xo->notify.users_bind(xo);
        }
    }
    xo_startup_lock = 0;
    return hr;
}

HRESULT __stdcall XOnlineCleanup(void)
{
    // @hack spelling: hr gets its value before the lock, though the assignment
    // can wait until after
    HRESULT hr = S_OK;
    while (InterlockedCompareExchange(&xo_startup_lock, 1, 0) != 0) {
        Sleep(0);
    }
    CXo *xo = xo_object;
    if (xo == 0) {
        hr = XONLINE_E_NOT_INITIALIZED;
    } else {
        // @bug memory: the users are unbound even where an earlier start keeps
        // the object. a poll that records messages can then read title_count
        // through null
        xo->notify.users_bind(0);
        if (--xo->startup_count == 0) {
            xo->cleanup();
            xo_mem_free(xo, OBJECT_TAG);
            xo_object = 0;
        }
        WSACleanup();
    }
    xo_startup_lock = 0;
    return hr;
}

// the reasons of the plain dashboard: up to DASH_REASONS_LOW_LAST, and from
// DASH_REASONS_HIGH_FIRST to below DASH_REASONS_HIGH_END. any other is for the
// online dashboard
#define DASH_REASONS_LOW_LAST 5
#define DASH_REASONS_HIGH_FIRST 0x100
#define DASH_REASONS_HIGH_END 0x10000

#define UPDATE_PREFIX_LENGTH 6 // length of "T:\$U\"

DWORD __stdcall xo_launch_hook(const char *path, XoLaunchData *data,
                               DWORD flags, DWORD type)
{
    if (path == 0) {
        const char *d_drive = 0;
        if (data != 0) {
            if (data->reason > DASH_REASONS_LOW_LAST &&
                (data->reason < DASH_REASONS_HIGH_FIRST ||
                 data->reason >= DASH_REASONS_HIGH_END)) {
                memset(data->data, 0, sizeof(data->data));
                if (data->reason == XO_DASH_REASON_LOGON_INFO) {
                    data->logon_info_offset = XO_DASH_LOGON_OFFSET;
                    XoDashLogonInfo *info =
                        (XoDashLogonInfo *)((BYTE *)data +
                                            XO_DASH_LOGON_OFFSET);
                    xo_object->dash_logon_info_fill(info);
                    DWORD *services = info->services;
                    services[XO_DASH_SERVICES - 1] = services[12];
                    services[12] = 0;
                } else {
                    data->logon_info_offset = 0;
                }
                void *file;
                STRING name;
                OBJECT_ATTRIBUTES attributes;
                IO_STATUS_BLOCK io_status;
                NTSTATUS status = STATUS_SUCCESS;
                // the online dashboard is on the hard disk, or else on the
                // disc. a GSRV title looks only on the disc. without either,
                // path stays null and the plain dashboard is launched
                if (XeImageHeader()->certificate->online_service !=
                    XO_SERVICE_GSRV) {
                    if (flags & XAPI_LAUNCH_UPDATE_DASHBOARD) {
                        // it may reboot into the dashboard's update
                        XapipUpdateDashIfNecessary(data);
                    }
                    RtlInitAnsiString(&name, DISK_ONLINE_DASH_FILE_TEXT);
                    InitializeObjectAttributes(&attributes, &name,
                                               OBJ_CASE_INSENSITIVE, 0);
                    status = NtOpenFile(
                        &file, GENERIC_READ | SYNCHRONIZE, &attributes,
                        &io_status, FILE_SHARE_READ, FILE_SYNCHRONOUS_IO_ALERT);
                    if (NT_SUCCESS(status)) {
                        path = ONLINE_DASH_NAME_TEXT;
                        d_drive = DISK_ONLINE_DASH_DIRECTORY_TEXT;
                        NtClose(file);
                    }
                }
                if (XeImageHeader()->certificate->online_service ==
                        XO_SERVICE_GSRV ||
                    !NT_SUCCESS(status)) {
                    RtlInitAnsiString(&name, DISC_ONLINE_DASH_FILE_TEXT);
                    InitializeObjectAttributes(&attributes, &name,
                                               OBJ_CASE_INSENSITIVE, 0);
                    if (NT_SUCCESS(NtOpenFile(&file, GENERIC_READ | SYNCHRONIZE,
                                              &attributes, &io_status,
                                              FILE_SHARE_READ,
                                              FILE_SYNCHRONOUS_IO_ALERT))) {
                        path = ONLINE_DASH_NAME_TEXT;
                        d_drive = DISC_ONLINE_DASH_DIRECTORY_TEXT;
                        NtClose(file);
                    }
                }
            } else if (XeImageHeader()->certificate->online_service ==
                       XO_SERVICE_GSRV) {
                // @hack redundant: path and d_drive, which are null already
                path = 0;
                d_drive = 0;
            }
        }
        // @bug memory: the tasks close before the launch is written. where the
        // write fails, the title goes on with the object's handles freed.
        // XOnlineGetUsers then reads the users cache, and XOnlineCleanup closes
        // the tasks again
        if (xo_object != 0) {
            xo_object->tasks_close();
        }
        return XWriteTitleInfoAndRebootA(
            path, d_drive, data != 0 ? LDT_LAUNCH_DASHBOARD : LDT_NONE,
            XeImageHeader()->certificate->title_id, data);
    }
    DWORD title_id = XeImageHeader()->certificate->title_id;
    BOOL with_d_drive = TRUE;
    BOOL on_d_drive = FALSE;
    char mapping[LAUNCH_PATH_SIZE];
    XapipUpdateGetCurrentDDriveMapping(mapping, sizeof(mapping));
    char full[LAUNCH_PATH_SIZE];
    const char *launch;
    const char *d_drive;
    if ((path[0] == 'D' || path[0] == 'd') && path[1] == ':' &&
        path[2] == '\\') {
        // @hack spelling: launch steps past the drive, then path takes its
        // value from launch. path could take that step first
        launch = path + DRIVE_PREFIX_LENGTH;
        path = launch;
        d_drive = mapping;
        on_d_drive = TRUE;
    } else {
        int length;
        if ((path[0] == 'T' || path[0] == 't') && path[1] == ':' &&
            path[2] == '\\' && path[3] == '$' &&
            (path[4] == 'U' || path[4] == 'u') && path[5] == '\\') {
            path += UPDATE_PREFIX_LENGTH;
            length = xo_snprintf(full, sizeof(full),
                                 xo_title_update_path_format, title_id, path);
        } else if ((flags & XAPI_LAUNCH_ALLOW_DASHBOARD) &&
                   (path[0] == 'Y' || path[0] == 'y') && path[1] == ':' &&
                   path[2] == '\\') {
            path += DRIVE_PREFIX_LENGTH;
            length = xo_snprintf(full, sizeof(full), PATH_JOIN_FORMAT_TEXT,
                                 xo_dash_partition, path);
        } else {
            return ERROR_INVALID_PARAMETER;
        }
        if (length < 0) {
            return ERROR_INVALID_PARAMETER;
        }
        d_drive = 0;
        launch = full;
        with_d_drive = FALSE;
    }
    NTSTATUS status =
        XWriteTitleInfoNoReboot(launch, d_drive, with_d_drive,
                                data != 0 ? type : LDT_NONE, title_id, data);
    // @bug memory: if launch page allocation failed, saving the mapping can
    // write through a null launch page pointer
    if (!on_d_drive || data != 0) {
        XapipUpdateSaveDDriveMappingToLaunchPage(mapping, path);
    }
    if (NT_SUCCESS(status)) {
        if (xo_object != 0) {
            xo_object->tasks_close();
        }
        DebugMonitor *monitor = KeGetCurrentPrcb()->DebugMonitorData;
        if (monitor != 0) {
            monitor->notify(DEBUG_MONITOR_REBOOT, 0);
        }
        HalReturnToFirmware(HalQuickRebootRoutine);
    }
    return RtlNtStatusToDosError(status);
}

HRESULT xo_title_update_launch(XoLaunchData *data)
{
    if (XeImageHeader()->init_flags & XINIT_DONT_MODIFY_HARD_DISK) {
        XoLaunchData dashboard;
        memset(&dashboard, 0, sizeof(dashboard));
        // @hack redundant: context and parameter_2, which are 0 already
        dashboard.reason = XLD_LAUNCH_DASHBOARD_ERROR;
        dashboard.context = 0;
        dashboard.parameter_1 = XLD_ERROR_INVALID_XBE;
        dashboard.parameter_2 = 0;
        XLaunchNewImageA(0, &dashboard);
    }
    const char *path = DISC_UPDATE_PATH_TEXT;
    if (XapipUpdateDetectAndVerify(UPDATE_NAME_TEXT, data->title_id,
                                   data->title_version, 0) >= 0) {
        path = DISK_UPDATE_PATH_TEXT;
    }
    xo_launch_hook(path, data, 0, LDT_TITLE);
    return S_OK;
}

HRESULT CXo::title_update(DWORD context)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    XoLaunchData data;
    data.reason = 0;
    data.context = context;
    data.parameter_1 = 0;
    data.parameter_2 = 0;
    data.title_id = title_id;
    data.has_data = FALSE;
    data.title_version = title_version;
    xo_title_update_launch(&data);
    return S_OK;
}

HRESULT CXo::title_update_with_data(XoLaunchData *request)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    XoLaunchData data;
    data.reason = 0;
    data.context = request->reason;
    data.parameter_1 = 0;
    data.parameter_2 = 0;
    data.title_id = title_id;
    data.has_data = TRUE;
    data.title_version = title_version;
    memmove(data.data, request->data, sizeof(data.data));
    xo_title_update_launch(&data);
    return S_OK;
}

void CXo::task_context_init(XONLINETASK_CONTEXT *context)
{
    memset(context, 0, sizeof(*context));
}

void CXo::task_noop(XONLINETASK_HANDLE task)
{
}

HRESULT CXo::task_continue(XONLINETASK_HANDLE task)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    return (this->*task->continue_task)(task);
}

HRESULT CXo::task_close(XONLINETASK_HANDLE task)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    (this->*task->close_task)(task);
    return S_OK;
}
