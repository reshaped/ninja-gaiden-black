// the Xbox Live session once it has started: its steps and its end

#include <winbase.h>
#include <winsockx.h>
#include <xonline.h>
#include "input/pad.h"
#include "online/live.h"
#include "online/stats_request.h"
#include "xnet/xnet.h"
#include "online/live/values.inc"

#define ONLINE_TASKS 2

long online_logon_finish(void);

extern const unsigned short stat_set_0_ids[STAT_SET_0_STATS] = {
#include "online/live/stat_set_0_ids.inc"
};

extern const int stat_set_0_types[STAT_SET_0_STATS] = {
#include "online/live/stat_set_0_types.inc"
};

extern const unsigned short stat_set_1_ids[STAT_SET_1_STATS] = {
#include "online/live/stat_set_1_ids.inc"
};

extern const int stat_set_1_types[STAT_SET_1_STATS] = {
#include "online/live/stat_set_1_types.inc"
};

extern const unsigned long logon_services[LOGON_SERVICES] = {
#include "online/live/logon_services.inc"
};

extern XONLINETASK_HANDLE *const online_task_handles[ONLINE_TASKS] = {
    &stats_task, &logon_task};

StatSetTables stat_set_tables = {
    {stat_set_0_ids, stat_set_1_ids},
    {stat_set_0_types, stat_set_1_types},
    0,
};

// the GetTickCount of the last ask for the link. its first value lies far
// enough back that the first step asks
unsigned long online_link_tick = LINK_TICK_INITIAL;

int unread_447bb0 = UNREAD_CLEARED_INITIAL;

int unread_447bb4 = UNREAD_NUMBER;

// online_step writes the completed read through these pointers into the active
// StatsRequest
DWORD *enumerate_returned;

int online_logged_on;

int enumerate_names_size;

DWORD *enumerate_total;

unsigned long enumerate_row_stats; // statistics per row

// number of entries in stats_results_specs for ONLINE_STATS_READING. neither
// the count nor the table is populated
int stats_results_count;

XoStatsRow *enumerate_rows;

int logon_port;

XONLINETASK_HANDLE logon_task;

DWORD online_user_count;

XONLINE_STAT_SPEC *stats_results_specs;

BYTE *enumerate_names;

SOCKET online_socket;

XONLINE_USER online_users[XONLINE_MAX_STORED_ONLINE_USERS];

XONLINE_STAT *enumerate_stats;

XONLINE_USER *logon_users;

int enumerate_row_count;

unsigned int online_status;

int online_state;

int online_state_back;

XONLINETASK_HANDLE stats_task;

int online_link;

// continue task, and close it when it fails
long online_task_continue(XONLINETASK_HANDLE task)
{
    long result = XOnlineTaskContinue(task);
    if (result < 0) {
        XOnlineTaskClose(task);
    }
    return result;
}

// the milliseconds between two asks for the link
#define LINK_ASK_TICKS 1000

long online_step(void)
{
    long result = 0;
    unsigned long now = GetTickCount();
    if (now - online_link_tick >= LINK_ASK_TICKS) {
        online_link = XNetGetEthernetLinkStatus() & XNET_ETHERNET_LINK_ACTIVE;
        online_link_tick = now;
    }
    if (!online_link) {
        return 0;
    }
    if (!online_started) {
        return 0;
    }
    if (online_logged_on) {
        result = online_task_continue(logon_task);
        if (result < 0) {
            logon_task = 0;
            online_state = ONLINE_LOST;
            online_state_back = ONLINE_IDLE;
            online_logged_on = 0;
            logon_users = 0;
            online_status = result;
        }
    }
    switch (online_state) {
    case ONLINE_IDLE:
        if (logon_task) {
            XOnlineTaskClose(logon_task);
            logon_task = 0;
        }
        break;
    case ONLINE_LOGGING_ON:
    case ONLINE_USER_RESULT: {
        result = XOnlineTaskContinue(logon_task);
        if (result == XONLINETASK_S_RUNNING) {
            break;
        }
        result = XOnlineLogonTaskGetResults(logon_task);
        if (result < 0) {
            // @bug logic: logon_users stays set when the logon fails in
            // ONLINE_USER_RESULT, and logon_status_respond doesn't log off. the
            // next logon then stops at the test of logon_users below, and stays
            // ONLINE_LOGGING_ON until its task fails
            if (result != XONLINE_E_LOGON_INVALID_USER) {
                XOnlineTaskClose(logon_task);
                logon_task = 0;
            }
            online_status = result;
            online_state_back = ONLINE_IDLE;
            online_state = ONLINE_LOGON_FAILED;
            break;
        }
        if (result != XONLINE_S_LOGON_CONNECTION_ESTABLISHED) {
            break;
        }
        if (logon_users) {
            break;
        }
        logon_users = XOnlineGetLogonUsers();
        if (!logon_users) {
            XOnlineTaskClose(logon_task);
            logon_task = 0;
            online_status = result;
            online_state_back = ONLINE_IDLE;
            online_state = ONLINE_LOGON_FAILED;
            break;
        }
        long user_result = logon_users[logon_port].hr;
        if (user_result != S_OK) {
            online_status = user_result;
            online_state = ONLINE_USER_RESULT;
            online_state_back =
                user_result == XONLINE_E_LOGON_USER_ACCOUNT_REQUIRES_MANAGEMENT
                    ? ONLINE_IDLE
                    : ONLINE_SERVICES;
            break;
        }
        result = online_logon_finish();
        break;
    }
    case ONLINE_SERVICES:
        online_logon_finish();
        break;
    case ONLINE_LOGGED_ON:
        online_state = ONLINE_READY;
        break;
    case ONLINE_ROWS_READING:
        result = online_task_continue(stats_task);
        if (result < 0) {
            online_state = ONLINE_ROWS_FAILED;
            stats_task = 0;
            online_state_back = ONLINE_READY;
            online_status = result;
            break;
        }
        if (result == XONLINETASK_S_RUNNING) {
            break;
        }
        result = XOnlineStatsEnumerateGetResults(
            stats_task, enumerate_row_count, enumerate_rows,
            enumerate_row_stats * enumerate_row_count, enumerate_stats,
            enumerate_total, enumerate_returned, enumerate_names_size,
            enumerate_names);
        online_state_back = ONLINE_READY;
        if (result < 0) {
            online_state = ONLINE_ROWS_FAILED;
            online_status = result;
        } else {
            online_state = ONLINE_ROWS_READ;
        }
        XOnlineTaskClose(stats_task);
        stats_task = 0;
        return result;
    case ONLINE_STATS_READING:
        result = online_task_continue(stats_task);
        if (result < 0) {
            online_state = ONLINE_STATS_FAILED;
            stats_task = 0;
            online_state_back = ONLINE_READY;
            online_status = result;
            break;
        }
        if (result == XONLINETASK_S_RUNNING) {
            break;
        }
        result = XOnlineStatsGetResults(stats_task, stats_results_count,
                                        stats_results_specs,
                                        enumerate_names_size, enumerate_names);
        online_state_back = ONLINE_READY;
        if (result < 0) {
            online_state = ONLINE_ROWS_FAILED;
            online_status = result;
        } else {
            online_state = ONLINE_ROWS_READ;
        }
        XOnlineTaskClose(stats_task);
        stats_task = 0;
        break;
    case ONLINE_POSTING:
        result = online_task_continue(stats_task);
        if (result < 0) {
            online_state = ONLINE_POST_FAILED;
            stats_task = 0;
            online_state_back = ONLINE_READY;
            online_status = result;
            break;
        }
        if (result == XONLINETASK_S_RUNNING) {
            break;
        }
        online_state = ONLINE_POSTED;
        XOnlineTaskClose(stats_task);
        stats_task = 0;
        online_state_back = ONLINE_READY;
        online_status = result;
        break;
    }
    return result;
}

// check the logon's services. the first that fails ends the logon. it returns
// the answer of the last one asked
long online_logon_finish(void)
{
    long result;
    for (unsigned char i = 0; i < LOGON_SERVICES; i++) {
        result = XOnlineGetServiceInfo(logon_services[i], 0);
        if (result < 0) {
            if (logon_task) {
                XOnlineTaskClose(logon_task);
                logon_task = 0;
            }
            online_status = result;
            online_logged_on = 0;
            logon_users = 0;
            unread_447bb0 = -1;
            online_state = ONLINE_LOGON_FAILED;
            online_state_back = ONLINE_IDLE;
            return result;
        }
    }
    online_logged_on = 1;
    online_state = ONLINE_LOGGED_ON;
    return result;
}

bool online_user_passcode_matches(unsigned int index,
                                  const unsigned int *buttons)
{
    if (index >= online_user_count) {
        return false;
    }
    XONLINE_USER *user = &online_users[index];
    if (user->options & XONLINE_USER_OPTION_REQUIRE_PASSCODE) {
        if (!buttons) {
            return false;
        }
        for (unsigned char i = 0; i < sizeof(user->passcode); i++) {
            // @bug logic: black and white lack cases, so either button matches
            // any press in its position
            switch (user->passcode[i]) {
            case XONLINE_PASSCODE_DPAD_UP:
                if (buttons[i] != PAD_UP) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_DPAD_DOWN:
                if (buttons[i] != PAD_DOWN) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_DPAD_LEFT:
                if (buttons[i] != PAD_LEFT) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_DPAD_RIGHT:
                if (buttons[i] != PAD_RIGHT) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_GAMEPAD_X:
                if (buttons[i] != PAD_X) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_GAMEPAD_Y:
                if (buttons[i] != PAD_Y) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_GAMEPAD_LEFT_TRIGGER:
                if (buttons[i] != PAD_LEFT_TRIGGER) {
                    return false;
                }
                break;
            case XONLINE_PASSCODE_GAMEPAD_RIGHT_TRIGGER:
                if (buttons[i] != PAD_RIGHT_TRIGGER) {
                    return false;
                }
                break;
            }
        }
    }
    return true;
}

// ONLINE_E_LOGON_BACK lets the player return without opening the dashboard
#define ONLINE_E_LOGON_BACK 0x8015300f
#define ONLINE_E_NO_ROW 0x80159003

int online_status_kind(void)
{
    switch (online_status) {
    case XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE:
    case XONLINE_E_LOGON_CONNECTION_LOST:
        return ONLINE_STATUS_NO_SERVICE;
    case XONLINE_E_LOGON_UPDATE_REQUIRED:
        return ONLINE_STATUS_UPDATE;
    case XONLINE_E_LOGON_SERVERS_TOO_BUSY:
        return ONLINE_STATUS_BUSY;
    case XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON:
        return ONLINE_STATUS_DUPLICATE_LOGON;
    case XONLINE_E_LOGON_USER_ACCOUNT_REQUIRES_MANAGEMENT:
        return ONLINE_STATUS_ACCOUNT;
    case XONLINE_S_LOGON_USER_HAS_MESSAGE:
        return ONLINE_STATUS_MESSAGE;
    case XONLINE_E_LOGON_INVALID_USER:
        return ONLINE_STATUS_INVALID_USER;
    case ONLINE_E_LOGON_BACK:
        return ONLINE_STATUS_LOGON_BACK;
    case ONLINE_E_NO_ROW:
        return ONLINE_STATUS_NO_ROW;
    default:
        return ONLINE_STATUS_OTHER;
    }
}

void stats_enumerate_start(StatsRequest *request, const XUID *user,
                           unsigned long rank)
{
    int leaderboard = request->leaderboard;
    const unsigned short *ids =
        stat_set_tables.ids[leaderboard_stat_sets[leaderboard]];
    unsigned long stat_count = stats_leaderboard_stat_count(leaderboard);
    unsigned long count = request->count;
    long result = XOnlineStatsEnumerate(user, rank, count, leaderboard,
                                        stat_count, ids, 0, &stats_task);
    if (result == S_OK) {
        enumerate_row_count = request->count;
        enumerate_rows = request->rows;
        enumerate_row_stats =
            stats_leaderboard_stat_count(request->leaderboard);
        enumerate_stats = request->stats;
        // @hack spelling: the online_state store sits among the copies. it
        // could follow them
        online_state = ONLINE_ROWS_READING;
        enumerate_names_size = request->text_size;
        enumerate_names = request->text;
        enumerate_total = &request->total;
        enumerate_returned = &request->returned;
    } else {
        online_state = ONLINE_ROWS_FAILED;
        online_state_back = ONLINE_READY;
        online_status = result;
    }
}

int online_user_find(const XUID *xuid)
{
    int i;
    for (i = online_user_count - 1; i >= 0; i--) {
        if (xuid->qwUserID == online_users[i].xuid.qwUserID &&
            !((xuid->dwUserFlags ^ online_users[i].xuid.dwUserFlags) &
              XONLINE_USER_GUEST_MASK)) {
            break;
        }
    }
    return i;
}

void online_tasks_close(void)
{
    for (unsigned int i = 0; i < ONLINE_TASKS; i++) {
        if (*online_task_handles[i]) {
            XOnlineTaskClose(*online_task_handles[i]);
            *online_task_handles[i] = 0;
        }
    }
}

void online_shut_down(void)
{
    online_logoff();
    shutdown(online_socket, SD_BOTH);
    closesocket(online_socket);
    online_tasks_close();
    XOnlineCleanup();
    WSACleanup();
    XNetCleanup();
}
