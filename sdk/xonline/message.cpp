// local message queries, task results, message detail cleanup and handler
// removal

#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/messaging.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/message/text.inc"
#include "xonline/message/values.inc"

// a second in a FILETIME's units of 100 ns
#define FILE_TIME_SECOND 10000000

// attribute ID flags
#define ATTRIBUTE_CHECKED 0x80 // check the type of any listed ID
#define ATTRIBUTE_SHARED 0x40 // use the SHARED_KIND tag list

#define SHARED_KIND 0 // attributes shared by all message kinds
#define LISTED_KINDS 8 // kinds below this limit have a list

// each message kind fixes the types of listed attributes. unlisted IDs pass
#pragma pack(push, 2)
struct XoMessageAttributeList {
    WORD count;
    WORD *tags;
};
#pragma pack(pop)

// a messaging task as CXo::message_task_result reads it
struct XoMessageResultTask {
    XoMessageTask task;
    BYTE unk_17c[0x210 - sizeof(XoMessageTask)];
    XoMessageResult result;
};

WORD xo_message_attribute_tags_0[5] = {
#include "xonline/message/xo_message_attribute_tags_0.inc"
};

WORD xo_message_attribute_tags_3[1] = {
#include "xonline/message/xo_message_attribute_tags_3.inc"
};

WORD xo_message_attribute_tags_4[1] = {
#include "xonline/message/xo_message_attribute_tags_4.inc"
};

WORD xo_message_attribute_tags_5[16] = {
#include "xonline/message/xo_message_attribute_tags_5.inc"
};

WORD xo_message_attribute_tags_7[1] = {
#include "xonline/message/xo_message_attribute_tags_7.inc"
};

XoMessageAttributeList xo_message_attribute_lists[LISTED_KINDS] = {
#include "xonline/message/xo_message_attribute_lists.inc"
};

// nothing in the game reads these two. the format takes a byte, a 64-bit
// number, a GUID and another byte
ULONGLONG unread_4181b8 = UNREAD_NUMBER_INITIAL;
extern const char xo_message_path_format[] = UNREAD_NAME_FORMAT_TEXT;

// the seconds from the start of 1601, which a FILETIME counts from, to the
// start of 2003, which a message's times count from
#define SECONDS_1601_TO_2003 12685852800

ULONGLONG xo_message_time_to_file_time(DWORD seconds)
{
    return ((ULONGLONG)seconds + SECONDS_1601_TO_2003) * FILE_TIME_SECOND;
}

BOOL xo_message_is_expired(const XoMessageSummary *summary, const FILETIME *now)
{
    LONGLONG past_expiry =
        *(const ULONGLONG *)now -
        (LONGLONG)summary->lifetime * (60 * FILE_TIME_SECOND) -
        xo_message_time_to_file_time(summary->sent);
    return past_expiry > 0;
}

BOOL xo_message_attribute_allowed(BYTE kind, WORD tag)
{
    if ((tag & ATTRIBUTE_CHECKED) == 0) {
        return TRUE;
    }
    if (tag & ATTRIBUTE_SHARED) {
        kind = SHARED_KIND;
    } else if (kind >= LISTED_KINDS) {
        return TRUE;
    }
    WORD count = xo_message_attribute_lists[kind].count;
    WORD *tags = xo_message_attribute_lists[kind].tags;
    for (WORD i = 0; i < count; i++) {
        if ((BYTE)tag == (BYTE)tags[i] && tag != tags[i]) {
            return FALSE;
        }
    }
    return TRUE;
}

#define DETAILS_TAG 0x93 // of a message's details, and of their block

HRESULT CXo::message_details_free(XoMessageDetails *details)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    // @hack redundant: the null test, which mem_free makes too
    if (details->block != 0) {
        mem_free(details->block, DETAILS_TAG);
    }
    mem_free(details, DETAILS_TAG);
    return S_OK;
}

void CXo::message_handler_remove(XoMessageNoticeCallback notice,
                                 XoMessageDetailsCallback details, DWORD user,
                                 void *context)
{
    for (DWORD i = 0; i < XO_MESSAGE_HANDLERS; i++) {
        if (message_callbacks[i].notice == notice &&
            message_callbacks[i].details == details &&
            message_callbacks[i].user == user &&
            message_callbacks[i].context == context) {
            message_callbacks[i].notice = 0;
            message_callbacks[i].details = 0;
            message_callbacks[i].user = XO_MESSAGE_ALL_USERS;
            message_callbacks[i].context = 0;
            return;
        }
    }
}

XoMessageResult *CXo::message_task_result(XONLINETASK_HANDLE task)
{
    return &((XoMessageResultTask *)task)->result;
}
