// per-user message summaries, service requests and notification callbacks
#ifndef XONLINE_MESSAGING_H
#define XONLINE_MESSAGING_H

#include <winbase.h>
#include <xonline.h>
#include "xonline/http.h"

struct XoMessageDetails;
struct XoMessageTask;

#define XO_MESSAGES 125 // maximum summaries per user

#define XO_MESSAGE_KIND_INVITE 3
// when the title receives a notification of this kind, clear the value at
// XoPresenceUser.word for that user
#define XO_MESSAGE_KIND_4 4

// bits of a summary's flags
#define XO_MESSAGE_DETAILS_WANTED 0x200000 // a later poll gets its details
#define XO_MESSAGE_SHOW_INVITE 0x800000 // as XO_NOTIFIED_INVITE_SHOWN

// XNet flags that let this title receive notifications for other titles
#define XO_NOTIFIED_SHOWN 0x1 // a message of any kind
#define XO_NOTIFIED_INVITE_SHOWN 0x4 // an invite
// any message if CXo::title_ids contains at least one ID
#define XO_NOTIFIED_SHOWN_WITH_TITLES 0x20

#pragma pack(push, 4)

// message_summary_validate checks these fields before a summary enters the list
struct XoMessageSummary {
    ULONGLONG sender_id;
    // must be nonzero if flag 0x40 or 0x80 is set. the game only checks it here
    ULONGLONG context;
    DWORD sent; // seconds since the start of 2003 UTC
    DWORD id; // nonzero with the high bit clear
    // kind 4 has 0x40 set, and kinds 5 and 6 have 0x80. no message has both
    DWORD flags;
    DWORD title_id;
    WORD lifetime; // the minutes from sent until the message expires
    WORD details_size; // 4 to 0x1000 bytes, or 0 for no details
    BYTE kind;
    BYTE sender_name[15];
};

// maximum queued summary requests per user
#define XO_MESSAGE_FETCHES 4
#define XO_MESSAGE_LIST_TAG 0x8092 // an XoMessageList's allocation tag

// message list and pending requests for one logged-in user
struct XoMessageList {
    XONLINETASK_HANDLE task; // the request under way, or null
    // the requests to start once task ends. nothing in the game adds one
    XoMessageTask *pending;
    DWORD xnet_event_slot; // the slot xnet_user_event_add gave, or 0
    // IDs of new messages awaiting a summary request
    DWORD fetch_count;
    DWORD fetch_ids[XO_MESSAGE_FETCHES];
    WORD count;
    WORD details_wanted; // upper bound on entries marked for details
    // summaries in reply order, with newer arrivals added at the front
    XoMessageSummary messages[XO_MESSAGES];
};

enum XoMessageTaskState {
    XO_MESSAGE_TASK_POSTING = 1,
    XO_MESSAGE_TASK_ENDED // or not started yet
};

// a request to the messaging service as a task. the request and the
// buffer for the reply follow it, in the same allocation
struct XoMessageTask {
    XONLINETASK_CONTEXT context;
    BOOL from_heap; // CXo::heap_alloc made it, and not CXo::mem_alloc
    XoMessageTaskState state;
    DWORD user; // the index of the logon user it is for
    XoMessageTask *next; // the next of its list's pending tasks
    XoHttpMemoryPost post;
    BOOL posting; // post has started, and is still to be cleaned up
    XoMessageDetails *details; // nothing in the game sets it
    ULONGLONG details_total; // the bytes of all the details' attachments
};

// what a request to the messaging service begins with
struct XoMessageRequest {
    DWORD type;
    DWORD length; // the bytes of the request after online_id
    DWORD number; // CXo::request_number as the request was made
    BYTE online_id[20]; // the console's, as xnet_logon_poll gives it
    ULONGLONG user_id;
    DWORD id;
    DWORD flags_to_set;
    DWORD flags_to_clear;
};

// a part of a message's details, and the task that gets it
struct XoMessageDetailsPart {
    XONLINETASK_HANDLE task;
    BYTE unk_4[0x108];
};

// a message's details, with count parts
struct XoMessageDetails {
    DWORD unk_0; // set to 0 by message_task_close. nothing reads it
    BYTE unk_4[0x10];
    DWORD flags;
    void *block; // freed with the details, or null
    BYTE unk_1c[6];
    WORD count;
    XoMessageDetailsPart parts[1];
};

#pragma pack(pop)

// result returned by a friend request task
struct XoMessageResult {
    HRESULT hr;
    DWORD unk_4;
    DWORD unk_8; // set to 0. nothing reads it
};

// gone is TRUE for removals and FALSE for additions. on addition, return S_OK
// to decline details or any other result to request them. a bug in
// message_list_continue can hide removals or report old messages as new
typedef HRESULT (CXo::*XoMessageNoticeCallback)(void *context, DWORD user,
                                                BOOL gone,
                                                XoMessageSummary *summary);
// called when the details of a message in the user's list arrive
typedef HRESULT (CXo::*XoMessageDetailsCallback)(void *context, DWORD user,
                                                 XoMessageSummary *summary,
                                                 XoMessageTask *task);

// register one handler for all users
#define XO_MESSAGE_ALL_USERS ((DWORD) - 1)

// a handler of messages. a free one has a null notice
struct XoMessageCallbacks {
    XoMessageNoticeCallback notice;
    XoMessageDetailsCallback details;
    DWORD user; // a logon user's index, or XO_MESSAGE_ALL_USERS
    void *context;
};

#define XO_MESSAGE_HANDLERS 8 // the most handlers at once

// return whether summary's message has expired by now
BOOL xo_message_is_expired(const XoMessageSummary *summary,
                           const FILETIME *now);

// return whether a message of kind may carry an attribute of tag, whose low
// byte is the attribute's id and high byte its type. only an id that is listed
// with another type, for the kind or for all kinds, is refused
BOOL xo_message_attribute_allowed(BYTE kind, WORD tag);

#endif
