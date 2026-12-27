// presence polling keeps each player's cached friends and mute lists up to date

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xnet/xnet.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/logon.h"
#include "xonline/messaging.h"
#include "xonline/notify.h"
#include "xonline/presence.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/presence/text.inc"

// allocation tags
#define PRESENCE_TASK_TAG 0x1f
#define PRESENCE_BUFFER_TAG 0x20 // a message, a reply, a request's buffer
#define PRESENCE_REQUEST_TAG 0x8021

#define PRESENCE_POST_TIMEOUT 30000 // ms, for each state of a POST

// the bits of dwFriendState that an invite sets, whichever side sent it
#define FRIEND_INVITE_FLAGS                                                    \
    (XONLINE_FRIENDSTATE_FLAG_SENTINVITE |                                     \
     XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE |                                 \
     XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED |                                 \
     XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED)
// the bits that a friend request sets. a valid friend has at most one
#define FRIEND_REQUEST_FLAGS                                                   \
    (XONLINE_FRIENDSTATE_FLAG_SENTREQUEST |                                    \
     XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST)

#define FRIEND_GAMERTAG_SIZE sizeof(((XONLINE_FRIEND *)0)->szGamertag)

#pragma pack(push, 1)

// what a message to or from the presence service begins with
struct XoPresenceHead {
    DWORD type;
    DWORD length; // byte count following the header
    DWORD number; // request number from CXo::request_number
    BYTE online_id[20]; // console ID from xnet_logon_poll
};
struct XoPresencePoll {
    XoPresenceHead head;
    ULONGLONG user_id;
    WORD bit; // index of the user attribute bit that triggered this poll
    DWORD unk_2a; // sent as 0
    WORD unk_2e; // sent as 0x14
    DWORD unk_30; // sent as 0x800
};

struct XoPeerSessionReply {
    XoPresenceHead head;
    BYTE unk_20[8];
    DWORD unk_28; // for XoPeerSession.unk_c
    DWORD unk_2c; // for XoPeerSession.unk_10
    DWORD unk_30; // for XoPeerSession.unk_14
    XNADDR address;
    XNKID key_id;
    XNKEY key;
};

// per-user presence logon request followed by the gamertag
struct XoPresenceLogon {
    XoPresenceHead head;
    ULONGLONG user_id;
    WORD name_length; // gamertag size including the terminating zero
    XNADDR address; // console address
    XNKID key_id;
    XNKEY key;
    // send zero for either version to request the entire list
    DWORD friends_version;
    DWORD mutelist_version;
    BYTE unk_6e[8];
    DWORD title_id;
    BYTE unk_7a[0x1e];
};

// per-user reply followed by the friends list and then the muted user IDs
struct XoLogonReply {
    XoPresenceHead head; // with the number of the user's request
    HRESULT result;
    DWORD friends_version;
    WORD friend_count;
    DWORD mutelist_version;
    WORD muted_count;
};

// friend record followed by the gamertag
struct XoListedFriend {
    ULONGLONG user_id;
    WORD name_length;
    BYTE kind;
};

// XNet stores the user attributes from the poll reply. the reply ends with
// count updates of the same kind
struct XoPresenceUpdates {
    XoPresenceHead head;
    ULONGLONG user_id;
    WORD kind;
    HRESULT result;
    BYTE unk_2e[6];
    WORD count;
    BYTE unk_36[4];
    DWORD attr_count; // the words in attrs
    DWORD attrs[1];
};

// what each update begins with
struct XoUpdateHead {
    BYTE unk_0[4];
    WORD length; // the bytes after the head
};

// an update that changes a friend. the gamertag follows it
struct XoFriendChange {
    DWORD version;
    ULONGLONG user_id;
    WORD change;
    HRESULT result;
    WORD name_length;
};

// presence update for a friend. payload stores extra before data, while the
// friend record stores data before extra
struct XoFriendPresence {
    ULONGLONG user_id;
    DWORD title;
    DWORD state;
    ULONGLONG session;
    WORD extra_size;
    WORD data_size;
    BYTE payload[1];
};

// an update with a friend's invite
struct XoFriendInvite {
    ULONGLONG user_id;
    ULONGLONG invite_session;
    DWORD title;
    ULONGLONG invite_time;
};

// an update with a friend's answer to the user's invite
struct XoInviteAnswer {
    ULONGLONG user_id;
    BYTE unk_8[16];
    WORD accepted;
};

#pragma pack(pop)

// what a session task's reply fills. nothing in this build makes such a task,
// or reads one of these
struct XoPeerSession {
    BYTE unk_0[0xc];
    // unk_c to unk_14 are copied from the reply's unk_28 to unk_30
    DWORD unk_c;
    DWORD unk_10;
    DWORD unk_14;
    XNADDR address;
    XNKID key_id;
    XNKEY key;
};

const char *xo_presence_logon_path = PRESENCE_LOGON_PATH_TEXT;

const char *xo_presence_poll_path = PRESENCE_POLL_PATH_TEXT;

// zero indicates a friend with no active session
ULONGLONG xo_no_session;

DWORD xo_presence_throttle_kind(DWORD type)
{
    switch (type) {
    case 0x407:
        return 0;
    case 0x412:
        return 3;
    case 0x413:
        return 4;
    }
    return 1;
}

#define POLL_TYPE 8
#define POLL_THROTTLE_KIND 2

// each task has one set of poll buffers, so only one poll can run per task
HRESULT CXo::presence_poll_send(DWORD user, WORD bit, XoPresenceTask *task)
{
    XoPresenceRequest *request = 0;
    HRESULT hr;
    if (task->message == 0 || task->message_length != sizeof(XoPresencePoll) ||
        task->reply == 0) {
        hr = XONLINE_E_INTERNAL_ERROR;
        goto failed;
    }
    request = (XoPresenceRequest *)heap_alloc(sizeof(XoPresenceRequest),
                                              PRESENCE_REQUEST_TAG);
    if (request == 0) {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    request->buffer = 0;
    request->from_heap = TRUE;
    XoPresencePoll *message;
    message = (XoPresencePoll *)task->message;
    message->head.type = POLL_TYPE;
    message->head.length = sizeof(XoPresencePoll) - sizeof(XoPresenceHead);
    message->head.number = request_number++;
    xnet_logon_poll(message->head.online_id, 0);
    message->user_id = presence[user].xuid.qwUserID;
    message->bit = bit;
    message->unk_2a = 0;
    message->unk_2e = 0x14;
    message->unk_30 = 0x800;
    hr = http_memory_post(XO_SERVICE_PRESENCE, POLL_THROTTLE_KIND,
                          xo_presence_poll_path, task->reply, &task->reply_size,
                          0, 0, task->message, task->message_length,
                          PRESENCE_POST_TIMEOUT, task->context.event, TRUE,
                          &request->task);
    if (hr < 0) {
        goto failed;
    }
    request->next = task->requests;
    task->requests = request;
    goto done;
failed:
    if (request != 0) {
        heap_free(request);
    }
done:
    if (hr == HRESULT_FROM_WIN32(WSAENOBUFS)) {
        hr = XO_E_PRESENCE_NO_BUFFERS;
    }
    return hr;
}

// a session task has one request at most
HRESULT CXo::presence_session_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    HRESULT hr = S_OK;
    BYTE *reply = 0;
    DWORD status = 0;
    ULONGLONG received, content_length;
    if (task->requests != 0) {
        hr = task_continue(task->requests->task);
        if (hr != XONLINETASK_S_RUNNING) {
            if (hr == XONLINETASK_S_SUCCESS) {
                hr = http_results(task->requests->task, &reply, 0, &received,
                                  &content_length, &status, 0);
                if (reply == 0 || status != XO_HTTP_STATUS_OK) {
                    task->failure_time = GetTickCount();
                    hr = XONLINE_E_INTERNAL_ERROR;
                }
            }
            if (hr >= 0) {
                XoPeerSession *session = task->session;
                XoPeerSessionReply *peer = (XoPeerSessionReply *)reply;
                if (session != 0) {
                    session->unk_c = peer->unk_28;
                    session->unk_10 = peer->unk_2c;
                    session->unk_14 = peer->unk_30;
                    session->address = peer->address;
                    session->key_id = peer->key_id;
                    session->key = peer->key;
                }
            }
            // @hack redundant: requests tested again
            if (task->requests != 0) {
                if (task->requests->buffer != 0) {
                    mem_free(task->requests->buffer, PRESENCE_BUFFER_TAG);
                }
                task_close(task->requests->task);
                mem_free(task->requests, PRESENCE_REQUEST_TAG);
                task->requests = 0;
            }
        }
    }
    return hr;
}

// return S_FALSE if another task has the friends cache open. the task that
// opens the cache runs its requests through friends_cache_task
HRESULT CXo::friends_cache_open(XoPresenceTask *task)
{
    if (task->holds_friends_cache) {
        return S_OK;
    }
    if (friends_cache == 0) {
        HRESULT hr = cache_open(XO_CACHE_FRIENDS, 0, task->context.event, TRUE,
                                &friends_cache, &friends_cache_task);
        if (hr < 0) {
            return hr;
        }
        task->holds_friends_cache = TRUE;
        return S_OK;
    }
    return S_FALSE;
}

// start saving and closing the cache. friends_cache_task reports the result
// write's result
HRESULT CXo::friends_cache_flush(XoPresenceTask *task)
{
    HRESULT hr = S_OK;
    if (task->holds_friends_cache) {
        hr = cache_save_and_close(friends_cache,
                                  (CXoCacheRequest *)friends_cache_task);
        friends_cache = 0;
    }
    return hr;
}

// start a flush if needed and wait for it. delete the cache file on failure
void CXo::friends_cache_close(XoPresenceTask *task)
{
    HRESULT hr = S_OK;
    if (task->holds_friends_cache) {
        task->holds_friends_cache = FALSE;
        if (friends_cache != 0 && friends_cache_task != 0) {
            // @bug memory: a write that fails to start has freed the cache,
            // and cache_close below reads it, and can free it again. a logon
            // that fails while it holds the cache comes here
            hr = cache_save_and_close(friends_cache,
                                      (CXoCacheRequest *)friends_cache_task);
            if (hr >= 0) {
                friends_cache = 0;
                do {
                    hr = task_continue(friends_cache_task);
                } while (hr == XONLINETASK_S_RUNNING);
            }
        }
        if (friends_cache != 0) {
            cache_close(friends_cache);
            friends_cache = 0;
        }
        if (friends_cache_task != 0) {
            task_close(friends_cache_task);
            friends_cache_task = 0;
        }
        if (hr < 0) {
            cache_delete(XO_CACHE_FRIENDS);
        }
    }
}

// the mute lists' cache works as the friends' does
HRESULT CXo::mutelists_cache_open(XoPresenceTask *task)
{
    if (task->holds_mutelists_cache) {
        return S_OK;
    }
    if (mutelists_cache == 0) {
        HRESULT hr = cache_open(XO_CACHE_MUTELISTS, 0, task->context.event,
                                TRUE, &mutelists_cache, &mutelists_cache_task);
        if (hr < 0) {
            return hr;
        }
        task->holds_mutelists_cache = TRUE;
        return S_OK;
    }
    return S_FALSE;
}

HRESULT CXo::mutelists_cache_flush(XoPresenceTask *task)
{
    HRESULT hr = S_OK;
    if (task->holds_mutelists_cache) {
        hr = cache_save_and_close(mutelists_cache,
                                  (CXoCacheRequest *)mutelists_cache_task);
        mutelists_cache = 0;
    }
    return hr;
}

void CXo::mutelists_cache_close(XoPresenceTask *task)
{
    HRESULT hr = S_OK;
    if (task->holds_mutelists_cache) {
        task->holds_mutelists_cache = FALSE;
        if (mutelists_cache != 0 && mutelists_cache_task != 0) {
            // @bug memory: as friends_cache_close's, through mutelists_cache
            hr = cache_save_and_close(mutelists_cache,
                                      (CXoCacheRequest *)mutelists_cache_task);
            if (hr >= 0) {
                mutelists_cache = 0;
                do {
                    hr = task_continue(mutelists_cache_task);
                } while (hr == XONLINETASK_S_RUNNING);
            }
        }
        if (mutelists_cache != 0) {
            cache_close(mutelists_cache);
            mutelists_cache = 0;
        }
        if (mutelists_cache_task != 0) {
            task_close(mutelists_cache_task);
            mutelists_cache_task = 0;
        }
        if (hr < 0) {
            cache_delete(XO_CACHE_MUTELISTS);
        }
    }
}

static __forceinline void presence_request_free(CXo *xo,
                                                XoPresenceRequest *request)
{
    if (request->from_heap) {
        if (request->buffer != 0) {
            xo->heap_free(request->buffer);
        }
        xo->heap_free(request);
    } else {
        if (request->buffer != 0) {
            xo->mem_free(request->buffer, PRESENCE_BUFFER_TAG);
        }
        xo->mem_free(request, PRESENCE_REQUEST_TAG);
    }
}

// run the task's requests, and free those that end. it stops at a failure and
// returns it, or else returns the last request's result
HRESULT CXo::presence_requests_run(XoPresenceTask *task)
{
    HRESULT hr = S_OK;
    DWORD status = 0;
    XoPresenceRequest *previous = 0;
    XoPresenceRequest *request = task->requests;
    while (request != 0) {
        hr = task_continue(request->task);
        if (hr == XONLINETASK_S_RUNNING) {
            previous = request;
            request = request->next;
            continue;
        }
        if (hr == XONLINETASK_S_SUCCESS) {
            hr = http_results(request->task, 0, 0, 0, 0, &status, 0);
            if (hr >= 0 && status != XO_HTTP_STATUS_OK) {
                hr = E_FAIL;
            }
        }
        XoPresenceRequest *ended = request;
        request = request->next;
        if (previous == 0) {
            task->requests = request;
        } else {
            previous->next = request;
        }
        task_close(ended->task);
        presence_request_free(this, ended);
        if (hr < 0) {
            break;
        }
    }
    return hr;
}

// free all that task holds, but not its record
void CXo::presence_task_cleanup(XoPresenceTask *task)
{
    if (task == 0) {
        return;
    }
    while (task->requests != 0) {
        task_close(task->requests->task);
        XoPresenceRequest *request = task->requests;
        task->requests = request->next;
        presence_request_free(this, request);
    }
    friends_cache_close(task);
    mutelists_cache_close(task);
    if (task->change_task != 0) {
        task_close(task->change_task);
        task->change_task = 0;
    }
    if (task->list != 0) {
        mem_free_untagged(task->list);
        task->list = 0;
    }
    if (task->message != 0) {
        mem_free(task->message, PRESENCE_BUFFER_TAG);
        task->message = 0;
        task->message_length = 0;
    }
    if (task->reply != 0) {
        mem_free(task->reply, PRESENCE_BUFFER_TAG);
        task->reply = 0;
        task->reply_size = 0;
    }
    if (task->kind == XO_PRESENCE_FRIENDS && task->xnet_event_slot != 0) {
        xnet_user_event_remove(task->user, task->xnet_event_slot);
        task->xnet_event_slot = 0;
    }
    task->state = XO_PRESENCE_STATE_DONE;
}

// the close of every kind but XO_PRESENCE_FRIENDS
void CXo::presence_task_close(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    if (task == mutelist_write_task) {
        mutelist_write_task = 0;
    } else if (task == presence_task) {
        presence_task = 0;
    }
    presence_task_cleanup(task);
    mem_free(task, PRESENCE_TASK_TAG);
}

BOOL CXo::presence_user_has_task(DWORD user)
{
    return presence[user].task != 0;
}

// return the matching user or a pointer one past the end of presence
XoPresenceUser *CXo::presence_user_find(ULONGLONG user_id)
{
    DWORD i;
    for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        if (presence[i].xuid.qwUserID == user_id) {
            break;
        }
    }
    return &presence[i];
}

// return XONLINE_MAX_LOGON_USERS if no user matches
DWORD CXo::presence_user_index(ULONGLONG user_id)
{
    DWORD i;
    for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        if (presence[i].xuid.qwUserID == user_id) {
            break;
        }
    }
    return i;
}

// find the user whose part of the presence logon had number, or null
XoPresenceUser *CXo::presence_user_find_by_request(DWORD number)
{
    for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        if (presence[i].xuid.dwUserFlags == number) {
            return &presence[i];
        }
    }
    return 0;
}

// poll for one of the user's attribute bits that are set, if any. the reply
// brings the attributes anew
HRESULT CXo::presence_poll(XoPresenceTask *task)
{
    DWORD attr = xnet_user_attr1_get(task->user);
    // @hack spelling: else follows each return. the ifs can stand alone
    if (attr & 1 << 0) {
        return presence_poll_send(task->user, 0, task);
    } else if (attr & 1 << 1) {
        return presence_poll_send(task->user, 1, task);
    } else if (attr & 1 << 3) {
        return presence_poll_send(task->user, 3, task);
    } else if (attr & 1 << 4) {
        return presence_poll_send(task->user, 4, task);
    } else if (attr & 1 << 2) {
        return presence_poll_send(task->user, 2, task);
    } else {
        return S_OK;
    }
}

// copy count IDs into list and advance *cursor past them. if the IDs extend
// past end, return XONLINE_E_OVERFLOW with list partially filled
HRESULT CXo::mutelist_parse(XoMutelist *list, WORD count, DWORD version,
                            const BYTE **cursor, const BYTE *end)
{
    if (count > XO_MUTED_USERS) {
        return XONLINE_E_OVERFLOW;
    }
    list->count = count;
    list->version = version;
    DWORD i;
    for (i = 0; i < count; i++) {
        const ULONGLONG *user_id = (const ULONGLONG *)*cursor;
        *cursor += sizeof(ULONGLONG);
        if (*cursor > end) {
            return XONLINE_E_OVERFLOW;
        }
        list->users[i].xuid.qwUserID = *user_id;
    }
    for (; i < XO_MUTED_USERS; i++) {
        list->users[i].xuid.qwUserID = 0;
    }
    return S_OK;
}

// the users that a full mute list drops from its front to make room
#define MUTED_USERS_DROPPED 25

HRESULT CXo::mutelist_add(XoMutelist *list, ULONGLONG user_id)
{
    DWORD i;
    // @bug logic: the drop comes before the search, so a full list that holds
    // user_id already loses MUTED_USERS_DROPPED users too, and keeps its
    // version. only the write task adds, and nothing in the game makes one
    if (list->count >= XO_MUTED_USERS) {
        list->count -= MUTED_USERS_DROPPED;
        for (i = 0; i < list->count; i++) {
            list->users[i].xuid.qwUserID =
                list->users[i + MUTED_USERS_DROPPED].xuid.qwUserID;
        }
    }
    for (i = 0; i < list->count; i++) {
        if (list->users[i].xuid.qwUserID == user_id) {
            return S_OK;
        }
    }
    list->users[i].xuid.qwUserID = user_id;
    list->count++;
    list->version++;
    return S_OK;
}

HRESULT CXo::mutelist_remove(XoMutelist *list, ULONGLONG user_id)
{
    BOOL found = FALSE;
    DWORD i;
    for (i = 0; i < list->count; i++) {
        if (list->users[i].xuid.qwUserID == user_id) {
            i++;
            found = TRUE;
            break;
        }
    }
    for (; i < list->count; i++) {
        list->users[i - 1].xuid.qwUserID = list->users[i].xuid.qwUserID;
    }
    if (found == TRUE) {
        list->count--;
        list->version++;
    } else {
        list->version = 0;
    }
    return S_OK;
}

BOOL CXo::friend_list_is_valid(XoFriendList *list, BOOL pending_allowed)
{
    if (list == 0) {
        return FALSE;
    }
    if (list->count > XO_FRIENDS) {
        return FALSE;
    }
    for (DWORD i = 0; i < list->count; i++) {
        XONLINE_FRIEND *entry = &list->friends[i];
        if (entry->xuid.qwUserID == 0) {
            return FALSE;
        }
        if (!pending_allowed && (entry->version == XO_FRIEND_ADDED ||
                                 entry->version == XO_FRIEND_REMOVED)) {
            return FALSE;
        }
        if (entry->xuid.dwUserFlags & XONLINE_USER_GUEST_MASK) {
            return FALSE;
        }
        if (entry->szGamertag[0] == 0 && entry->version != XO_FRIEND_ADDED) {
            return FALSE;
        }
        if ((entry->dwFriendState & FRIEND_REQUEST_FLAGS) ==
            FRIEND_REQUEST_FLAGS) {
            return FALSE;
        }
    }
    return TRUE;
}

BOOL CXo::mutelist_is_valid(XoMutelist *list)
{
    if (list == 0) {
        return FALSE;
    }
    if (list->count > XO_MUTED_USERS) {
        return FALSE;
    }
    for (DWORD i = 0; i < list->count; i++) {
        if (list->users[i].xuid.qwUserID == 0) {
            return FALSE;
        }
        if (list->users[i].xuid.dwUserFlags & XONLINE_USER_GUEST_MASK) {
            return FALSE;
        }
    }
    return TRUE;
}

void CXoNotify::user_reset(DWORD user)
{
    users[user].sequences_reset();
}

HRESULT CXo::presence_startup()
{
    presence_task = 0;
    mutelist_write_task = 0;
    friends_cache = 0;
    friends_cache_task = 0;
    mutelists_cache = 0;
    mutelists_cache_task = 0;
    request_number = 1;
    for (int i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        memset(&presence[i], 0, sizeof(presence[i]));
        // @hack redundant: flags is zero after memset, so the |= can be =
        presence[i].flags |= XO_PRESENCE_USER_STARTED;
    }
    XNetRandom(presence_key_id.ab, sizeof(presence_key_id));
    XNetRandom(presence_key.ab, sizeof(presence_key));
    presence_key_id.ab[0] =
        (presence_key_id.ab[0] & ~XNET_XNKID_MASK) | XNET_XNKID_ONLINE_PEER;
    return S_OK;
}

#define PRESENCE_WORD_TAG 0x80a6 // XoPresenceUser.word's allocation

void CXo::presence_cleanup()
{
    if (presence_task != 0) {
        presence_task_cleanup(presence_task);
        presence_task = 0;
    }
    if (mutelist_write_task != 0) {
        presence_task_cleanup(mutelist_write_task);
        mutelist_write_task = 0;
    }
    if (mutelists_cache_task != 0) {
        task_close(mutelists_cache_task);
        mutelists_cache_task = 0;
    }
    if (mutelists_cache != 0) {
        cache_close(mutelists_cache);
        mutelists_cache = 0;
    }
    if (friends_cache_task != 0) {
        task_close(friends_cache_task);
        friends_cache_task = 0;
    }
    if (friends_cache != 0) {
        cache_close(friends_cache);
        friends_cache = 0;
    }
    for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        if (presence[i].friends != 0) {
            mem_free_untagged(presence[i].friends);
            presence[i].friends = 0;
        }
        if (presence[i].mutelist != 0) {
            mem_free_untagged(presence[i].mutelist);
            presence[i].mutelist = 0;
        }
        if (presence[i].task != 0) {
            presence_task_cleanup(presence[i].task);
            presence[i].task = 0;
        }
        notify.user_reset(i);
        if (presence[i].messages != 0) {
            message_list_free(i, presence[i].messages);
            presence[i].messages = 0;
        }
        if (presence[i].word != 0) {
            mem_free(presence[i].word, PRESENCE_WORD_TAG);
            presence[i].word = 0;
        }
    }
    memset(presence, 0, sizeof(presence));
}

HRESULT CXo::presence_requests_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    HRESULT hr = presence_requests_run(task);
    if (hr >= 0) {
        hr = task->requests != 0 ? XONLINETASK_S_RUNNING
                                 : XONLINETASK_S_RUNNING_IDLE;
    }
    return hr;
}

// a read waits for the changes still to be written. it runs the write task as
// it waits, and fails with it
HRESULT CXo::mutelist_read_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    BOOL done = FALSE;
    HRESULT hr;
    switch (task->state) {
    case XO_PRESENCE_STATE_START:
        // @bug logic: only user 0's changes are tested for, so a read of
        // another user's list can miss some. nothing in the game makes the read
        // task
        if (mutelist_write_task != 0 && presence[0].mutelist_changes != 0) {
            hr = task_continue(&mutelist_write_task->context);
            SetEvent(task->context.event);
            goto finish;
        }
        hr = mutelists_cache_open(task);
        if (hr != S_OK) {
            if (hr == S_FALSE && mutelist_write_task != 0) {
                hr = task_continue(&mutelist_write_task->context);
            }
            SetEvent(task->context.event);
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_OPENING;
        // fall through
    case XO_PRESENCE_STATE_OPENING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        memset(&task->cache_item, 0, sizeof(task->cache_item));
        task->cache_item.key = (BYTE *)task->list;
        task->cache_item.data = (BYTE *)task->list;
        task->cache_item.data_size = sizeof(XoMutelist);
        hr = cache_lookup(mutelists_cache, &task->cache_item);
        if (hr < 0) {
            goto finish;
        }
        if (task->cache_item.found && task->cache_item.data_pending) {
            hr = cache_retrieve(mutelists_cache,
                                (CXoCacheRequest *)mutelists_cache_task,
                                &task->cache_item);
            if (hr < 0) {
                goto finish;
            }
        }
        task->state = XO_PRESENCE_STATE_READING;
        // fall through
    case XO_PRESENCE_STATE_READING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        if (task->cache_item.found) {
            XoMutelist *list = (XoMutelist *)task->list;
            memcpy(task->users_out, list->users, sizeof(list->users));
            *task->count_out = list->count;
        }
        hr = mutelists_cache_flush(task);
        if (hr < 0) {
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_FLUSHING;
        // fall through
    case XO_PRESENCE_STATE_FLUSHING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        mutelists_cache_close(task);
        task->state = XO_PRESENCE_STATE_DONE;
        // fall through
    case XO_PRESENCE_STATE_DONE:
        hr = XONLINETASK_S_SUCCESS;
        done = TRUE;
        goto finish;
    }
    hr = S_OK;
finish:
    if (hr < 0 || done) {
        presence_task_cleanup(task);
    } else {
        hr = S_OK;
    }
    return hr;
}

#define MUTELIST_CHANGE_TAG 0x8035 // an XoMutelistChange's allocation

// write the users' mutelist_changes to their cached lists, a user at a time.
// without any, the task idles until there are more
HRESULT CXo::mutelist_write_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    HRESULT hr;
    presence_requests_run(task);
    switch (task->state) {
    case XO_PRESENCE_STATE_UPDATING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        // the cache stays open for the next user with changes
        for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].mutelist_changes != 0) {
                task->user = i;
                task->state = XO_PRESENCE_STATE_OPENING;
                SetEvent(task->context.event);
                goto finish;
            }
        }
        hr = mutelists_cache_flush(task);
        if (hr < 0) {
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_FLUSHING;
        // fall through
    case XO_PRESENCE_STATE_FLUSHING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        mutelists_cache_close(task);
        task->state = XO_PRESENCE_STATE_IDLE;
        break;
    case XO_PRESENCE_STATE_IDLE: {
        DWORD i;
        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].mutelist_changes != 0) {
                task->state = XO_PRESENCE_STATE_START;
                task->user = i;
                break;
            }
        }
        if (i >= XONLINE_MAX_LOGON_USERS) {
            break;
        }
    }
        // fall through
    case XO_PRESENCE_STATE_START:
        hr = mutelists_cache_open(task);
        if (hr != S_OK) {
            SetEvent(task->context.event);
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_OPENING;
        // fall through
    case XO_PRESENCE_STATE_OPENING:
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        memset(&task->cache_item, 0, sizeof(task->cache_item));
        task->cache_item.key = (BYTE *)task->list;
        task->cache_item.data = (BYTE *)task->list;
        task->cache_item.data_size = sizeof(XoMutelist);
        ((XoMutelist *)task->list)->user_id =
            presence[task->user].xuid.qwUserID;
        // @bug logic: a cache miss leaves the previous user's mute list in
        // place. the task then applies the current user's changes to that list.
        // the game never starts this write task
        hr = cache_lookup(mutelists_cache, &task->cache_item);
        if (hr < 0) {
            goto finish;
        }
        if (task->cache_item.found && task->cache_item.data_pending) {
            hr = cache_retrieve(mutelists_cache,
                                (CXoCacheRequest *)mutelists_cache_task,
                                &task->cache_item);
            if (hr < 0) {
                goto finish;
            }
        } else {
            SetEvent(task->context.event);
        }
        task->state = XO_PRESENCE_STATE_READING;
        break;
    case XO_PRESENCE_STATE_READING: {
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        XoMutelist *list = (XoMutelist *)task->list;
        while (presence[task->user].mutelist_changes != 0) {
            XoMutelistChange *change = presence[task->user].mutelist_changes;
            presence[task->user].mutelist_changes = change->next;
            if (change->add) {
                mutelist_add(list, change->user_id);
            } else {
                mutelist_remove(list, change->user_id);
            }
            mem_free(change, MUTELIST_CHANGE_TAG);
        }
        if (!mutelist_is_valid(list)) {
            list->version = 0;
        }
        hr = cache_update(mutelists_cache,
                          (CXoCacheRequest *)mutelists_cache_task, task->list,
                          task->list, TRUE);
        if (hr < 0) {
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_UPDATING;
        break;
    }
    }
    hr = S_OK;
finish:
    if (hr >= 0) {
        hr = S_OK;
        if ((task->requests == 0 && task->state == XO_PRESENCE_STATE_IDLE) ||
            task->state == XO_PRESENCE_STATE_DONE) {
            hr = XONLINETASK_S_RUNNING_IDLE;
        }
    } else {
        presence_task_cleanup(task);
    }
    return hr;
}

// the order of a friends list. a friend just added comes last. of the others,
// those that invited the user come first, then those that accepted an invite,
// those with one unanswered, requests received, and requests sent. friends
// online come next, those in this title first. gamertags settle the rest
int CXo::friend_compare(const XONLINE_FRIEND *first,
                        const XONLINE_FRIEND *second)
{
    int difference = (first->version == XO_FRIEND_ADDED) -
                     (second->version == XO_FRIEND_ADDED);
    if (difference != 0) {
        return difference;
    }
    DWORD first_state = first->dwFriendState;
    DWORD second_state = second->dwFriendState;
    if (first_state != second_state) {
        difference = (second_state & XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE) -
                     (first_state & XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE);
        if (difference != 0) {
            return difference;
        }
        difference = (second_state & XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED) -
                     (first_state & XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED);
        if (difference != 0) {
            return difference;
        }
        difference =
            ((second_state & XONLINE_FRIENDSTATE_FLAG_SENTINVITE) &&
             !(second_state & XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED)) -
            ((first_state & XONLINE_FRIENDSTATE_FLAG_SENTINVITE) &&
             !(first_state & XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED));
        if (difference != 0) {
            return difference;
        }
        // the flag is bit 31, which would give the difference the wrong sign
        difference =
            ((second_state & XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST) >> 1) -
            ((first_state & XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST) >> 1);
        if (difference != 0) {
            return difference;
        }
        difference = (second_state & XONLINE_FRIENDSTATE_FLAG_SENTREQUEST) -
                     (first_state & XONLINE_FRIENDSTATE_FLAG_SENTREQUEST);
        if (difference != 0) {
            return difference;
        }
    }
    int first_online = first->dwFriendState & XONLINE_FRIENDSTATE_FLAG_ONLINE;
    if (first->dwFriendState & XONLINE_FRIENDSTATE_FLAG_CLOAKED) {
        first_online = 0;
    }
    int second_online = second->dwFriendState & XONLINE_FRIENDSTATE_FLAG_ONLINE;
    if (second->dwFriendState & XONLINE_FRIENDSTATE_FLAG_CLOAKED) {
        second_online = 0;
    }
    difference = second_online - first_online;
    if (difference != 0) {
        return difference;
    }
    if (first->dwTitleID != title_id) {
        first_online = 0;
    }
    if (second->dwTitleID != title_id) {
        second_online = 0;
    }
    difference = second_online - first_online;
    if (difference != 0) {
        return difference;
    }
    return _stricmp(first->szGamertag, second->szGamertag);
}

// the first pass puts the minimum entry at index zero. it serves as a sentinel
// for the insertion sort
HRESULT CXo::friends_sort(XoFriendList *list)
{
    if (list == 0) {
        return S_OK;
    }
    XONLINE_FRIEND *friends = list->friends;
    // @hack redundant: friends points to an array in list and cannot be null.
    // count is unsigned, so <= 0 is equivalent to == 0
    if (friends == 0 || list->count <= 0 || list->count > XO_FRIENDS) {
        return S_OK;
    }
    DWORD count = list->count;
    for (DWORD i = count - 1; i > 0; i--) {
        if (friend_compare(&friends[i - 1], &friends[i]) > 0) {
            XONLINE_FRIEND swap = friends[i - 1];
            friends[i - 1] = friends[i];
            friends[i] = swap;
        }
    }
    for (DWORD i = 2; i < count; i++) {
        XONLINE_FRIEND moving = friends[i];
        DWORD j;
        for (j = i; friend_compare(&moving, &friends[j - 1]) < 0; j--) {
            friends[j] = friends[j - 1];
        }
        friends[j] = moving;
    }
    return S_OK;
}

// restore the sort order after the friend at index changes
HRESULT CXo::friend_reposition(XoFriendList *list, DWORD index)
{
    if (list == 0) {
        return S_OK;
    }
    XONLINE_FRIEND *friends = list->friends;
    // @hack redundant: an array tested for null
    if (friends == 0) {
        return S_OK;
    }
    DWORD count = list->count;
    if (count <= index) {
        return S_OK;
    }
    XONLINE_FRIEND moved = friends[index];
    DWORD i = index;
    while (i > 0 && friend_compare(&moved, &friends[i - 1]) < 0) {
        friends[i] = friends[i - 1];
        i--;
    }
    while (i < count - 1 && friend_compare(&moved, &friends[i + 1]) > 0) {
        friends[i] = friends[i + 1];
        i++;
    }
    friends[i] = moved;
    return S_OK;
}

// clear the received invite flag when the invite message leaves the list
HRESULT CXo::friends_on_message(void *context, DWORD user, BOOL gone,
                                XoMessageSummary *summary)
{
    if (gone && summary->kind == XO_MESSAGE_KIND_INVITE) {
        XoFriendList *list = presence[user].friends;
        if (list != 0) {
            for (WORD i = 0; i < list->count; i++) {
                if (list->friends[i].xuid.qwUserID == summary->sender_id) {
                    if (list->friends[i].dwFriendState &
                        XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE) {
                        list->friends[i].dwFriendState &=
                            ~XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE;
                        friends_sort(list);
                        presence[user].flags |= XO_PRESENCE_USER_CHANGED;
                        SetEvent(presence[user].task->context.event);
                    }
                    break;
                }
            }
        }
    }
    return S_OK;
}

// wait for the task to save the friends list before closing
void CXo::friends_task_close(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    if (task->state != XO_PRESENCE_STATE_DONE) {
        if (task->state == XO_PRESENCE_STATE_POLLING ||
            task->state == XO_PRESENCE_STATE_POLL_ENDING) {
            task->state = XO_PRESENCE_STATE_SAVE;
        }
        while (task_continue(handle) == XONLINETASK_S_RUNNING) {
        }
    }
    message_handler_remove(&CXo::friends_on_message, 0, task->user, task);
    presence_task_cleanup(task);
    presence[task->user].flags &= ~XO_PRESENCE_USER_TASK_BUSY;
    if (presence[task->user].friends != 0) {
        mem_free_untagged(presence[task->user].friends);
        presence[task->user].friends = 0;
    }
    presence[task->user].task = 0;
    mem_free(task, PRESENCE_TASK_TAG);
}

// XoListedFriend.kind
#define LISTED_FRIEND 0
#define LISTED_REQUEST_SENT 1
#define LISTED_REQUEST_RECEIVED 2

// read count friends into list and advance *cursor past them. an error can
// leave list partially filled
HRESULT CXo::friends_parse(XoFriendList *list, WORD count, DWORD version,
                           const BYTE **cursor, const BYTE *end)
{
    if (count > XO_FRIENDS) {
        return XONLINE_E_OVERFLOW;
    }
    list->version = version;
    list->count = count;
    memset(list->friends, 0, sizeof(list->friends));
    for (DWORD i = 0; i < count; i++) {
        XONLINE_FRIEND *entry = &list->friends[i];
        const XoListedFriend *listed = (const XoListedFriend *)*cursor;
        *cursor += sizeof(XoListedFriend);
        if (*cursor > end) {
            return XONLINE_E_OVERFLOW;
        }
        entry->xuid.qwUserID = listed->user_id;
        if (listed->kind == LISTED_FRIEND) {
            entry->dwFriendState = 0;
        } else if (listed->kind == LISTED_REQUEST_SENT) {
            entry->dwFriendState = XONLINE_FRIENDSTATE_FLAG_SENTREQUEST;
        } else if (listed->kind == LISTED_REQUEST_RECEIVED) {
            entry->dwFriendState = XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST;
        } else {
            return XONLINE_E_INTERNAL_ERROR;
        }
        if (listed->name_length > FRIEND_GAMERTAG_SIZE) {
            return XONLINE_E_OVERFLOW;
        }
        if (*cursor + listed->name_length > end) {
            return XONLINE_E_OVERFLOW;
        }
        memcpy(entry->szGamertag, *cursor, listed->name_length);
        *cursor += listed->name_length;
        entry->version = version;
    }
    if (!friend_list_is_valid(list, FALSE)) {
        return XONLINE_E_INTERNAL_ERROR;
    }
    friends_sort(list);
    return S_OK;
}

// an invite expires when the friend leaves the session. clear all invites
// between the two players once they share a session
HRESULT CXo::friend_presence_set(XoFriendList *list, ULONGLONG id, DWORD title,
                                 DWORD state, ULONGLONG session, WORD data_size,
                                 const BYTE *data, WORD extra_size,
                                 const BYTE *extra)
{
    if (id == 0) {
        return E_INVALIDARG;
    }
    WORD count = list->count;
    DWORD i;
    for (i = 0; i < list->count; i++) {
        if (list->friends[i].xuid.qwUserID == id) {
            break;
        }
    }
    if (i == count) {
        if (count == XO_FRIENDS) {
            i--;
            if (list->friends[i].version == XO_FRIEND_ADDED) {
                memset(&list->friends[i], 0, sizeof(XONLINE_FRIEND));
            } else {
                return E_FAIL;
            }
        } else {
            list->count = count + 1;
        }
        list->friends[i].version = XO_FRIEND_ADDED;
    }
    list->friends[i].xuid.qwUserID = id;
    list->friends[i].dwFriendState =
        (list->friends[i].dwFriendState &
         (FRIEND_INVITE_FLAGS | FRIEND_REQUEST_FLAGS)) |
        state;
    list->friends[i].session = session;
    list->friends[i].dwTitleID = title;
    list->friends[i].data_size = (BYTE)(extra_size + data_size);
    // @hack spelling: memcmp compares session IDs. == and != work directly
    if (memcmp(&list->friends[i].session, &list->friends[i].invite_session,
               sizeof(ULONGLONG)) != 0) {
        list->friends[i].dwFriendState &=
            ~XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE;
    } else if (memcmp(&list->friends[i].session, &xo_no_session,
                      sizeof(ULONGLONG)) != 0) {
        list->friends[i].dwFriendState |=
            XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE;
    }
    if (memcmp(&list->friends[i].session, &xo_no_session, sizeof(ULONGLONG)) !=
        0) {
        DWORD user = presence_user_index(list->user_id);
        if (memcmp(&list->friends[i].session, &presence[user].session,
                   sizeof(ULONGLONG)) == 0) {
            list->friends[i].dwFriendState &= ~FRIEND_INVITE_FLAGS;
        }
    }
    if (data_size > 0 && data != 0) {
        memcpy(list->friends[i].data, data, data_size);
    }
    if (extra_size > 0 && extra != 0) {
        memcpy(list->friends[i].data + data_size, extra, extra_size);
    }
    memset(list->friends[i].data + data_size + extra_size, 0,
           sizeof(list->friends[i].data) - extra_size - data_size);
    friend_reposition(list, i);
    return S_OK;
}

// add or update a friend. ignore older versions unless the existing entry is
// marked XO_FRIEND_ADDED or XO_FRIEND_REMOVED. if the list is full, replace the
// last entry only if marked XO_FRIEND_ADDED. otherwise return E_FAIL
HRESULT CXo::friend_add(XoFriendList *list, ULONGLONG id, const char *gamertag,
                        DWORD length, DWORD state, DWORD version)
{
    DWORD i;
    if (id == 0 || length > FRIEND_GAMERTAG_SIZE || length == 0) {
        return E_INVALIDARG;
    }
    for (i = 0; i < list->count; i++) {
        if (list->friends[i].xuid.qwUserID == id) {
            break;
        }
    }
    if (i == list->count) {
        if (list->count == XO_FRIENDS) {
            i--;
            if (list->friends[i].version == XO_FRIEND_ADDED) {
                memset(&list->friends[i], 0, sizeof(XONLINE_FRIEND));
            } else {
                return E_FAIL;
            }
        } else {
            list->count++;
        }
    }
    if (version < list->friends[i].version &&
        list->friends[i].version != XO_FRIEND_ADDED &&
        list->friends[i].version != XO_FRIEND_REMOVED) {
        return S_OK;
    }
    list->friends[i].xuid.qwUserID = id;
    list->friends[i].dwFriendState =
        (list->friends[i].dwFriendState & ~FRIEND_REQUEST_FLAGS) | state;
    list->friends[i].version = version;
    // @hack redundant: length tested above 0 again
    if (length > 0 && gamertag != 0) {
        memcpy(list->friends[i].szGamertag, gamertag, length);
        if (length < FRIEND_GAMERTAG_SIZE) {
            list->friends[i].szGamertag[length] = 0;
        } else {
            list->friends[i].szGamertag[FRIEND_GAMERTAG_SIZE - 1] = 0;
        }
    }
    if (version != XO_FRIEND_ADDED && version != XO_FRIEND_REMOVED) {
        list->version++;
    }
    friend_reposition(list, i);
    return S_OK;
}

// XO_FRIEND_ADDED and XO_FRIEND_REMOVED mark the entry and clear its invites.
// other versions remove the entry unless it already has a newer version
HRESULT CXo::friend_remove(XoFriendList *list, ULONGLONG id, DWORD version)
{
    for (DWORD i = 0; i < list->count; i++) {
        if (list->friends[i].xuid.qwUserID == id) {
            if (version == XO_FRIEND_ADDED || version == XO_FRIEND_REMOVED) {
                list->friends[i].dwFriendState &= ~FRIEND_INVITE_FLAGS;
                list->friends[i].version = version;
                memset(&list->friends[i].invite_session, 0,
                       sizeof(list->friends[i].invite_session));
                friend_reposition(list, i);
            } else {
                DWORD current = list->friends[i].version;
                if (version < current && current != XO_FRIEND_ADDED &&
                    current != XO_FRIEND_REMOVED) {
                    break;
                }
                for (i++; i < list->count; i++) {
                    memcpy(&list->friends[i - 1], &list->friends[i],
                           sizeof(XONLINE_FRIEND));
                }
                list->count--;
                list->version++;
                memset(&list->friends[list->count], 0, sizeof(XONLINE_FRIEND));
            }
            break;
        }
    }
    return S_OK;
}

void CXo::friend_state_set(XoFriendList *list, ULONGLONG id, DWORD mask,
                           DWORD state)
{
    DWORD count = list->count;
    for (DWORD i = 0; i < count; i++) {
        if (list->friends[i].xuid.qwUserID == id) {
            list->friends[i].dwFriendState =
                (list->friends[i].dwFriendState & ~mask) | state;
            friend_reposition(list, i);
            return;
        }
    }
}

// an invite also updates the recorded title and session for that friend
void CXo::friend_invite_receive(XoFriendList *list, ULONGLONG id, DWORD title,
                                ULONGLONG invite_session, ULONGLONG invite_time)
{
    DWORD count = list->count;
    for (DWORD i = 0; i < count; i++) {
        if (list->friends[i].xuid.qwUserID == id) {
            list->friends[i].dwFriendState |=
                XONLINE_FRIENDSTATE_FLAG_RECEIVEDINVITE;
            list->friends[i].invite_time = invite_time;
            list->friends[i].session = invite_session;
            list->friends[i].dwTitleID = title;
            list->friends[i].invite_session = invite_session;
            friend_reposition(list, i);
            return;
        }
    }
}

// drop the invites that the user has sent, and their answers
void CXo::friends_invites_clear(XoFriendList *list)
{
    for (DWORD i = 0; i < list->count; i++) {
        list->friends[i].dwFriendState &=
            ~(XONLINE_FRIENDSTATE_FLAG_SENTINVITE |
              XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED |
              XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED);
    }
    friends_sort(list);
}

#define LOGON_TYPE 0x401
// reply length excludes the header
#define LOGON_REPLY_FIELDS (sizeof(XoLogonReply) - sizeof(XoPresenceHead))

// log users on to presence if needed. the service returns lists whose versions
// differ from the cached versions. save and free one list at a time. users with
// an active friends task keep their friends list
HRESULT CXo::presence_logon_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    HRESULT hr;
    switch (task->state) {
    case XO_PRESENCE_STATE_UPDATING: {
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        // the last update borrowed it until now
        if (task->list != 0) {
            mem_free_untagged(task->list);
            task->list = 0;
        }
        for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].friends != 0 && !presence_user_has_task(i)) {
                if (presence[i].friends->version != XO_LIST_AS_CACHED) {
                    task->list = presence[i].friends;
                    presence[i].friends = 0;
                    hr = cache_update(friends_cache,
                                      (CXoCacheRequest *)friends_cache_task,
                                      task->list, task->list, TRUE);
                    if (hr < 0) {
                        goto done;
                    }
                    break;
                }
                mem_free_untagged(presence[i].friends);
                presence[i].friends = 0;
            }
            if (presence[i].mutelist != 0) {
                if (presence[i].mutelist->version != XO_LIST_AS_CACHED) {
                    task->list = presence[i].mutelist;
                    presence[i].mutelist = 0;
                    hr = cache_update(mutelists_cache,
                                      (CXoCacheRequest *)mutelists_cache_task,
                                      task->list, task->list, TRUE);
                    if (hr < 0) {
                        goto done;
                    }
                    break;
                }
                mem_free_untagged(presence[i].mutelist);
                presence[i].mutelist = 0;
            }
        }
        if (task->list != 0) {
            break;
        }
        hr = friends_cache_flush(task);
        if (hr < 0) {
            goto done;
        }
        hr = mutelists_cache_flush(task);
        if (hr < 0) {
            goto done;
        }
        task->state = XO_PRESENCE_STATE_FLUSHING;
    }
        // fall through
    case XO_PRESENCE_STATE_FLUSHING:
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        friends_cache_close(task);
        mutelists_cache_close(task);
        task->state = XO_PRESENCE_STATE_DONE;
        // fall through
    case XO_PRESENCE_STATE_DONE:
        hr = XONLINETASK_S_SUCCESS;
        goto done;
    case XO_PRESENCE_STATE_POSTING: {
        BYTE *buffer = 0;
        DWORD status = 0;
        DWORD count = 0;
        ULONGLONG received, content_length;
        DWORD i;
        hr = task_continue(task->requests->task);
        if (hr == XONLINETASK_S_RUNNING) {
            break;
        }
        if (hr < 0) {
            goto done;
        }
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        hr = http_results(task->requests->task, &buffer, 0, &received,
                          &content_length, &status, 0);
        if (hr < 0) {
            goto done;
        }
        if (buffer == 0 || status != XO_HTTP_STATUS_OK) {
            hr = E_FAIL;
            goto done;
        }
        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].xuid.qwUserID != 0 &&
                !(presence[i].flags & XO_PRESENCE_USER_LOGGED_ON)) {
                count++;
            }
        }
        XoLogonReply *reply = (XoLogonReply *)buffer;
        DWORD offset;
        for (i = 0, offset = 0; i < count; i++) {
            offset += sizeof(XoPresenceHead);
            if (offset > received || reply->head.length < LOGON_REPLY_FIELDS) {
                goto malformed;
            }
            offset += reply->head.length;
            if (offset > received) {
                goto malformed;
            }
            // @bug memory: where fewer than four users log on, a part numbered
            // 0 finds an unused one, and friends->version reads through null
            XoPresenceUser *user =
                presence_user_find_by_request(reply->head.number);
            if (user == 0) {
                goto malformed;
            }
            const BYTE *cursor = (const BYTE *)(reply + 1);
            const BYTE *end = cursor + reply->head.length - LOGON_REPLY_FIELDS;
            HRESULT result = reply->result;
            if (result < 0 || result == XONLINE_S_LOGON_USER_HAS_MESSAGE ||
                result == XO_S_PRESENCE_USER_NOTICE) {
                // a user whose account needs management still logs on
                if (result !=
                        XONLINE_E_LOGON_USER_ACCOUNT_REQUIRES_MANAGEMENT &&
                    (result <= XONLINE_S_LOGON_USER_HAS_MESSAGE - 1 ||
                     result > XO_S_PRESENCE_USER_NOTICE)) {
                    hr = reply->result;
                    goto finish;
                }
                DWORD j;
                for (j = 0; j < XONLINE_MAX_LOGON_USERS; j++) {
                    if (task->users[j].xuid.qwUserID == user->xuid.qwUserID &&
                        !(task->users[j].xuid.dwUserFlags &
                          XONLINE_USER_GUEST_MASK)) {
                        break;
                    }
                }
                if (j < XONLINE_MAX_LOGON_USERS) {
                    presence[j].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                    if (reply->result != XO_S_PRESENCE_USER_NOTICE) {
                        if (task->users[j].hr >= 0) {
                            task->users[j].hr = reply->result;
                        }
                        user_result_flags[j] |= XO_USER_PRESENCE_RESULT;
                    }
                }
            }
            XoFriendList *friends = user->friends;
            if (friends->version != reply->friends_version) {
                hr = friends_parse(friends, reply->friend_count,
                                   reply->friends_version, &cursor, end);
                if (hr < 0) {
                    goto done;
                }
            } else if (friends->version != 0) {
                friends->version = XO_LIST_AS_CACHED;
            }
            XoMutelist *mutelist = user->mutelist;
            if (mutelist->version != reply->mutelist_version) {
                hr = mutelist_parse(mutelist, reply->muted_count,
                                    reply->mutelist_version, &cursor, end);
                if (hr < 0) {
                    goto done;
                }
                if (cursor != end) {
                    goto malformed;
                }
            } else if (mutelist->version != 0) {
                mutelist->version = XO_LIST_AS_CACHED;
            }
            user->flags |= XO_PRESENCE_USER_LOGGED_ON;
            reply = (XoLogonReply *)((BYTE *)reply + sizeof(XoPresenceHead) +
                                     reply->head.length);
        }
        task_close(task->requests->task);
        heap_free(task->requests);
        task->requests = 0;
        SetEvent(task->context.event);
        task->state = XO_PRESENCE_STATE_UPDATING;
        break;
    }
    case XO_PRESENCE_STATE_START:
        hr = friends_cache_open(task);
        if (hr != S_OK) {
            SetEvent(task->context.event);
            goto finish;
        }
        hr = mutelists_cache_open(task);
        if (hr != S_OK) {
            SetEvent(task->context.event);
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_OPENING;
        // fall through
    case XO_PRESENCE_STATE_OPENING: {
        DWORD i;
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        hr = task_continue(mutelists_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        // a hit copies the stored key over the start of the user's list. the
        // rest stays in the cache
        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].xuid.qwUserID != 0 &&
                !(presence[i].flags & XO_PRESENCE_USER_LOGGED_ON)) {
                memset(&task->cache_item, 0, sizeof(task->cache_item));
                task->cache_item.key = (BYTE *)presence[i].friends;
                hr = cache_lookup(friends_cache, &task->cache_item);
                if (hr < 0) {
                    goto done;
                }
                memset(&task->cache_item, 0, sizeof(task->cache_item));
                task->cache_item.key = (BYTE *)presence[i].mutelist;
                hr = cache_lookup(mutelists_cache, &task->cache_item);
                if (hr < 0) {
                    goto done;
                }
            }
        }
        BYTE *cursor = task->message;
        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (presence[i].xuid.qwUserID != 0 &&
                !(presence[i].flags & XO_PRESENCE_USER_LOGGED_ON)) {
                DWORD length = strlen(task->users[i].szGamertag) + 1;
                XoPresenceLogon *message = (XoPresenceLogon *)cursor;
                memset(message, 0, sizeof(*message) + length);
                message->head.type = LOGON_TYPE;
                message->head.length =
                    length + sizeof(XoPresenceLogon) - sizeof(XoPresenceHead);
                message->head.number = request_number++;
                xnet_logon_poll(message->head.online_id, 0);
                presence[i].xuid.dwUserFlags = message->head.number;
                message->user_id = presence[i].xuid.qwUserID;
                message->title_id = title_id;
                message->name_length = (WORD)length;
                XNetGetTitleXnAddr(&message->address);
                message->key_id = presence_key_id;
                message->key = presence_key;
                message->friends_version = presence[i].friends->version;
                message->mutelist_version = presence[i].mutelist->version;
                memcpy(message + 1, task->users[i].szGamertag, length);
                cursor += sizeof(*message) + length;
            }
        }
        XoPresenceRequest *request = (XoPresenceRequest *)heap_alloc(
            sizeof(XoPresenceRequest), PRESENCE_REQUEST_TAG);
        if (request == 0) {
            hr = E_OUTOFMEMORY;
            goto done;
        }
        request->buffer = 0;
        request->from_heap = TRUE;
        hr = http_memory_post(
            XO_SERVICE_PRESENCE, xo_presence_throttle_kind(LOGON_TYPE),
            xo_presence_logon_path, task->reply, &task->reply_size, 0, 0,
            task->message, task->message_length, PRESENCE_POST_TIMEOUT,
            task->context.event, TRUE, &request->task);
        if (hr >= 0) {
            request->next = task->requests;
            task->requests = request;
            task->state = XO_PRESENCE_STATE_POSTING;
        } else {
            heap_free(request);
            goto finish;
        }
        break;
    }
    }
    hr = S_OK;
    goto finish;
malformed:
    hr = XONLINE_E_OVERFLOW;
    goto done;
finish:
    // @hack spelling: done sits inside the else. the label could go after
    // that block
    if (hr >= 0) {
        hr = S_OK;
    } else {
    done:
        presence_task_cleanup(task);
    }
    return hr;
}

// XoPresenceUpdates.kind
#define UPDATE_0 0 // kinds 0 and 1 both carry friend list changes
#define UPDATE_1 1
#define UPDATE_PRESENCE 2
#define UPDATE_INVITE 3
#define UPDATE_INVITE_ANSWER 4

// data and extra have separate byte limits but share the destination buffer in
// XONLINE_FRIEND. skip the update if either field exceeds its limit
#define PRESENCE_DATA_MOST 8
#define PRESENCE_EXTRA_MOST 24

// XoFriendChange.change
#define FRIEND_CHANGE_NONE 0
#define FRIEND_CHANGE_REQUEST_SENT 1
#define FRIEND_CHANGE_REQUEST_RECEIVED 2
#define FRIEND_CHANGE_FRIEND 3
#define FRIEND_CHANGE_4 4 // changes 4 and 5 both call friend_remove on success
#define FRIEND_CHANGE_5 5

HRESULT CXo::presence_updates_parse(const BYTE *message, ULONGLONG length)
{
    const XoPresenceUpdates *updates = (const XoPresenceUpdates *)message;
    HRESULT hr;
    if (length < offsetof(XoPresenceUpdates, attrs)) {
        goto malformed;
    }
    if (length != updates->head.length + sizeof(XoPresenceHead)) {
        goto malformed;
    }
    hr = updates->result;
    if (hr < 0) {
        hr = XONLINE_E_INTERNAL_ERROR;
        goto done;
    }
    // @bug memory: a reply for an id that no user has finds &presence[4]. its
    // friends lies in presence_key, so the updates change a list at a random
    // address. only a friends task parses a reply, and nothing in the game
    // makes one
    XoPresenceUser *user = presence_user_find(updates->user_id);
    const BYTE *end = message + sizeof(XoPresenceHead) + updates->head.length;
    // @bug memory: an attr_count of 0x40000000 or more wraps cursor, which can
    // then pass the test below, and the attributes are read far past end
    const BYTE *cursor = (const BYTE *)&updates->attrs[updates->attr_count];
    if (cursor > end) {
        goto malformed;
    }
    xnet_user_attrs_update(presence_user_index(updates->user_id),
                           updates->attrs, updates->attr_count);
    for (WORD i = 0; i < updates->count; i++) {
        const XoUpdateHead *head = (const XoUpdateHead *)cursor;
        cursor += sizeof(XoUpdateHead);
        if (cursor > end) {
            hr = XONLINE_E_OVERFLOW;
            goto done;
        }
        const BYTE *update_end = cursor + head->length;
        switch (updates->kind) {
        case UPDATE_INVITE_ANSWER: {
            const XoInviteAnswer *answer = (const XoInviteAnswer *)cursor;
            cursor += sizeof(XoInviteAnswer);
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            if (answer->accepted == 0) {
                friend_state_set(user->friends, answer->user_id, 0,
                                 XONLINE_FRIENDSTATE_FLAG_INVITEREJECTED);
            } else {
                friend_state_set(user->friends, answer->user_id, 0,
                                 XONLINE_FRIENDSTATE_FLAG_INVITEACCEPTED);
            }
            break;
        }
        case UPDATE_INVITE: {
            const XoFriendInvite *invite = (const XoFriendInvite *)cursor;
            cursor += sizeof(XoFriendInvite);
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            friend_invite_receive(user->friends, invite->user_id, invite->title,
                                  invite->invite_session, invite->invite_time);
            break;
        }
        case UPDATE_PRESENCE: {
            const XoFriendPresence *update = (const XoFriendPresence *)cursor;
            cursor = update->payload;
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            cursor += update->data_size + update->extra_size;
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            if (update->data_size <= PRESENCE_DATA_MOST &&
                update->extra_size <= PRESENCE_EXTRA_MOST) {
                friend_presence_set(user->friends, update->user_id,
                                    update->title, update->state,
                                    update->session, update->data_size,
                                    update->payload + update->extra_size,
                                    update->extra_size, update->payload);
            }
            break;
        }
        case UPDATE_0:
        case UPDATE_1: {
            const XoFriendChange *change = (const XoFriendChange *)cursor;
            cursor += sizeof(XoFriendChange);
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            const char *gamertag = (const char *)(change + 1);
            cursor += change->name_length;
            if (cursor > end || cursor > update_end) {
                hr = XONLINE_E_OVERFLOW;
                goto done;
            }
            switch (change->change) {
            case FRIEND_CHANGE_NONE:
                break;
            case FRIEND_CHANGE_REQUEST_SENT:
                if (change->result >= 0) {
                    hr = friend_add(user->friends, change->user_id, gamertag,
                                    change->name_length,
                                    XONLINE_FRIENDSTATE_FLAG_SENTREQUEST,
                                    change->version);
                }
                if (user->friend_request_task != 0) {
                    friend_request_complete(user->friend_request_task,
                                            change->result);
                }
                break;
            case FRIEND_CHANGE_REQUEST_RECEIVED:
                if (change->result >= 0) {
                    hr = friend_add(user->friends, change->user_id, gamertag,
                                    change->name_length,
                                    XONLINE_FRIENDSTATE_FLAG_RECEIVEDREQUEST,
                                    change->version);
                }
                break;
            case FRIEND_CHANGE_FRIEND:
                if (change->result >= 0) {
                    hr = friend_add(user->friends, change->user_id, gamertag,
                                    change->name_length, 0, change->version);
                }
                break;
            case FRIEND_CHANGE_4:
            case FRIEND_CHANGE_5:
                if (change->result >= 0) {
                    hr = friend_remove(user->friends, change->user_id,
                                       change->version);
                }
                break;
            default:
                hr = E_INVALIDARG;
            }
            break;
        }
        }
        if (cursor != update_end) {
            hr = XONLINE_E_OVERFLOW;
            goto done;
        }
    }
    if (cursor != end) {
        goto malformed;
    }
    goto done;
malformed:
    hr = XONLINE_E_OVERFLOW;
done:
    return hr;
}

#define POLL_RETRY_WAIT 30000 // ms, after a failed poll

// poll for the user's news until the close, which saves the friends list. a
// poll that fails to post ends the task at once, with the list unsaved
HRESULT CXo::friends_task_continue(XONLINETASK_HANDLE handle)
{
    XoPresenceTask *task = (XoPresenceTask *)handle;
    BYTE *buffer = 0;
    DWORD status = 0;
    ULONGLONG received, content_length;
    HRESULT hr = S_OK;
    presence[task->user].flags |= XO_PRESENCE_USER_TASK_BUSY;
    if (task->change_task != 0 &&
        task_continue(task->change_task) == XONLINETASK_S_RESULTS_AVAIL) {
        presence[task->user].flags |= XO_PRESENCE_USER_CHANGED;
    }
    switch (task->state) {
    case XO_PRESENCE_STATE_SAVE:
        hr = friends_cache_open(task);
        if (hr != S_OK) {
            SetEvent(task->context.event);
            goto finish;
        }
        task->state = XO_PRESENCE_STATE_SAVE_OPENING;
        // fall through
    case XO_PRESENCE_STATE_SAVE_OPENING: {
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        XoFriendList *friends = presence[task->user].friends;
        if (friends != 0) {
            if (!friend_list_is_valid(friends, FALSE)) {
                friends->version = 0;
            }
            task->list = presence[task->user].friends;
            presence[task->user].friends = 0;
            hr = cache_update(friends_cache,
                              (CXoCacheRequest *)friends_cache_task, task->list,
                              task->list, TRUE);
            if (hr < 0) {
                goto done;
            }
        }
        task->state = XO_PRESENCE_STATE_UPDATING;
    }
        // fall through
    case XO_PRESENCE_STATE_UPDATING:
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        if (task->list != 0) {
            mem_free_untagged(task->list);
            task->list = 0;
        }
        hr = friends_cache_flush(task);
        if (hr < 0) {
            goto done;
        }
        task->state = XO_PRESENCE_STATE_SAVE_FLUSHING;
        // fall through
    case XO_PRESENCE_STATE_SAVE_FLUSHING:
        hr = task_continue(friends_cache_task);
        if (hr != XONLINETASK_S_SUCCESS) {
            goto finish;
        }
        friends_cache_close(task);
        task->state = XO_PRESENCE_STATE_DONE;
        // fall through
    case XO_PRESENCE_STATE_DONE:
        hr = XONLINETASK_S_SUCCESS;
        goto done;
    case XO_PRESENCE_STATE_POLL_ENDING:
        if (task->requests == 0) {
            task->state = XO_PRESENCE_STATE_SAVE;
            SetEvent(task->context.event);
            goto finish;
        }
        // fall through
    case XO_PRESENCE_STATE_POLLING:
        // discard sent invites and replies when the user changes sessions
        // @hack spelling: memcmp compares the two sessions, though != can
        if (memcmp(&presence[task->user].previous_session,
                   &presence[task->user].session, sizeof(ULONGLONG)) != 0) {
            friends_invites_clear(presence[task->user].friends);
            presence[task->user].previous_session =
                presence[task->user].session;
            presence[task->user].flags |= XO_PRESENCE_USER_CHANGED;
        }
        if (task->requests == 0) {
            if (!(presence[task->user].flags & XO_PRESENCE_USER_REPORTING) &&
                !(xnet_user_attr1_get(task->user) & (1 << 0 | 1 << 1))) {
                presence[task->user].flags |= XO_PRESENCE_USER_REPORTING;
                presence[task->user].flags |= XO_PRESENCE_USER_CHANGED;
                SetEvent(task->context.event);
                goto finish;
            }
            if (task->failure_time == 0 ||
                GetTickCount() - task->failure_time >= POLL_RETRY_WAIT) {
                task->failure_time = 0;
                hr = presence_poll(task);
                if (hr < 0) {
                    task->failure_time = GetTickCount();
                    goto finish;
                }
                if (task->requests != 0) {
                    SetEvent(task->context.event);
                }
            }
        }
        if (task->requests != 0) {
            hr = task_continue(task->requests->task);
            if (hr == XONLINETASK_S_RUNNING) {
                goto finish;
            }
            if (hr == XONLINETASK_S_SUCCESS) {
                hr = http_results(task->requests->task, &buffer, 0, &received,
                                  &content_length, &status, 0);
                if (buffer == 0 || status != XO_HTTP_STATUS_OK) {
                    task->failure_time = GetTickCount();
                    hr = XONLINE_E_INTERNAL_ERROR;
                }
            } else if (hr < 0) {
                task->failure_time = GetTickCount();
            }
            if (hr >= 0) {
                if (presence_updates_parse(buffer, received) >= 0) {
                    presence[task->user].flags |= XO_PRESENCE_USER_CHANGED;
                } else {
                    task->failure_time = GetTickCount();
                }
            }
            // @hack redundant: requests tested again
            if (task->requests != 0) {
                task_close(task->requests->task);
                heap_free(task->requests);
                task->requests = 0;
            }
        }
        if (task->state == XO_PRESENCE_STATE_POLL_ENDING) {
            task->state = XO_PRESENCE_STATE_SAVE;
            SetEvent(task->context.event);
            presence[task->user].flags &= ~XO_PRESENCE_USER_CHANGED;
            // @hack spelling: goto report skips the hr test, though hr = S_OK
            // and goto finish can reach the same block
            goto report;
        }
        if (task->failure_time == 0 ||
            GetTickCount() - task->failure_time >= POLL_RETRY_WAIT) {
            hr = presence_poll(task);
            if (hr < 0) {
                goto done;
            }
        }
    }
    hr = S_OK;
finish:
    // @hack spelling: the done label is inside the else, though it can
    // follow the else
    if (hr >= 0) {
    report:
        if ((presence[task->user].flags & XO_PRESENCE_USER_CHANGED) &&
            (presence[task->user].flags & XO_PRESENCE_USER_REPORTING) &&
            task->state == XO_PRESENCE_STATE_POLLING) {
            presence[task->user].flags &= ~XO_PRESENCE_USER_CHANGED;
            hr = XONLINETASK_S_RESULTS_AVAIL;
        } else {
            hr = S_OK;
        }
        presence[task->user].task_busy =
            task->state != XO_PRESENCE_STATE_POLLING;
    } else {
    done:
        presence_task_cleanup(task);
    }
    return hr;
}

HRESULT CXo::presence_task_create(XoPresenceTask **task, void *event,
                                  XoPresenceTaskKind kind, DWORD user)
{
    *task = (XoPresenceTask *)mem_alloc_zero(sizeof(XoPresenceTask),
                                             PRESENCE_TASK_TAG);
    if (*task == 0) {
        return E_OUTOFMEMORY;
    }
    task_context_init(&(*task)->context);
    (*task)->context.event = event;
    switch (kind) {
    case XO_PRESENCE_SESSION:
        (*task)->context.continue_task = &CXo::presence_session_continue;
        (*task)->context.close_task = &CXo::presence_task_close;
        break;
    case XO_PRESENCE_LOGON:
        (*task)->context.continue_task = &CXo::presence_logon_continue;
        (*task)->context.close_task = &CXo::presence_task_close;
        break;
    case XO_PRESENCE_REQUESTS:
        (*task)->context.continue_task = &CXo::presence_requests_continue;
        (*task)->context.close_task = &CXo::presence_task_close;
        break;
    case XO_PRESENCE_FRIENDS:
        (*task)->context.continue_task = &CXo::friends_task_continue;
        (*task)->context.close_task = &CXo::friends_task_close;
        break;
    case XO_PRESENCE_MUTELIST_WRITE:
        (*task)->context.continue_task = &CXo::mutelist_write_continue;
        (*task)->context.close_task = &CXo::presence_task_close;
        break;
    case XO_PRESENCE_MUTELIST_READ:
        (*task)->context.continue_task = &CXo::mutelist_read_continue;
        (*task)->context.close_task = &CXo::presence_task_close;
        break;
    }
    (*task)->kind = kind;
    (*task)->user = user;
    // @hack redundant: fields that are 0 already
    (*task)->requests = 0;
    (*task)->holds_friends_cache = FALSE;
    (*task)->holds_mutelists_cache = FALSE;
    (*task)->change_task = 0;
    (*task)->failure_time = 0;
    (*task)->session = 0;
    return S_OK;
}

// allocation tags
#define FRIEND_LIST_TAG 0x2033
#define MUTELIST_TAG 0x2034

// maximum reply size per user, including the friends and mute lists
#define LOGON_REPLY_USER_SIZE                                                  \
    (sizeof(XoLogonReply) +                                                    \
     XO_FRIENDS * (sizeof(XoListedFriend) + FRIEND_GAMERTAG_SIZE) +            \
     XO_MUTED_USERS * sizeof(ULONGLONG))
#define LOGON_REPLY_SPARE 0x100 // extra space in the reply buffer

HRESULT CXo::presence_logon_start(XONLINE_USER *users, void *event,
                                  XoPresenceTask **task)
{
    // @hack redundant: a first value, which presence_task_create overwrites
    XoPresenceTask *logon = (XoPresenceTask *)task;
    DWORD count = 0;
    *task = 0;
    HRESULT hr = presence_task_create(&logon, event, XO_PRESENCE_LOGON, 0);
    if (hr < 0) {
        goto finish;
    }
    // @hack redundant: the state that a zeroed task has
    logon->state = XO_PRESENCE_STATE_START;
    logon->users = users;
    for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        if (logon->users[i].xuid.qwUserID == 0 ||
            (logon->users[i].xuid.dwUserFlags & XONLINE_USER_GUEST_MASK) ||
            (presence[i].flags & XO_PRESENCE_USER_LOGGED_ON)) {
            continue;
        }
        memset(&presence[i], 0, sizeof(XoPresenceUser));
        presence[i].xuid.qwUserID = logon->users[i].xuid.qwUserID;
        // @hack redundant: |= sets a bit in flags just cleared by memset. =
        // stores the same value
        presence[i].flags |= XO_PRESENCE_USER_STARTED;
        count++;
        presence[i].friends = (XoFriendList *)mem_alloc_zero(
            sizeof(XoFriendList), FRIEND_LIST_TAG);
        if (presence[i].friends == 0) {
            hr = E_OUTOFMEMORY;
            goto finish;
        }
        presence[i].friends->user_id = logon->users[i].xuid.qwUserID;
        presence[i].mutelist =
            (XoMutelist *)mem_alloc_zero(sizeof(XoMutelist), MUTELIST_TAG);
        if (presence[i].mutelist == 0) {
            hr = E_OUTOFMEMORY;
            goto finish;
        }
        presence[i].mutelist->user_id = logon->users[i].xuid.qwUserID;
        presence[i].messages = (XoMessageList *)mem_alloc_zero(
            sizeof(XoMessageList), XO_MESSAGE_LIST_TAG);
        if (presence[i].messages == 0) {
            hr = E_OUTOFMEMORY;
            goto finish;
        }
        presence[i].flags |= XO_PRESENCE_USER_FIRST_POLL;
        notify.users[i].first_poll = TRUE;
        logon->message_length +=
            strlen(users[i].szGamertag) + 1 + sizeof(XoPresenceLogon);
    }
    if (count > 0) {
        logon->message =
            (BYTE *)mem_alloc(logon->message_length, PRESENCE_BUFFER_TAG);
        if (logon->message == 0) {
            hr = E_OUTOFMEMORY;
            goto finish;
        }
        logon->reply_size = count * LOGON_REPLY_USER_SIZE + LOGON_REPLY_SPARE;
        logon->reply =
            (BYTE *)mem_alloc(logon->reply_size, PRESENCE_BUFFER_TAG);
        if (logon->reply == 0) {
            hr = E_OUTOFMEMORY;
            goto finish;
        }
    } else {
        logon->state = XO_PRESENCE_STATE_DONE;
    }
finish:
    if (hr >= 0) {
        *task = logon;
    } else {
        // @bug memory: the cleanup frees all but the task's own record
        presence_task_cleanup(logon);
    }
    return hr;
}

HRESULT CXo::user_record_clear(DWORD user)
{
    user_records[user].unk_0 = 0;
    for (DWORD i = 0;
         i < sizeof(user_records[user].entries) / sizeof(XoUserRecordEntry);
         i++) {
        user_records[user].entries[i].unk_0 = 0;
        user_records[user].entries[i].unk_8 = 0;
    }
    return S_OK;
}
