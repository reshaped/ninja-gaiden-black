// messaging_poll requests a summary list, individual summaries or message
// details for each signed-in user. replies update the list and trigger
// callbacks

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/logon.h"
#include "xonline/messaging.h"
#include "xonline/notify.h"
#include "xonline/presence.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/messaging/text.inc"

// the types of the requests to the service, and of their replies
#define LIST_REQUEST 0xd
#define SUMMARY_REQUEST 0xe
#define DETAILS_REQUEST 0xf
#define LIST_REPLY 0x66
#define SUMMARY_REPLY 0x67
#define DETAILS_REPLY 0x68

// the kinds of a request that the service's throttle tells apart
#define DETAILS_THROTTLE_KIND 2
#define REQUEST_THROTTLE_KIND 0 // any but a details request

#define MESSAGING_TIMEOUT 30000 // the ms each state of a POST may take
#define TASK_TAG 0x91 // a messaging task's allocation tag

// reply with one message summary, from a summary request or a details request.
// in a details reply, the details follow the summary
struct XoMessageSummaryReply {
    DWORD type; // SUMMARY_REPLY or DETAILS_REPLY
    BYTE unk_4[0x1c];
    HRESULT result;
    XoMessageSummary summary;
};

#pragma pack(push, 2)

// a list request's reply, with count summaries
struct XoMessageListReply {
    DWORD type; // LIST_REPLY
    BYTE unk_4[0x1c];
    HRESULT result;
    WORD count;
    XoMessageSummary summaries[1];
};

// an attribute of a message's details
struct XoMessageAttribute {
    union {
        WORD tag; // as xo_message_attribute_allowed takes it
        struct {
            BYTE id, type;
        } parts;
    };
    WORD value; // the datum, or its offset among the values
};

// the head of a message's details: count attributes, and after them length
// bytes of their values
struct XoMessageDetailsHeader {
    WORD count;
    WORD length;
    XoMessageAttribute attributes[1];
};

#pragma pack(pop)

// an attachment among a message's values
struct XoMessageAttachment {
    DWORD size;
    DWORD flags;
    DWORD path_length; // includes the terminating zero
    char path[1];
};

#define DETAILS_HEAD_SIZE offsetof(XoMessageDetailsHeader, attributes)
#define DETAILS_MOST 0x1000 // maximum size of message details in bytes

#define REPLY_SLACK 0x100 // extra space after the longest reply
// reply buffer size including the summary, details and spare bytes
#define DETAILS_BUFFER_SIZE(details_size)                                      \
    ((details_size) + (sizeof(XoMessageSummaryReply) + REPLY_SLACK))

// request length in bytes, starting at user_id
#define REQUEST_LENGTH(size) ((size) - offsetof(XoMessageRequest, user_id))

// the first flag accepts all kinds. the second accepts kinds with no explicit
// case in message_kind_is_shown. the game sets neither
BOOL xo_message_show_all_kinds;
BOOL xo_message_show_other_kinds;

DWORD CXo::message_task_user(XONLINETASK_HANDLE handle)
{
    return ((XoMessageTask *)handle)->user;
}

BOOL CXo::message_kind_is_shown(BYTE kind, DWORD flags)
{
    if (flags & XO_NOTIFIED_SHOWN) {
        return TRUE;
    }
    if ((flags & XO_NOTIFIED_SHOWN_WITH_TITLES) && title_count > 0) {
        return TRUE;
    }
    switch (kind) {
    case 1:
    case XO_MESSAGE_KIND_4:
    case 5:
    case 6:
    case 7:
        break;
    case 2:
        return TRUE;
    // @hack spelling: default comes before the XO_MESSAGE_KIND_INVITE case. it
    // can move to the end
    default:
        if (xo_message_show_other_kinds) {
            return TRUE;
        }
        break;
    case XO_MESSAGE_KIND_INVITE:
        if (flags & XO_NOTIFIED_INVITE_SHOWN) {
            return TRUE;
        }
        break;
    }
    return xo_message_show_all_kinds;
}

// allocate the task and three consecutive buffers in one block. use heap_alloc
// if from_heap is set and mem_alloc otherwise. on success return S_OK and set
// first, request and buffer to the start of each region. on failure return
// E_OUTOFMEMORY with *task null
HRESULT CXo::message_task_alloc(BOOL from_heap, DWORD first_size,
                                DWORD request_size, DWORD buffer_size,
                                DWORD user, XoTaskContinue continue_task,
                                XoTaskClose close_task, void *event,
                                XoMessageTask **task, void **first,
                                void **request, void **buffer)
{
    if (from_heap) {
        *task = (XoMessageTask *)heap_alloc(sizeof(XoMessageTask) + first_size +
                                                request_size + buffer_size,
                                            TASK_TAG);
    } else {
        *task = (XoMessageTask *)mem_alloc(sizeof(XoMessageTask) + first_size +
                                               request_size + buffer_size,
                                           TASK_TAG);
    }
    if (*task == 0) {
        return E_OUTOFMEMORY;
    }
    (*task)->from_heap = from_heap;
    task_context_init(&(*task)->context);
    (*task)->context.continue_task = continue_task;
    (*task)->context.close_task = close_task;
    (*task)->context.event = event;
    (*task)->state = XO_MESSAGE_TASK_ENDED;
    (*task)->user = user;
    (*task)->next = 0;
    memset(&(*task)->post, 0, sizeof((*task)->post));
    (*task)->posting = FALSE;
    (*task)->details = 0;
    (*task)->details_total = 0;
    *first = *task + 1;
    *request = (BYTE *)*first + first_size;
    *buffer = (BYTE *)*request + request_size;
    return S_OK;
}

// free the details on close if XoMessageDetails.flags includes this bit
#define DETAILS_FREED_WITH_TASK 0x200000

void CXo::message_task_close(XONLINETASK_HANDLE handle)
{
    XoMessageTask *task = (XoMessageTask *)handle;
    if (task->details != 0) {
        WORD count = task->details->count;
        if (count > 0) {
            XONLINETASK_HANDLE *part = &task->details->parts[count - 1].task;
            if (*part != 0) {
                task_close(*part);
                *part = 0;
            }
        }
        task->details->unk_0 = 0;
        if (task->details->flags & DETAILS_FREED_WITH_TASK) {
            message_details_free(task->details);
        }
        task->details = 0;
    }
    if (task->posting) {
        http_cleanup(&task->post.request);
        task->posting = FALSE;
    }
    if (task->from_heap) {
        heap_free(task);
    } else {
        mem_free(task, TASK_TAG);
    }
}

BOOL CXo::message_summary_validate(XoMessageSummary *summary)
{
    if (summary->id == 0 || (summary->id & 0x80000000)) {
        return FALSE;
    }
    if (summary->flags & 0x40) {
        if (summary->flags & 0x80) {
            return FALSE;
        }
        if (summary->context == 0) {
            return FALSE;
        }
    } else if (summary->flags & 0x80) {
        if (summary->context == 0) {
            return FALSE;
        }
    }
    summary->flags &= ~XO_MESSAGE_DETAILS_WANTED;
    switch (summary->kind) {
    case XO_MESSAGE_KIND_4:
        if (!(summary->flags & 0x40)) {
            return FALSE;
        }
        break;
    case 5:
    case 6:
        if (!(summary->flags & 0x80)) {
            return FALSE;
        }
        break;
    }
    if (summary->details_size != 0 &&
        (summary->details_size < DETAILS_HEAD_SIZE ||
         summary->details_size > DETAILS_MOST)) {
        return FALSE;
    }
    return TRUE;
}

// types of attribute
#define ATTRIBUTE_STRING 6 // a WORD count, then its characters, the last 0
#define ATTRIBUTE_BYTES 8 // a WORD count, then its bytes
#define ATTRIBUTE_ATTACHMENT 9 // an XoMessageAttachment
#define ATTRIBUTE_BOOLEAN 10 // the value itself

// XoMessageSummary.flags bits for the attributes in the details
#define MESSAGE_WITH_ATTACHMENT 0x4 // the attributes 0xc1, 0xc2 and 0xc3
#define MESSAGE_WITH_STRING 0x8 // the attributes 0xc4 and 0xc5

// validate the details following summary in the reply. size includes any extra
// bytes past summary->details_size. on success *total holds the combined
// attachment size in bytes
BOOL CXo::message_details_validate(DWORD size, BYTE *details,
                                   XoMessageSummary *summary, ULONGLONG *total)
{
    BOOL has_c1 = FALSE;
    BOOL has_c2 = FALSE;
    BOOL has_c3 = FALSE;
    BOOL has_c4 = FALSE;
    BOOL has_c5 = FALSE;
    BOOL has_invite_81 = FALSE;
    BOOL has_kind_7_81 = FALSE;
    if (size < summary->details_size) {
        return FALSE;
    }
    if (size > summary->details_size) {
        size = summary->details_size;
    }
    XoMessageDetailsHeader *header = (XoMessageDetailsHeader *)details;
    DWORD available = size - DETAILS_HEAD_SIZE;
    if (available < header->count * sizeof(XoMessageAttribute)) {
        return FALSE;
    }
    if (header->length != summary->details_size - DETAILS_HEAD_SIZE -
                              header->count * sizeof(XoMessageAttribute)) {
        return FALSE;
    }
    *total = 0;
    available -= header->count * sizeof(XoMessageAttribute);
    BYTE *values = details + DETAILS_HEAD_SIZE +
                   header->count * sizeof(XoMessageAttribute);
    for (WORD i = 0; i < header->count; i++) {
        XoMessageAttribute *attribute = &header->attributes[i];
        WORD tag = attribute->tag;
        if (!xo_message_attribute_allowed(summary->kind, tag)) {
            return FALSE;
        }
        // bytes to check in the values area. zero for inline data or data
        // checked inside the switch
        DWORD length;
        // @hack spelling: (BYTE)(tag >> 8) extracts the type from the high byte
        // of tag. attribute->parts.type names that value directly
        switch ((BYTE)(tag >> 8)) {
        case 1:
        case 2:
        case 3:
            length = 0;
            break;
        case 4:
        case 11:
            length = 4;
            break;
        case ATTRIBUTE_STRING: {
            DWORD offset = attribute->value;
            if (offset + sizeof(WORD) > available) {
                return FALSE;
            }
            BYTE *value = values + offset;
            WORD count = *(WORD *)value;
            if (count == 0 || offset + count + sizeof(WORD) > available ||
                value[count + 1] != 0) {
                return FALSE;
            }
            length = 0;
            break;
        }
        case 5:
        case 7:
            length = 8;
            break;
        case ATTRIBUTE_BYTES: {
            if (attribute->value + sizeof(WORD) > available) {
                return FALSE;
            }
            const WORD *count = (const WORD *)&values[attribute->value];
            if (*count == 0) {
                return FALSE;
            }
            length = *count + sizeof(*count);
            break;
        }
        case ATTRIBUTE_ATTACHMENT: {
            DWORD offset = attribute->value;
            if (offset + offsetof(XoMessageAttachment, path) > available) {
                return FALSE;
            }
            XoMessageAttachment *attachment =
                (XoMessageAttachment *)(values + offset);
            // @bug arithmetic: a path_length near 2^32 wraps the sum, and
            // passes the test. the scan below then reads past the values as
            // far as a zero byte, before the details are refused
            if (attachment->size == 0 || attachment->path_length <= 1 ||
                offset + attachment->path_length +
                        offsetof(XoMessageAttachment, path) >
                    available) {
                return FALSE;
            }
            DWORD n;
            const char *path = attachment->path;
            // the path's first zero must be its last byte
            for (n = 0; n < attachment->path_length - 1; n++) {
                if (path[n] == 0) {
                    break;
                }
            }
            if (n != attachment->path_length - 1 || path[n] != 0) {
                return FALSE;
            }
            if (tag == (ATTRIBUTE_ATTACHMENT << 8 | 0xc1) &&
                (attachment->flags & 2)) {
                return FALSE;
            }
            *total += attachment->size;
            length = 0;
            break;
        }
        case ATTRIBUTE_BOOLEAN:
            if ((BYTE)attribute->value > 1) {
                return FALSE;
            }
            length = 0;
            break;
        default:
            return FALSE;
        }
        if (length > 0 && attribute->value + length > available) {
            return FALSE;
        }
        // an attribute a flag or kind requires comes once, and with one type
        BYTE id = attribute->parts.id;
        if (id == 0xc1) {
            if (attribute->parts.type != ATTRIBUTE_ATTACHMENT || has_c1) {
                return FALSE;
            }
            has_c1 = TRUE;
        } else if (id == 0xc2) {
            if (attribute->parts.type != 3 || has_c2) {
                return FALSE;
            }
            has_c2 = TRUE;
        } else if (id == 0xc3) {
            if (attribute->parts.type != 4 || has_c3) {
                return FALSE;
            }
            has_c3 = TRUE;
            if (*(DWORD *)(values + attribute->value) == 0) {
                return FALSE;
            }
        } else if (id == 0xc4) {
            if (attribute->parts.type != ATTRIBUTE_STRING || has_c4) {
                return FALSE;
            }
            has_c4 = TRUE;
        } else if (id == 0xc5) {
            if (attribute->parts.type != 4 || has_c5) {
                return FALSE;
            }
            has_c5 = TRUE;
        }
        if (summary->kind == XO_MESSAGE_KIND_INVITE && id == 0x81) {
            if (attribute->parts.type != 5 || has_invite_81) {
                return FALSE;
            }
            has_invite_81 = TRUE;
        }
        if (summary->kind == 7 && id == 0x81) {
            if (attribute->parts.type != 11 || has_kind_7_81) {
                return FALSE;
            }
            has_kind_7_81 = TRUE;
        }
    }
    if (summary->flags & MESSAGE_WITH_ATTACHMENT) {
        if (!has_c1 || !has_c2 || !has_c3) {
            return FALSE;
        }
    } else if (has_c1 || has_c2 || has_c3) {
        return FALSE;
    }
    if (summary->flags & MESSAGE_WITH_STRING) {
        if (!has_c4 || !has_c5) {
            return FALSE;
        }
    } else if (has_c4 || has_c5) {
        return FALSE;
    }
    switch (summary->kind) {
    case XO_MESSAGE_KIND_INVITE:
        if (!has_invite_81) {
            return FALSE;
        }
        break;
    case 7:
        if (!has_kind_7_81) {
            return FALSE;
        }
        break;
    }
    return TRUE;
}

void CXo::message_list_tell_gone(DWORD user, XoMessageSummary *summary)
{
    for (int i = 0; i < XO_MESSAGE_HANDLERS; i++) {
        XoMessageCallbacks *callbacks = &message_callbacks[i];
        if (callbacks->notice != 0 &&
            (callbacks->user == XO_MESSAGE_ALL_USERS ||
             callbacks->user == user)) {
            (this->*callbacks->notice)(callbacks->context, user, TRUE, summary);
        }
    }
}

// give the copy of summary in user's list its new flags. if task, which got the
// details, came from the heap, tell the handlers they have arrived and keep the
// message in user's ring. every task in the game does come from the heap
void CXo::message_list_on_details(DWORD user, XoMessageSummary *summary,
                                  XoMessageTask *task)
{
    XoMessageList *list = presence[user].messages;
    XoMessageSummary *entry = list->messages;
    WORD i;
    for (i = 0; i < list->count; entry++, i++) {
        if (entry->id == summary->id) {
            entry->flags = summary->flags;
            break;
        }
    }
    if (i >= list->count) {
        return;
    }
    BOOL tell = task->from_heap;
    // this never passes. message_summary_validate has cleared the bit in the
    // flags that entry just took
    if (entry->flags & XO_MESSAGE_DETAILS_WANTED) {
        entry->flags &= ~XO_MESSAGE_DETAILS_WANTED;
        list->details_wanted--;
        tell = TRUE;
    }
    if (tell) {
        for (int n = 0; n < XO_MESSAGE_HANDLERS; n++) {
            XoMessageCallbacks *callbacks = &message_callbacks[n];
            if ((callbacks->user == XO_MESSAGE_ALL_USERS ||
                 callbacks->user == user) &&
                callbacks->details != 0) {
                (this->*callbacks->details)(callbacks->context, user, entry,
                                            task);
            }
        }
        notify.user_message_record(user, entry);
    }
}

void CXo::message_list_free(DWORD user, XoMessageList *list)
{
    if (list->task != 0) {
        task_close(list->task);
        list->task = 0;
    }
    while (list->pending != 0) {
        XoMessageTask *task = list->pending;
        list->pending = task->next;
        task->next = 0;
        message_task_close(&task->context);
    }
    if (list->xnet_event_slot != 0) {
        xnet_user_event_remove(user, list->xnet_event_slot);
        list->xnet_event_slot = 0;
    }
    mem_free(list, XO_MESSAGE_LIST_TAG);
}

// accept messages from this title or any title in title_ids. for all other
// titles, defer to message_kind_is_shown. only a match in title_ids sets
// *listed to TRUE. the current title skips that check
BOOL CXo::message_is_for_title(XoMessageSummary *summary, BOOL *listed)
{
    *listed = FALSE;
    if (summary->title_id == title_id) {
        return TRUE;
    }
    for (DWORD i = 0; i < title_count; i++) {
        if (title_ids[i] == summary->title_id) {
            *listed = TRUE;
            return TRUE;
        }
    }
    DWORD flags = 0;
    if (summary->flags & XO_MESSAGE_SHOW_INVITE) {
        flags = XO_NOTIFIED_INVITE_SHOWN;
    }
    return message_kind_is_shown(summary->kind, flags);
}

// allocate the task and fill in the request fields preceding user_id
HRESULT CXo::message_request_create(BOOL from_heap, DWORD type,
                                    DWORD request_size, DWORD buffer_size,
                                    DWORD user, XoTaskContinue continue_task,
                                    void *event, XoMessageTask **task,
                                    XoMessageRequest **request, BYTE **buffer)
{
    void *unused;
    HRESULT hr =
        message_task_alloc(from_heap, 0, request_size, buffer_size, user,
                           continue_task, &CXo::message_task_close, event, task,
                           (void **)request, &unused, (void **)buffer);
    if (hr >= 0) {
        (*request)->type = type;
        (*request)->length = REQUEST_LENGTH(request_size);
        (*request)->number = request_number++;
        xnet_logon_poll((*request)->online_id, 0);
    }
    return hr;
}

// pass a valid reply to message_list_on_details. return XONLINE_E_SERVER_ERROR
// for malformed replies and propagate any failure reported by the service
HRESULT CXo::message_details_continue(XONLINETASK_HANDLE handle)
{
    XoMessageTask *task = (XoMessageTask *)handle;
    XONLINETASK_HANDLE post;
    BYTE *buffer;
    XoMessageSummaryReply *reply;
    XoMessageSummary *summary;
    DWORD size, status;
    ULONGLONG received, content_length;
    HRESULT hr;
    switch (task->state) {
    case XO_MESSAGE_TASK_ENDED:
        hr = task->post.request.result;
        break;
    case XO_MESSAGE_TASK_POSTING:
        post = &task->post.request.context;
        hr = task_continue(post);
        if (hr == XONLINETASK_S_RUNNING) {
            break;
        }
        if (hr < 0) {
            goto done;
        }
        hr = http_results(post, &buffer, &size, &received, &content_length,
                          &status, 0);
        if (hr < 0) {
            goto done;
        }
        if (buffer == 0 || status != XO_HTTP_STATUS_OK ||
            size < sizeof(XoMessageSummaryReply)) {
            hr = XONLINE_E_SERVER_ERROR;
            goto done;
        }
        reply = (XoMessageSummaryReply *)buffer;
        if (reply->type != DETAILS_REPLY) {
            hr = XONLINE_E_SERVER_ERROR;
            goto done;
        }
        hr = reply->result;
        if (hr < 0) {
            goto done;
        }
        summary = &reply->summary;
        if (!message_summary_validate(summary)) {
            hr = XONLINE_E_SERVER_ERROR;
            goto done;
        }
        if (reply->summary.details_size > 0) {
            if (!message_details_validate(size - sizeof(XoMessageSummaryReply),
                                          (BYTE *)(reply + 1), summary,
                                          &task->details_total)) {
                hr = XONLINE_E_SERVER_ERROR;
                goto done;
            }
        } else {
            task->details_total = 0;
        }
        message_list_on_details(task->user, summary, task);
        hr = XONLINETASK_S_SUCCESS;
    done:
        task->post.request.result = hr;
        task->state = XO_MESSAGE_TASK_ENDED;
        break;
    }
    return hr;
}

// ignore expired summaries. update only the flags of a duplicate or add a new
// summary at the front. remove expired entries as encountered and drop the last
// entry if the list is full. notify handlers of additions and removals that
// pass message_is_for_title. return TRUE if a handler asks for details
BOOL CXo::message_list_insert(DWORD user, XoMessageSummary *summary)
{
    BOOL requested = FALSE;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    if (xo_message_is_expired(summary, &now)) {
        return FALSE;
    }
    XoMessageList *list = presence[user].messages;
    XoMessageSummary *first = list->messages;
    XoMessageSummary *entry = first;
    BOOL listed;
    WORD left = list->count;
    while (left > 0) {
        left--;
        if (xo_message_is_expired(entry, &now)) {
            if (message_is_for_title(entry, &listed)) {
                message_list_tell_gone(user, entry);
            }
            // the ranges overlap. this memcpy copies from low to high addresses
            memcpy(entry, entry + 1, left * sizeof(*entry));
            list->count--;
        } else if (entry->id == summary->id) {
            entry->flags = summary->flags;
            return FALSE;
        } else {
            entry++;
        }
    }
    if (list->count == XO_MESSAGES) {
        list->count = XO_MESSAGES - 1;
        entry = &list->messages[XO_MESSAGES - 1];
        if (message_is_for_title(entry, &listed)) {
            message_list_tell_gone(user, entry);
        }
    }
    memmove(first + 1, first, list->count * sizeof(*first));
    *first = *summary;
    list->count++;
    if (message_is_for_title(first, &listed)) {
        for (int i = 0; i < XO_MESSAGE_HANDLERS; i++) {
            XoMessageCallbacks *callbacks = &message_callbacks[i];
            XoMessageNoticeCallback notice = callbacks->notice;
            if (notice != 0 && (callbacks->user == XO_MESSAGE_ALL_USERS ||
                                callbacks->user == user)) {
                void *context = callbacks->context;
                if ((this->*notice)(context, user, FALSE, first)) {
                    requested = TRUE;
                }
            }
        }
        message_presence_word_clear(user, first);
        if (!requested) {
            notify.user_message_record(user, first);
        }
    }
    return requested;
}

// fetch details_size bytes for message id. on failure *task is null
HRESULT CXo::message_details_request(BOOL from_heap, DWORD user, DWORD id,
                                     WORD details_size, DWORD flags_to_set,
                                     DWORD flags_to_clear, void *event,
                                     XONLINETASK_HANDLE *task)
{
    *task = 0;
    XoMessageTask *started = 0;
    XoMessageRequest *request;
    BYTE *buffer;
    DWORD size = DETAILS_BUFFER_SIZE(details_size);
    HRESULT hr = message_request_create(
        from_heap, DETAILS_REQUEST, sizeof(XoMessageRequest), size, user,
        &CXo::message_details_continue, event, &started, &request, &buffer);
    if (hr >= 0) {
        request->user_id = presence[user].xuid.qwUserID;
        request->id = id;
        request->flags_to_set = flags_to_set;
        request->flags_to_clear = flags_to_clear;
        hr = http_memory_post_start(
            XO_SERVICE_MESSAGING, DETAILS_THROTTLE_KIND, MESSAGING_PATH_TEXT,
            buffer, size, 0, 0, request, sizeof(XoMessageRequest),
            MESSAGING_TIMEOUT, started->context.event, &started->post, 0, 0);
        if (hr >= 0) {
            started->posting = TRUE;
            started->state = XO_MESSAGE_TASK_POSTING;
            *task = &started->context;
            started = 0;
        }
    }
    if (started != 0) {
        message_task_close(&started->context);
    }
    return hr;
}

// reuse the completed POST task and its reply buffer to request details for
// message id. if the new POST fails to start, the request is never retried
static __forceinline HRESULT message_details_post(CXo *xo, XoMessageTask *task,
                                                  DWORD id, WORD details_size)
{
    xo->http_cleanup(&task->post.request);
    memset(&task->post, 0, sizeof(task->post));
    task->posting = FALSE;
    task->context.continue_task = &CXo::message_details_continue;
    XoMessageRequest *request = (XoMessageRequest *)(task + 1);
    request->type = DETAILS_REQUEST;
    request->length = REQUEST_LENGTH(sizeof(XoMessageRequest));
    request->number = xo->request_number++;
    xo->xnet_logon_poll(request->online_id, 0);
    request->user_id = xo->presence[task->user].xuid.qwUserID;
    request->id = id;
    request->flags_to_set = 0;
    request->flags_to_clear = 0;
    return xo->http_memory_post_start(
        XO_SERVICE_MESSAGING, DETAILS_THROTTLE_KIND, MESSAGING_PATH_TEXT,
        xo_reply_buffer(0, request, sizeof(XoMessageRequest)),
        DETAILS_BUFFER_SIZE(details_size), 0, 0, request,
        sizeof(XoMessageRequest), MESSAGING_TIMEOUT, task->context.event,
        &task->post, 0, 0);
}

// keep the first XO_MESSAGES unexpired summaries in reply order. notify
// handlers of additions and removals that pass message_is_for_title. reuse this
// task for the first details request and mark any others
// XO_MESSAGE_DETAILS_WANTED. handle errors as in message_details_continue
HRESULT CXo::message_list_continue(XONLINETASK_HANDLE handle)
{
    XoMessageTask *task = (XoMessageTask *)handle;
    XONLINETASK_HANDLE post;
    BYTE *buffer;
    DWORD size, status;
    ULONGLONG received, content_length;
    HRESULT hr;
    switch (task->state) {
    case XO_MESSAGE_TASK_ENDED:
        hr = task->post.request.result;
        break;
    case XO_MESSAGE_TASK_POSTING:
        post = &task->post.request.context;
        hr = task_continue(post);
        if (hr == XONLINETASK_S_RUNNING) {
            break;
        }
        if (hr < 0) {
            goto done;
        }
        hr = http_results(post, &buffer, &size, &received, &content_length,
                          &status, 0);
        if (hr < 0) {
            goto done;
        }
        {
            if (!buffer || status != XO_HTTP_STATUS_OK ||
                size < offsetof(XoMessageListReply, summaries)) {
                goto bad;
            }
            XoMessageListReply *reply = (XoMessageListReply *)buffer;
            if (reply->type != LIST_REPLY) {
                goto bad;
            }
            hr = reply->result;
            if (hr < 0) {
                goto done;
            }
            if (size < offsetof(XoMessageListReply, summaries) +
                           reply->count * sizeof(XoMessageSummary)) {
                goto bad;
            }
            BOOL retained[XO_MESSAGES];
            // @bug memory: added is indexed by a summary's place in the
            // reply, which has room for 129. a place past XO_MESSAGES lands
            // in retained, which follows added on the stack. the handlers
            // can then miss a summary that left the list, or be told of an
            // old one as new
            BOOL added[XO_MESSAGES];
            memset(retained, 0, sizeof(retained));
            memset(added, 0, sizeof(added));
            BOOL listed;
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            XoMessageList *list = presence[task->user].messages;
            WORD i;
            XoMessageSummary *summary = reply->summaries;
            for (i = 0; i < reply->count; summary++, i++) {
                if (!message_summary_validate(summary)) {
                    goto bad;
                }
                if (!xo_message_is_expired(summary, &now)) {
                    WORD j;
                    XoMessageSummary *entry = list->messages;
                    for (j = 0; j < list->count; entry++, j++) {
                        if (entry->id == summary->id) {
                            retained[j] = TRUE;
                            break;
                        }
                    }
                    if (j >= list->count) {
                        added[i] = TRUE;
                        for (DWORD n = 0; n < list->fetch_count; n++) {
                            if (list->fetch_ids[n] == summary->id) {
                                list->fetch_count--;
                                if (n < list->fetch_count) {
                                    memmove(&list->fetch_ids[n],
                                            &list->fetch_ids[n + 1],
                                            (list->fetch_count - n) *
                                                sizeof(DWORD));
                                }
                                break;
                            }
                        }
                    }
                }
            }
            summary = list->messages;
            for (i = 0; i < list->count; summary++, i++) {
                if (!retained[i]) {
                    if (summary->flags & XO_MESSAGE_DETAILS_WANTED) {
                        summary->flags &= ~XO_MESSAGE_DETAILS_WANTED;
                        list->details_wanted--;
                    }
                    if (message_is_for_title(summary, &listed)) {
                        message_list_tell_gone(task->user, summary);
                    }
                }
            }
            WORD details_size;
            DWORD requested_id = 0;
            list->count = 0;
            list->details_wanted = 0;
            memset(list->messages, 0, XO_MESSAGES * sizeof(XoMessageSummary));
            XoMessageSummary *entry = list->messages;
            summary = reply->summaries;
            for (i = 0; i < reply->count; summary++, i++) {
                if (!xo_message_is_expired(summary, &now)) {
                    *entry = *summary;
                    if (added[i] && message_is_for_title(entry, &listed)) {
                        BOOL tell = TRUE;
                        for (int n = 0; n < XO_MESSAGE_HANDLERS; n++) {
                            XoMessageCallbacks *callbacks =
                                &message_callbacks[n];
                            XoMessageNoticeCallback notice = callbacks->notice;
                            if (notice != 0 &&
                                (callbacks->user == XO_MESSAGE_ALL_USERS ||
                                 callbacks->user == task->user)) {
                                void *context = callbacks->context;
                                if ((this->*notice)(context, task->user, FALSE,
                                                    entry)) {
                                    if (requested_id == 0) {
                                        requested_id = entry->id;
                                        details_size = entry->details_size;
                                    } else if (requested_id != entry->id &&
                                               !(entry->flags &
                                                 XO_MESSAGE_DETAILS_WANTED)) {
                                        entry->flags |=
                                            XO_MESSAGE_DETAILS_WANTED;
                                        list->details_wanted++;
                                    }
                                    tell = FALSE;
                                }
                            }
                        }
                        message_presence_word_clear(task->user, entry);
                        if (tell) {
                            notify.user_message_record(task->user, entry);
                        }
                    }
                    entry++;
                    list->count++;
                    if (list->count >= XO_MESSAGES) {
                        break;
                    }
                }
            }
            if (requested_id != 0) {
                hr = message_details_post(this, task, requested_id,
                                          details_size);
                if (hr < 0) {
                    goto done;
                }
                task->posting = TRUE;
                return XONLINETASK_S_RUNNING;
            }
            hr = XONLINETASK_S_SUCCESS;
            goto done;
        }
    bad:
        hr = XONLINE_E_SERVER_ERROR;
    done:
        task->post.request.result = hr;
        task->state = XO_MESSAGE_TASK_ENDED;
        break;
    }
    return hr;
}

// pass the summary to message_list_insert. if a handler requests details, reuse
// this task to fetch them. handle errors as in message_details_continue
HRESULT CXo::message_summary_continue(XONLINETASK_HANDLE handle)
{
    XoMessageTask *task = (XoMessageTask *)handle;
    XONLINETASK_HANDLE post;
    BYTE *buffer;
    XoMessageSummaryReply *reply;
    XoMessageSummary *summary;
    DWORD size, status, id;
    WORD details_size;
    ULONGLONG received, content_length;
    HRESULT hr;
    switch (task->state) {
    case XO_MESSAGE_TASK_ENDED:
        hr = task->post.request.result;
        break;
    case XO_MESSAGE_TASK_POSTING:
        post = &task->post.request.context;
        hr = task_continue(post);
        if (hr == XONLINETASK_S_RUNNING) {
            break;
        }
        if (hr < 0) {
            goto done;
        }
        hr = http_results(post, &buffer, &size, &received, &content_length,
                          &status, 0);
        if (hr < 0) {
            goto done;
        }
        if (buffer == 0 || status != XO_HTTP_STATUS_OK ||
            size < sizeof(XoMessageSummaryReply)) {
            goto bad;
        }
        reply = (XoMessageSummaryReply *)buffer;
        if (reply->type != SUMMARY_REPLY) {
            goto bad;
        }
        hr = reply->result;
        if (hr < 0) {
            goto done;
        }
        summary = &reply->summary;
        if (!message_summary_validate(summary)) {
            goto bad;
        }
        if (message_list_insert(task->user, summary)) {
            id = reply->summary.id;
            details_size = reply->summary.details_size;
            hr = message_details_post(this, task, id, details_size);
            if (hr < 0) {
                goto done;
            }
            task->posting = TRUE;
            return XONLINETASK_S_RUNNING;
        }
        hr = XONLINETASK_S_SUCCESS;
        goto done;
    bad:
        hr = XONLINE_E_SERVER_ERROR;
    done:
        task->post.request.result = hr;
        task->state = XO_MESSAGE_TASK_ENDED;
        break;
    }
    return hr;
}

// return whether handle's task asks for the summary of message id
BOOL CXo::message_summary_task_is_for(XONLINETASK_HANDLE handle, DWORD user,
                                      DWORD id)
{
    if (handle->continue_task != &CXo::message_summary_continue) {
        return FALSE;
    }
    return ((XoMessageRequest *)((XoMessageTask *)handle + 1))->id == id;
}

#define LIST_REQUEST_SIZE offsetof(XoMessageRequest, id)
#define LIST_BUFFER_SIZE                                                       \
    (offsetof(XoMessageListReply, summaries) +                                 \
     XO_MESSAGES * sizeof(XoMessageSummary) + REPLY_SLACK)

// start a request for user's list. a failure leaves *task null
HRESULT CXo::message_list_request(DWORD user, void *event,
                                  XONLINETASK_HANDLE *task)
{
    *task = 0;
    XoMessageTask *started = 0;
    XoMessageRequest *request;
    BYTE *buffer;
    HRESULT hr = message_request_create(
        TRUE, LIST_REQUEST, sizeof(XoMessageRequest), LIST_BUFFER_SIZE, user,
        &CXo::message_list_continue, event, &started, &request, &buffer);
    if (hr >= 0) {
        request->length = REQUEST_LENGTH(LIST_REQUEST_SIZE);
        request->user_id = presence[user].xuid.qwUserID;
        hr = http_memory_post_start(
            XO_SERVICE_MESSAGING, REQUEST_THROTTLE_KIND, MESSAGING_PATH_TEXT,
            buffer, LIST_BUFFER_SIZE, 0, 0, request, LIST_REQUEST_SIZE,
            MESSAGING_TIMEOUT, started->context.event, &started->post, 0, 0);
        if (hr >= 0) {
            started->posting = TRUE;
            started->state = XO_MESSAGE_TASK_POSTING;
            *task = &started->context;
            started = 0;
        }
    }
    if (started != 0) {
        message_task_close(&started->context);
    }
    return hr;
}

#define SUMMARY_REQUEST_SIZE offsetof(XoMessageRequest, flags_to_set)
// room for details too, which the task may go on to ask for
#define SUMMARY_BUFFER_SIZE DETAILS_BUFFER_SIZE(DETAILS_MOST)

// request the summary of user's message id. a failure leaves *task null
HRESULT CXo::message_summary_request(DWORD user, DWORD id, void *event,
                                     XONLINETASK_HANDLE *task)
{
    *task = 0;
    XoMessageTask *started = 0;
    XoMessageRequest *request;
    BYTE *buffer;
    HRESULT hr = message_request_create(
        TRUE, SUMMARY_REQUEST, sizeof(XoMessageRequest), SUMMARY_BUFFER_SIZE,
        user, &CXo::message_summary_continue, event, &started, &request,
        &buffer);
    if (hr >= 0) {
        request->length = REQUEST_LENGTH(SUMMARY_REQUEST_SIZE);
        request->user_id = presence[user].xuid.qwUserID;
        request->id = id;
        hr = http_memory_post_start(
            XO_SERVICE_MESSAGING, REQUEST_THROTTLE_KIND, MESSAGING_PATH_TEXT,
            buffer, SUMMARY_BUFFER_SIZE, 0, 0, request, SUMMARY_REQUEST_SIZE,
            MESSAGING_TIMEOUT, started->context.event, &started->post, 0, 0);
        if (hr >= 0) {
            started->posting = TRUE;
            started->state = XO_MESSAGE_TASK_POSTING;
            *task = &started->context;
            started = 0;
        }
    }
    if (started != 0) {
        message_task_close(&started->context);
    }
    return hr;
}

// the reply buffer starts at flags_to_clear, just past the pending request
#define PENDING_REQUEST_SIZE offsetof(XoMessageRequest, flags_to_clear)
#define PENDING_REPLY_SIZE 0x100

void CXo::messaging_poll(XONLINETASK_HANDLE task)
{
    DWORD user;
    BOOL record_only = FALSE;
    BOOL any_list = FALSE;
    BOOL busy = FALSE;
    WORD i;
    DWORD n;
    if (record_unhandled != 0) {
        DWORD handler;
        for (handler = 0; handler < XO_MESSAGE_HANDLERS; handler++) {
            if (message_callbacks[handler].notice != 0) {
                break;
            }
        }
        if (handler >= XO_MESSAGE_HANDLERS) {
            record_only = TRUE;
        }
    }
    for (user = 0; user < XONLINE_MAX_LOGON_USERS; user++) {
        XoMessageList *list = presence[user].messages;
        if (list == 0) {
            continue;
        }
        any_list = TRUE;
        if (list->task != 0) {
            HRESULT hr = task_continue(list->task);
            if (hr != XONLINETASK_S_RUNNING) {
                task_close(list->task);
                list->task = 0;
                while (list->pending != 0) {
                    XoMessageTask *pending = list->pending;
                    list->pending = pending->next;
                    XoMessageRequest *request =
                        (XoMessageRequest *)(pending + 1);
                    hr = http_memory_post_start(
                        XO_SERVICE_MESSAGING, REQUEST_THROTTLE_KIND,
                        MESSAGING_PATH_TEXT,
                        xo_reply_buffer(0, request, PENDING_REQUEST_SIZE),
                        PENDING_REPLY_SIZE, 0, 0, request, PENDING_REQUEST_SIZE,
                        MESSAGING_TIMEOUT, pending->context.event,
                        &pending->post, 0, 0);
                    if (hr < 0) {
                        message_task_close(&pending->context);
                        presence[user].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                    } else {
                        pending->posting = TRUE;
                        pending->state = XO_MESSAGE_TASK_POSTING;
                        list->task = &pending->context;
                        busy = TRUE;
                        break;
                    }
                }
            } else {
                busy = TRUE;
            }
        }
        XoSequenceChange added, removed;
        memset(&added, 0, sizeof(added));
        memset(&removed, 0, sizeof(removed));
        if (notify.user_update(user, record_only, &added, &removed)) {
            // XNet keeps too few ids for these changes. fetch the whole list
            if (added.count > XO_SEQUENCE_IDS ||
                removed.count > XO_SEQUENCE_IDS) {
                presence[user].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                continue;
            }
            // remove each message from the list. if its summary request is
            // active or queued, mark the whole list for refresh
            for (n = 0; n < removed.count; n++) {
                WORD old_count = list->count;
                XoMessageSummary *entry = list->messages;
                for (i = 0; i < old_count; entry++, i++) {
                    if (entry->id == removed.ids[n]) {
                        BOOL listed;
                        if (message_is_for_title(entry, &listed)) {
                            message_list_tell_gone(user, entry);
                        }
                        list->count--;
                        if (i < list->count) {
                            memmove(entry, entry + 1,
                                    (list->count - i) * sizeof(*entry));
                        }
                        break;
                    }
                }
                if (i >= old_count) {
                    if (list->task != 0 &&
                        message_summary_task_is_for(list->task, user,
                                                    removed.ids[n])) {
                        presence[user].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                        added.count = 0;
                        break;
                    }
                    DWORD j;
                    for (j = 0; j < list->fetch_count; j++) {
                        if (list->fetch_ids[j] == removed.ids[n]) {
                            presence[user].flags |=
                                XO_PRESENCE_USER_MESSAGES_STALE;
                            added.count = 0;
                            break;
                        }
                    }
                    // @bug logic: i is the old list count. the index into
                    // fetch_ids is j. if i < fetch_count, an ID missing from
                    // both lists ends the scan and later removals are missed
                    if (i < list->fetch_count) {
                        break;
                    }
                }
            }
            if (added.count > 0) {
                if (list->fetch_count + added.count > XO_MESSAGE_FETCHES) {
                    presence[user].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                } else {
                    for (DWORD k = 0; k < added.count; k++) {
                        DWORD j;
                        for (j = 0; j < removed.count; j++) {
                            if (removed.ids[j] == added.ids[k]) {
                                presence[user].flags |=
                                    XO_PRESENCE_USER_MESSAGES_STALE;
                                break;
                            }
                        }
                        if (j < removed.count) {
                            break;
                        }
                        list->fetch_ids[list->fetch_count++] = added.ids[k];
                    }
                }
            }
        }
    }
    if (!any_list || busy || record_only) {
        return;
    }
    if (service_info_get(XO_SERVICE_MESSAGING, 0) < 0) {
        for (user = 0; user < XONLINE_MAX_LOGON_USERS; user++) {
            if (presence[user].messages != 0) {
                presence[user].flags &= ~XO_PRESENCE_USER_FIRST_POLL;
                notify.users[user].first_poll = FALSE;
            }
        }
        return;
    }
    // only one request runs at a time across all users. for each user, refresh
    // a stale list first, then fetch requested details, then a new summary
    for (user = 0; user < XONLINE_MAX_LOGON_USERS; user++) {
        XoMessageList *list = presence[user].messages;
        if (list == 0) {
            continue;
        }
        // @bug logic: each branch clears a flag or removes an ID before
        // starting its request. if the service throttles the request or startup
        // otherwise fails, the next poll skips that work
        if (presence[user].flags & XO_PRESENCE_USER_MESSAGES_STALE) {
            presence[user].flags &= ~XO_PRESENCE_USER_MESSAGES_STALE;
            list->fetch_count = 0;
            if (message_list_request(user, task->event, &list->task) == S_OK) {
                return;
            }
        }
        if (list->details_wanted > 0) {
            XoMessageSummary *entry = list->messages;
            for (i = 0; i < list->count; entry++, i++) {
                if (entry->flags & XO_MESSAGE_DETAILS_WANTED) {
                    entry->flags &= ~XO_MESSAGE_DETAILS_WANTED;
                    list->details_wanted--;
                    if (message_details_request(
                            TRUE, user, entry->id, entry->details_size, 0, 0,
                            task->event, &list->task) == S_OK) {
                        return;
                    }
                }
            }
        }
        if (presence[user].flags & XO_PRESENCE_USER_FIRST_POLL) {
            presence[user].flags &= ~XO_PRESENCE_USER_FIRST_POLL;
            notify.users[user].first_poll = FALSE;
        }
        if (list->fetch_count > 0) {
            DWORD id = list->fetch_ids[0];
            list->fetch_count--;
            if (list->fetch_count != 0) {
                memmove(list->fetch_ids, list->fetch_ids + 1,
                        list->fetch_count * sizeof(DWORD));
            }
            if (message_summary_request(user, id, task->event, &list->task) ==
                S_OK) {
                return;
            }
        }
    }
}
