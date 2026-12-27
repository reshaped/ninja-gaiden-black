// starting the Xbox Live session, a logon and the title update

#include <string.h>
#include <winsockx.h>
#include <xinput.h>
#include <xonline.h>
#include "online/live.h"
#include "xnet/xnet.h"
#include "xonline/launch.h"

#define ONLINE_SOCKET_PORT 1000

int online_started;

sockaddr_in online_socket_address;

int *online_start(void)
{
    online_started = 0;
    online_state = ONLINE_IDLE;
    online_state_back = ONLINE_IDLE;
    online_logged_on = 0;
    logon_users = 0;
    logon_task = 0;
    stats_task = 0;
    XNetStartupParams params;
    memset(&params, 0, sizeof(params));
    params.cfgSizeOfStruct = sizeof(params);
    // @hack redundant: the memset has cleared cfgFlags
    params.cfgFlags = 0;
    if (XNetStartup(&params) != 0) {
        return 0;
    }
    WSADATA data;
    if (WSAStartup(WINSOCK_VERSION, &data) != 0) {
        return 0;
    }
    // @bug logic: ignoring the return value lets online_started reach 1 even if
    // XOnlineStartup fails
    XOnlineStartup(0);
    online_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_VDP);
    if (online_socket == INVALID_SOCKET) {
        return 0;
    }
    online_socket_address.sin_family = AF_INET;
    online_socket_address.sin_addr.s_addr = INADDR_ANY;
    online_socket_address.sin_port = htons(ONLINE_SOCKET_PORT);
    if (bind(online_socket, (const sockaddr *)&online_socket_address,
             sizeof(online_socket_address)) == SOCKET_ERROR) {
        return 0;
    }
    unsigned long nonblocking = 1;
    if (ioctlsocket(online_socket, FIONBIO, &nonblocking) == SOCKET_ERROR) {
        return 0;
    }
    online_started = 1;
    while (XGetDeviceEnumerationStatus() == XDEVICE_ENUMERATION_BUSY)
        ;
    XOnlineGetUsers(online_users, &online_user_count);
    // establish the baseline for XGetDeviceChanges so the logon screen sees
    // subsequent memory unit insertions and removals
    XGetDevices(XDEVICE_TYPE_MEMORY_UNIT);
    return &online_started;
}

XONLINETASK_HANDLE online_logon(unsigned int index, int port)
{
    if (online_user_count <= index) {
        return 0;
    }
    XONLINE_USER users[XONLINE_MAX_LOGON_USERS];
    memset(users, 0, sizeof(users));
    users[port] = online_users[index];
    online_state = ONLINE_LOGON_FAILED;
    online_state_back = ONLINE_IDLE;
    if (logon_task) {
        XOnlineTaskClose(logon_task);
        logon_task = 0;
    }
    logon_port = port;
    long result = XOnlineLogon(users, (DWORD *)logon_services, LOGON_SERVICES,
                               0, &logon_task);
    if (result < 0) {
        // @hack redundant: XOnlineLogon leaves logon_task null if it refuses
        if (logon_task) {
            XOnlineTaskClose(logon_task);
            logon_task = 0;
        }
        online_status = result;
    } else {
        online_state = ONLINE_LOGGING_ON;
    }
    return logon_task;
}

void online_title_update(int context, const void *data, unsigned short size)
{
    if (size > 0 && data) {
        XoLaunchData launch;
        launch.reason = context;
        if (size > sizeof(launch.data)) {
            size = sizeof(launch.data);
        }
        memcpy(launch.data, data, size);
        // @bug uninitialized: the update receives all of launch.data, including
        // uninitialized bytes after the payload
        XOnlineTitleUpdateWithData(&launch);
    } else {
        XOnlineTitleUpdate(context);
    }
}
