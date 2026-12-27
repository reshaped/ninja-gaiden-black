// the Xbox Live session: its start and end, the logon of a user, and
// online_state, which says how far a logon or a request has come
#ifndef ONLINE_LIVE_H
#define ONLINE_LIVE_H

#include <winsockx.h>
#include <xonline.h>

// the values of online_state. online_step moves it on as a logon connects or
// fails, and as a request (online/stats_request.h) ends
#define ONLINE_IDLE 0 // no user is logged on
#define ONLINE_LOGGING_ON 1
#define ONLINE_LOGON_FAILED 2
// the logon connected, but the user's hr in logon_users is not S_OK.
// online_status keeps that hr
#define ONLINE_USER_RESULT 3
// the player has gone past ONLINE_USER_RESULT, and online_step checks
// logon_services. a service that fails makes the state ONLINE_LOGON_FAILED
#define ONLINE_SERVICES 4
#define ONLINE_LOGGED_ON 5 // the step before ONLINE_READY
#define ONLINE_READY 6 // logged on, with no request running
#define ONLINE_ROWS_READING 7
#define ONLINE_ROWS_FAILED 8
// the same for a read of given users' statistics, which nothing starts
#define ONLINE_STATS_READING 9
#define ONLINE_STATS_FAILED 10
#define ONLINE_ROWS_READ 11 // the read succeeded
#define ONLINE_POSTING 12
#define ONLINE_POST_FAILED 13
#define ONLINE_POSTED 14
#define ONLINE_LOST 15 // the session failed after a user had logged on

// what online_status_kind returns
// Xbox Live can't be reached, or the connection was lost
#define ONLINE_STATUS_NO_SERVICE 0
#define ONLINE_STATUS_UPDATE 1 // the title must be updated
#define ONLINE_STATUS_BUSY 2
#define ONLINE_STATUS_DUPLICATE_LOGON 3 // the user logged on elsewhere
#define ONLINE_STATUS_ACCOUNT 4 // the user's account requires management
#define ONLINE_STATUS_MESSAGE 5 // the user has a message to read
// Xbox Live doesn't know the account, or refuses its key
#define ONLINE_STATUS_INVALID_USER 6
#define ONLINE_STATUS_LOGON_BACK 7 // the failure 0x8015300f
#define ONLINE_STATUS_NO_ROW 8 // the user has no row on the leaderboard
#define ONLINE_STATUS_OTHER 9 // any other status, 0 among them

#define LOGON_SERVICES 4

// a copy of a user's identity, which outlives the logon
struct OnlineIdentity {
    XUID xuid;
    char name[XONLINE_GAMERTAG_SIZE]; // the gamertag. its last byte is 0
};

extern int online_started; // 1 once online_start has succeeded
extern int online_logged_on; // 1 while the logon holds every service
extern int online_state; // an ONLINE_ state
// state to resume after a request completes or the player dismisses an error or
// ONLINE_USER_RESULT
extern int online_state_back;
// the last HRESULT kept: a failure's, a finished post's, or the user's hr at
// ONLINE_USER_RESULT. a link that drops leaves it as it was, as does an
// online_start that fails
extern unsigned int online_status;
// 1 while the Ethernet link is up. online_step asks once a second
extern int online_link;
// the users the console can log on. online_start reads them. the logon screen
// reads them again when a memory unit comes or goes
extern XONLINE_USER online_users[XONLINE_MAX_STORED_ONLINE_USERS];
extern DWORD online_user_count;
// the logon's users by port, in XOnline's memory, or null
extern XONLINE_USER *logon_users;
extern int logon_port; // the port of the user logged on
// the logon's task, or null. it runs for as long as the user is logged on
extern XONLINETASK_HANDLE logon_task;
extern XONLINETASK_HANDLE stats_task; // a request's task, or null
extern SOCKET online_socket; // nothing sends or receives on it
// the ids of the services a logon asks for
extern const unsigned long logon_services[LOGON_SERVICES];
extern int unread_447bb0; // always -1

// the user logged on, or null
inline XONLINE_USER *online_logon_user(void)
{
    if (logon_users) {
        return &logon_users[logon_port];
    }
    return 0;
}
// the gamertag of the user logged on, or null
inline const char *online_logon_user_name(void)
{
    if (logon_users) {
        return logon_users[logon_port].szGamertag;
    }
    return 0;
}

// start the session, and read online_users. it blocks until the console has
// enumerated its devices. it returns &online_started, or null when XNet,
// Winsock or the socket fails. a failure of XOnlineStartup goes unnoticed.
// online_shut_down ends what a failed start leaves running.
//
// end an earlier session with online_shut_down first, or its tasks stay open
int *online_start(void);
// take a step of the session. call it once a step. online_state doesn't move
// while the link is down or online_started is 0. nothing uses the result
long online_step(void);
// start to log on the user at index in online_users, at port, 0 to 3. it
// returns logon_task, or null. when XOnline refuses, online_state becomes
// ONLINE_LOGON_FAILED. when index is past the users, nothing changes.
//
// if logon_users is set, call online_logoff first, or the logon stays
// ONLINE_LOGGING_ON until it fails
XONLINETASK_HANDLE online_logon(unsigned int index, int port);
// log the user off, which makes online_state ONLINE_IDLE. it doesn't close a
// request's task, and the next request writes over that task's handle
void online_logoff(void);
// compare XONLINE_PASSCODE_LENGTH presses in order against the passcode for
// online_users[index]. each entry is one PAD_ button. return false for an
// invalid index. a user with no passcode always matches. all other users
// require a non-null buttons array. black and white match any press in their
// position
bool online_user_passcode_matches(unsigned int index,
                                  const unsigned int *buttons);
// the ONLINE_STATUS_ kind of online_status
int online_status_kind(void);
// reboot into the title's update, which gets context and size bytes of data,
// 0xbe4 at most. for null data or a size of 0 it gets context alone. the call
// returns only when the reboot fails.
//
// with any data the update gets all 0xbe4 bytes, and those past size are
// garbage
void online_title_update(int context, const void *data, unsigned short size);
// the online_users index of the user with xuid's id and guest number, or -1
int online_user_find(const XUID *xuid);
// end the session: log the user off, close the tasks and the socket, and clean
// up the libraries. it is safe when no session has started. online_started
// stays as it was
void online_shut_down(void);

#endif
