// XOnline, the library for Xbox Live: the console's accounts, their logon, a
// title's update, and statistics
#ifndef XONLINE_H
#define XONLINE_H

#include <windef.h>
#include <winnt.h>

struct XONLINETASK_CONTEXT;
struct XoLaunchData;
struct XoStatsRow;

// what continuing a task returns, or a negative HRESULT if the task failed
#define XONLINETASK_S_RUNNING ((HRESULT)0x00000000L)
#define XONLINETASK_S_SUCCESS ((HRESULT)0x001500f0L)
#define XONLINETASK_S_RESULTS_AVAIL ((HRESULT)0x001500f1L)
// nothing to do until something changes
#define XONLINETASK_S_RUNNING_IDLE ((HRESULT)0x001500f2L)

#define XONLINE_E_OVERFLOW ((HRESULT)0x80150001L)
// no logon's task is open
#define XONLINE_E_NO_SESSION ((HRESULT)0x80150002L)
#define XONLINE_E_NO_GUEST_ACCESS ((HRESULT)0x80150004L)
#define XONLINE_E_NOT_INITIALIZED ((HRESULT)0x80150005L)
#define XONLINE_E_INTERNAL_ERROR ((HRESULT)0x80150007L)
#define XONLINE_E_OUT_OF_MEMORY ((HRESULT)0x80150008L)
#define XONLINE_E_TASK_BUSY ((HRESULT)0x80150009L)
// a malformed reply
#define XONLINE_E_SERVER_ERROR ((HRESULT)0x8015000aL)
#define XONLINE_E_IO_ERROR ((HRESULT)0x8015000bL)
#define XONLINE_E_TASK_THROTTLED ((HRESULT)0x80150011L)
#define XONLINE_E_TASK_ABORTED_BY_DUPLICATE ((HRESULT)0x80150012L)

// a logon's results
#define XONLINE_S_LOGON_CONNECTION_ESTABLISHED ((HRESULT)0x001510f0L)
#define XONLINE_E_LOGON_NO_NETWORK_CONNECTION ((HRESULT)0x80151000L)
#define XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE ((HRESULT)0x80151001L)
#define XONLINE_E_LOGON_UPDATE_REQUIRED ((HRESULT)0x80151002L)
#define XONLINE_E_LOGON_SERVERS_TOO_BUSY ((HRESULT)0x80151003L)
#define XONLINE_E_LOGON_CONNECTION_LOST ((HRESULT)0x80151004L)
#define XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON ((HRESULT)0x80151005L)
// the server doesn't know the user, or refuses its key
#define XONLINE_E_LOGON_INVALID_USER ((HRESULT)0x80151006L)
// what the logon got for a service
#define XONLINE_E_LOGON_SERVICE_NOT_REQUESTED ((HRESULT)0x80151100L)
#define XONLINE_E_LOGON_SERVICE_NOT_AUTHORIZED ((HRESULT)0x80151101L)
// an account's own result, for XONLINE_USER.hr
#define XONLINE_S_LOGON_USER_HAS_MESSAGE ((HRESULT)0x001512f0L)
#define XONLINE_E_LOGON_USER_ACCOUNT_REQUIRES_MANAGEMENT ((HRESULT)0x80151200L)

// bits of XONLINE_FRIEND.dwFriendState
#define XONLINE_FRIENDSTATE_FLAG_ONLINE 0x1
#define XONLINE_FRIENDSTATE_FLAG_CLOAKED 0x4
#define XONLINE_FRIENDSTATE_FLAG_SENTINVITE 0x4000000
#define XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE 0x8000000
#define XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED 0x10000000
#define XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED 0x20000000
#define XONLINE_FRIENDSTATE_FLAG_SENTREQUEST 0x40000000
#define XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST 0x80000000

typedef struct XONLINETASK_CONTEXT *XONLINETASK_HANDLE;

// the bits of dwUserFlags that number a user's guest, 1 to 3. 0 is the user
#define XONLINE_USER_GUEST_MASK 0x3

#define XONLINE_USER_OPTION_REQUIRE_PASSCODE 0x1 // a bit of dwUserOptions

#define XONLINE_MAX_LOGON_USERS 4
#define XONLINE_MAX_STORED_ONLINE_USERS 16

#define XONLINE_GAMERTAG_SIZE 16 // with its null

// number of button presses in XONLINE_USER.passcode
#define XONLINE_PASSCODE_LENGTH 4
#define XONLINE_PASSCODE_DPAD_UP 1
#define XONLINE_PASSCODE_DPAD_DOWN 2
#define XONLINE_PASSCODE_DPAD_LEFT 3
#define XONLINE_PASSCODE_DPAD_RIGHT 4
#define XONLINE_PASSCODE_GAMEPAD_X 5
#define XONLINE_PASSCODE_GAMEPAD_Y 6
#define XONLINE_PASSCODE_GAMEPAD_BLACK 7
#define XONLINE_PASSCODE_GAMEPAD_WHITE 8
#define XONLINE_PASSCODE_GAMEPAD_LEFT_TRIGGER 9
#define XONLINE_PASSCODE_GAMEPAD_RIGHT_TRIGGER 10

#pragma pack(push, 4)

typedef struct XUID {
    ULONGLONG qwUserID;
    DWORD dwUserFlags; // a logon adds the account's own flags
} XUID;

// an account, from XOnlineGetUsers and for XOnlineLogon
typedef struct XONLINE_USER {
    XUID xuid;
    char szGamertag[XONLINE_GAMERTAG_SIZE];
    union {
        DWORD dwUserOptions;
        BYTE options; // dwUserOptions' low byte
    };
    BYTE passcode[XONLINE_PASSCODE_LENGTH]; // XONLINE_PASSCODE_ buttons
    char domain[20];
    char kerberosRealm[24];
    BYTE key[16];
    DWORD version; // higher in a newer copy of the account
    BYTE signature[8];
    HRESULT hr; // how the logon went for this account
} XONLINE_USER;

#pragma pack(pop)

// where a service is reached
typedef struct XONLINE_SERVICE_INFO {
    DWORD dwServiceID;
    DWORD serviceIP;
    WORD wServicePort;
    WORD wReserved;
} XONLINE_SERVICE_INFO;

#pragma pack(push, 4)

typedef struct XONLINE_FRIEND {
    XUID xuid;
    char szGamertag[XONLINE_GAMERTAG_SIZE];
    DWORD dwFriendState; // XONLINE_FRIENDSTATE_FLAG_ bits
    ULONGLONG invite_time;
    ULONGLONG session;
    DWORD dwTitleID;
    BYTE data_size; // the bytes of data in use
    BYTE data[0x20];
    BYTE unk_55[0x13];
    // the session the friend invites the user to, or 0
    ULONGLONG invite_session;
    // the list's version when the friend last changed. -1 marks a friend just
    // added, and -2 one just removed
    DWORD version;
} XONLINE_FRIEND;

#pragma pack(pop)

// for XONLINE_STAT.type
#define XONLINE_STAT_NONE 0
#define XONLINE_STAT_LONG 1
#define XONLINE_STAT_LONGLONG 2
#define XONLINE_STAT_LPCWSTR 4 // the value is pwszData

// the ids of a row's own values: its rank, an XONLINE_STAT_LONG, its rating, an
// XONLINE_STAT_LONGLONG, and its nickname, a text, or XONLINE_STAT_NONE in a
// row without one
#define XONLINE_STAT_RANK 0xffff
#define XONLINE_STAT_RATING 0xfffe
#define XONLINE_STAT_NICKNAME 0xfffd

typedef struct XONLINE_STAT {
    WORD wID;
    DWORD type; // an XONLINE_STAT_
    union {
        DWORD lValue;
        ULONGLONG llValue;
        const WCHAR *pwszData;
    };
} XONLINE_STAT;

// one user's statistics on one leaderboard
typedef struct XONLINE_STAT_SPEC {
    XUID xuidUser;
    DWORD dwLeaderBoardID;
    DWORD dwNumStats;
    XONLINE_STAT *pStats;
} XONLINE_STAT_SPEC;

typedef struct XONLINE_STARTUP_PARAMS {
    DWORD heap_size; // the most the library's heap takes, or 0 for 128 KB
} XONLINE_STARTUP_PARAMS;

#ifdef __cplusplus
extern "C" {
#endif

// initialize the library or increment the startup count. params may be null.
// failure leaves the library stopped.
//
// before startup, XOnlineGetLogonUsers returns null and the other calls below
// return XONLINE_E_NOT_INITIALIZED. a non-null event signals whenever the task
// can continue
HRESULT __stdcall XOnlineStartup(XONLINE_STARTUP_PARAMS *params);
// undo one start. the last stops the library. close every task before it
HRESULT __stdcall XOnlineCleanup(void);

// run a task a step further. the caller goes on calling it while it returns
// XONLINETASK_S_RUNNING
HRESULT __stdcall XOnlineTaskContinue(XONLINETASK_HANDLE task);
// free a task, finished or not
HRESULT __stdcall XOnlineTaskClose(XONLINETASK_HANDLE task);

// list the accounts on the console and its memory units, newest logon first,
// reading them before it returns. users has room for
// XONLINE_MAX_STORED_ONLINE_USERS
HRESULT __stdcall XOnlineGetUsers(XONLINE_USER *users, DWORD *count);
// users has XONLINE_MAX_LOGON_USERS entries. a zero qwUserID marks an empty
// slot. a guest needs its host in the array. pass null to log on just the
// console. requested services and their dependencies share a limit of 16.
//
// it returns S_OK and a task, or a failure and none: XONLINE_E_TASK_BUSY while
// another logon's task is open.
//
// continuing the task returns XONLINETASK_S_RUNNING until the logon connects,
// and then XONLINE_S_LOGON_CONNECTION_ESTABLISHED for as long as it lasts. go
// on continuing it, since only that finds a lost connection. a failure ends the
// logon, and is returned from then on
HRESULT __stdcall XOnlineLogon(XONLINE_USER *users, DWORD *services,
                               DWORD service_count, void *event,
                               XONLINETASK_HANDLE *task);
// return the result of the last continuation of the logon task
HRESULT __stdcall XOnlineLogonTaskGetResults(XONLINETASK_HANDLE task);
// return the logon's users, each with its hr, or null before the logon connects
// or once its task is closed
XONLINE_USER *__stdcall XOnlineGetLogonUsers(void);
// return the result for service from the active logon. a negative value means
// the service is unavailable. if supplied, info receives the service address
HRESULT __stdcall XOnlineGetServiceInfo(DWORD service,
                                        XONLINE_SERVICE_INFO *info);

// reboot into the title update on the hard disk or disc and pass context.
// return XONLINE_E_NOT_INITIALIZED before startup. once initialized, a failed
// launch still returns S_OK
HRESULT __stdcall XOnlineTitleUpdate(DWORD context);
// do the same, handing over request->data too. the context is request->reason,
// and nothing else of request is read
HRESULT __stdcall XOnlineTitleUpdateWithData(struct XoLaunchData *request);

// start setting the statistics that specs hold. call it only while a logon is
// connected, or it reads through null. the nickname is the only text it can
// send, and a long one overruns the request. it sends the statistics even of a
// user who isn't logged on
HRESULT __stdcall XOnlineStatsSet(DWORD count, const XONLINE_STAT_SPEC *specs,
                                  void *event, XONLINETASK_HANDLE *task);
// fill specs from a reply with matching users, leaderboards and statistics.
// pwszData points to text in buffer. after a non-ASCII string a later string
// can run past the end of buffer
HRESULT __stdcall XOnlineStatsGetResults(XONLINETASK_HANDLE task, DWORD count,
                                         XONLINE_STAT_SPEC *specs,
                                         DWORD buffer_size, BYTE *buffer);
// start reading leaderboard rows at the specified user or at rank if user is
// null
HRESULT __stdcall XOnlineStatsEnumerate(const XUID *user, DWORD rank,
                                        DWORD rows, DWORD leaderboard,
                                        DWORD stat_count, const WORD *stat_ids,
                                        void *event, XONLINETASK_HANDLE *task);
// fill rows and pack stats in row order. row_capacity must be nonzero. the call
// fails if the reply exceeds row_capacity or a row has more than stat_capacity
// / row_capacity statistics. pwszData points into buffer. text other than a
// nickname requires 512 free bytes in buffer.
//
// *total receives the leaderboard size and *count the reply row count. a reply
// truncated between rows can still succeed with *count larger than the number
// of rows filled. a 16-character display name writes its terminator beyond the
// row
HRESULT __stdcall
XOnlineStatsEnumerateGetResults(XONLINETASK_HANDLE task, DWORD row_capacity,
                                struct XoStatsRow *rows, DWORD stat_capacity,
                                XONLINE_STAT *stats, DWORD *total, DWORD *count,
                                DWORD buffer_size, BYTE *buffer);

#ifdef __cplusplus
}
#endif

#endif
