// per-player friends and mute lists and the tasks that refresh them
#ifndef XONLINE_PRESENCE_H
#define XONLINE_PRESENCE_H

#include <xonline.h>
#include "xonline/cache.h"

struct XoMessageList;
struct XoMutelistUser;
struct XoPeerSession;

// the kinds of presence task, each with a continue of its own
enum XoPresenceTaskKind {
    XO_PRESENCE_SESSION,
    XO_PRESENCE_LOGON,
    XO_PRESENCE_REQUESTS,
    XO_PRESENCE_FRIENDS,
    XO_PRESENCE_MUTELIST_WRITE,
    XO_PRESENCE_MUTELIST_READ
};

// each type of presence task uses a subset of these states
enum XoPresenceTaskState {
    XO_PRESENCE_STATE_START, // wait for another task to release the cache
    XO_PRESENCE_STATE_OPENING, // wait for the caches to open
    XO_PRESENCE_STATE_READING, // read a cached list
    XO_PRESENCE_STATE_FLUSHING, // save and close the caches
    XO_PRESENCE_STATE_POSTING, // wait for the logon POST to finish
    // closing the friends task ends polling and saves the list
    XO_PRESENCE_STATE_POLLING,
    XO_PRESENCE_STATE_POLL_ENDING, // the last poll. nothing sets it
    // wait for more mute list changes to write
    XO_PRESENCE_STATE_IDLE,
    // the friends task reopens the cache to save the list
    XO_PRESENCE_STATE_SAVE,
    XO_PRESENCE_STATE_SAVE_OPENING,
    XO_PRESENCE_STATE_UPDATING, // write a list to the cache
    XO_PRESENCE_STATE_SAVE_FLUSHING,
    XO_PRESENCE_STATE_DONE
};

// the most friends and muted users a list holds
#define XO_FRIENDS 100
#define XO_MUTED_USERS 250

// the version of a list whose cache is up to date already. the logon frees such
// a list without writing it
#define XO_LIST_AS_CACHED ((DWORD) - 1)

// version for a friend known only from a presence update, until the service
// supplies a version
#define XO_FRIEND_ADDED ((DWORD) - 1)
// the version of a friend marked as removed. the library marks none itself
#define XO_FRIEND_REMOVED ((DWORD) - 2)

// a user's result from the presence logon. it marks the user's messages stale,
// and isn't copied to the user's hr
#define XO_S_PRESENCE_USER_NOTICE ((HRESULT)0x001512f1L)

// the logon fails with XONLINE_E_LOGON_SERVERS_TOO_BUSY
#define XO_E_PRESENCE_BUSY ((HRESULT)0x80152001L)
// the logon is gone. it fails with XONLINE_E_LOGON_CONNECTION_LOST, and its
// service tickets are deleted from their cache
#define XO_E_PRESENCE_DROPPED ((HRESULT)0x80152005L)
#define XO_E_PRESENCE_NO_BUFFERS ((HRESULT)0x80152006L) // WSAENOBUFS
// a friend request's results for ERROR_USER_EXISTS and ERROR_NO_SUCH_USER
#define XO_E_PRESENCE_USER_EXISTS ((HRESULT)0x80152007L)
#define XO_E_PRESENCE_NO_SUCH_USER ((HRESULT)0x80152008L)

// a request a presence task has posted
struct XoPresenceRequest {
    XONLINETASK_HANDLE task;
    XoPresenceRequest *next;
    void *buffer; // the request's own, or null
    // CXo::heap_alloc made the request and its buffer, not CXo::mem_alloc
    BOOL from_heap;
};

struct XoPresenceTask {
    XONLINETASK_CONTEXT context;
    XoPresenceTaskKind kind;
    XoPresenceTaskState state;
    DWORD user; // user index within this logon
    XoPresenceRequest *requests;
    XoCacheItem cache_item;
    void *list; // friends list or mute list being read or written
    // time of last failure from GetTickCount, or 0. wait 30 seconds before
    // polling again
    DWORD failure_time;
    XoPeerSession *session; // optional destination for a session reply
    XONLINE_USER *users; // four user slots for this logon
    BYTE *message;
    DWORD message_length;
    BYTE *reply;
    DWORD reply_size;
    // destination for up to XO_MUTED_USERS mute list entries
    XoMutelistUser *users_out;
    union {
        DWORD *count_out; // number of muted users returned
        // the slot that xnet_user_event_add gave a friends task, or 0
        DWORD xnet_event_slot;
    };
    BOOL holds_friends_cache;
    BOOL holds_mutelists_cache;
    // the friends task checks this optional task alongside its polls and sets
    // XO_PRESENCE_USER_CHANGED when results arrive. the game leaves it null
    XONLINETASK_HANDLE change_task;
};

// a change to a user's mute list, still to be written
struct XoMutelistChange {
    BOOL add; // FALSE to remove user_id
    ULONGLONG user_id;
    XoMutelistChange *next;
};

struct XoMutelistUser {
    XUID xuid;
    DWORD unk_c;
};

// a user's mute list, as its cache keeps it
struct XoMutelist {
    ULONGLONG user_id;
    // the service's version, raised by 1 for each user added or removed here,
    // or XO_LIST_AS_CACHED. 0 has the next logon fetch the list again
    DWORD version;
    WORD count;
    BYTE unk_e[0x22];
    XoMutelistUser users[XO_MUTED_USERS];
};

// a friends list as its cache keeps it, in CXo::friend_compare's order
struct XoFriendList {
    ULONGLONG user_id;
    // the service's version, raised by 1 for each friend change that a poll
    // brings and the list takes, or XO_LIST_AS_CACHED. 0 has the next logon
    // fetch the list again
    DWORD version;
    WORD count;
    BYTE unk_e[0x22];
    XONLINE_FRIEND friends[XO_FRIENDS];
};

// return the throttle kind of a presence request, by its message's type
DWORD xo_presence_throttle_kind(DWORD type);

// XoPresenceUser.flags
#define XO_PRESENCE_USER_LOGGED_ON 0x1
#define XO_PRESENCE_USER_STARTED 0x2 // nothing tests it
#define XO_PRESENCE_USER_CHANGED 0x8 // the friends task has news to report
// the friends task does more than poll. nothing tests it
#define XO_PRESENCE_USER_TASK_BUSY 0x10
// the friends task may report its news, as XONLINETASK_S_RESULTS_AVAIL. it is
// set once bits 0 and 1 of the second word of the user's XNet attributes are
// clear
#define XO_PRESENCE_USER_REPORTING 0x20
#define XO_PRESENCE_USER_MESSAGES_STALE 0x40 // to be fetched whole again
#define XO_PRESENCE_USER_FIRST_POLL 0x80 // messaging hasn't polled it yet

#pragma pack(push, 4)

// what presence and messaging keep of a logon user. it owns its lists
struct XoPresenceUser {
    // the presence logon keeps the number of the user's request in
    // dwUserFlags, to match the reply to the user
    XUID xuid;
    union {
        DWORD flags; // XO_PRESENCE_USER_ bits
        struct {
            DWORD unk_c_0 : 4;
            // XO_PRESENCE_USER_TASK_BUSY
            // @hack type: a separate bit field holds this bit, though flags and
            // XO_PRESENCE_USER_TASK_BUSY can reach it
            DWORD task_busy : 1;
            DWORD unk_c_5 : 27;
        };
    };
    DWORD unk_10;
    ULONGLONG session;
    ULONGLONG previous_session;
    BYTE unk_24[4];
    XoMutelistChange *mutelist_changes;
    XoFriendList *friends;
    XoMutelist *mutelist;
    XoPresenceTask *task; // optional friends task for this user
    XoMessageList *messages;
    // an XO_MESSAGE_KIND_4 message zeroes *word. nothing in the game sets it
    DWORD *word;
    // optional messaging task completed by the presence service's reply to a
    // friend request. the game leaves it null
    XONLINETASK_HANDLE friend_request_task;
    DWORD unk_44;
};

#pragma pack(pop)

#endif
