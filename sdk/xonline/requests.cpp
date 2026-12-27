// handlers for friend request results, statistics upload requests and
// XO_MESSAGE_KIND_4 messages

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/messaging.h"
#include "xonline/presence.h"
#include "xonline/section.h"
#include "xonline/stats.h"
#include "xonline/task.h"

// errors of the library's. nothing in the game reads them
HRESULT unread_418260[4] = {
#include "xonline/requests/unread_418260.inc"
};

void CXo::friend_request_complete(XONLINETASK_HANDLE task, HRESULT hr)
{
    XoMessageResult *result = message_task_result(task);
    DWORD user = message_task_user(task);
    if (hr >= 0) {
        hr = XONLINETASK_S_SUCCESS;
    } else if (hr == HRESULT_FROM_WIN32(ERROR_USER_EXISTS)) {
        hr = XO_E_PRESENCE_USER_EXISTS;
    } else if (hr == HRESULT_FROM_WIN32(ERROR_NO_SUCH_USER)) {
        hr = XO_E_PRESENCE_NO_SUCH_USER;
    }
    result->unk_8 = 0;
    result->hr = hr;
    presence[user].friend_request_task = 0;
    SetEvent(task->event);
}

#define UPLOAD_HEAD_SIZE                                                       \
    (offsetof(XoStatsUploadTask, name) - offsetof(XoStatsUploadTask, data))

HRESULT CXo::stats_upload_prepare(XoStatsRequest *request, const BYTE *data,
                                  DWORD length)
{
    DWORD size = sizeof(request->upload_data);
    // @bug memory: the copy can exceed upload_data because size goes unchecked.
    // a kind other than 1 or 2 leaves size at sizeof(request->upload_data), so
    // the count and entries are read starting at that offset in data
    xo_stats_data_measure(data, &size);
    XoStatsUploadTask *upload = &request->upload;
    memcpy(request->upload_data, data, size);
    request->upload_data_size = size;
    // @hack spelling: these stores skip around the struct, though they can
    // follow field order
    request->unk_5a0 = 1;
    request->unk_5b0 = request->upload_task;
    request->upload_task_size = sizeof(request->upload_task);
    request->unk_5a4 = 0;
    request->unk_5a8 = request->upload_task;
    request->unk_5b4 = 0;
    task_context_init(&upload->context);
    // @hack spelling: data moves past the parts here. that step could sit next
    // to the count read
    data += size;
    upload->context.continue_task = &CXo::stats_upload_continue;
    upload->context.close_task = &CXo::stats_upload_close;
    upload->context.event = request->context.event;
    upload->state = XO_STATS_UPLOAD_START;
    upload->title_id = title_id;
    upload->owner_title_id = 0;
    upload->owner_game_region = 0;
    upload->name_length = request->upload_stats.head.name_length;
    upload->count = *(const WORD *)data;
    data += sizeof(WORD);
    if (upload->count > XO_STATS_UPLOAD_ENTRIES_MOST) {
        return XO_E_STATS_UPLOAD_INVALID;
    }
    if (upload->name_length > XO_STATS_UPLOAD_NAME_MOST) {
        return XO_E_STATS_UPLOAD_NAME;
    }
    // @bug memory: the name is copied up to a zero, not for name_length bytes,
    // so one without a zero runs on through upload_data and past the request
    strcpy(upload->name, request->upload_stats.name);
    size = upload->count * XO_STATS_UPLOAD_ENTRY_SIZE;
    memcpy(upload->name + upload->name_length, data, size);
    upload->data_size = upload->name_length + size + UPLOAD_HEAD_SIZE;
    return XO_S_STATS_UPLOAD_READY;
}

void CXo::presence_word_clear(DWORD user)
{
    DWORD *word = presence[user].word;
    if (word != 0) {
        *word = 0;
    }
}

void CXo::message_presence_word_clear(DWORD user, XoMessageSummary *summary)
{
    if (summary->kind == XO_MESSAGE_KIND_4) {
        presence_word_clear(user);
    }
}
