// XNet sequence counters and a ring of pending notifications for each user

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/messaging.h"
#include "xonline/notify.h"
#include "xonline/section.h"

// each sequence starts at the index in values matching its XNet attribute slot
#define ADDED_SLOT 3 // the ids of the messages added to the user's list
#define DETAILS_SLOT 7 // their details
#define REMOVED_SLOT 11 // the ids of those removed

// the top 24 bits of a sequence's word, which hold its number
#define SEQUENCE_MASK 0xffffff00
#define SEQUENCE_SHIFT 8

BOOL XoUserNotify::sequence_advance(BOOL with_details, int index,
                                    int detail_index, DWORD *last,
                                    DWORD *last_detail,
                                    XoSequenceChange *change)
{
    if (change != 0) {
        change->count = 0;
        DWORD sequence = values[index] & SEQUENCE_MASK;
        DWORD detail;
        if (with_details) {
            detail = values[detail_index] & SEQUENCE_MASK;
        }
        if (sequence > *last) {
            change->count = (sequence - *last) >> SEQUENCE_SHIFT;
            *last = sequence;
            if (with_details) {
                *last_detail = detail;
            }
            // XNet keeps the ids newest first. change takes them newest last
            DWORD newest = change->count > XO_SEQUENCE_IDS ? XO_SEQUENCE_IDS - 1
                                                           : change->count - 1;
            for (DWORD i = 0; i < XO_SEQUENCE_IDS; i++) {
                if (i < change->count) {
                    change->ids[newest - i] = values[index + 1 + i];
                    change->details[newest - i] =
                        with_details ? values[detail_index + 1 + i] : 0;
                } else {
                    change->ids[i] = 0;
                    change->details[i] = 0;
                }
            }
            return TRUE;
        }
    }
    return FALSE;
}

// request one to four words from the attribute at slot
#define ATTRIBUTE_HEAD(slot, words) ((slot) << 2 | ((words) - 1))

#define QUERY_INTERVAL 15 // minimum interval between reads in ms

void XoUserNotify::sequences_query()
{
    if (query_time != 0 && GetTickCount() - query_time < QUERY_INTERVAL) {
        return;
    }
    memset(values, 0, sizeof(values));
    // XNet overwrites each header with the requested words, then reads the next
    // header. the unused reads at slots 0 and 2 align later headers with their
    // slot numbers in values
    values[0] = ATTRIBUTE_HEAD(0, 2);
    values[2] = ATTRIBUTE_HEAD(2, 1);
    values[ADDED_SLOT] = ATTRIBUTE_HEAD(ADDED_SLOT, 1 + XO_SEQUENCE_IDS);
    values[DETAILS_SLOT] = ATTRIBUTE_HEAD(DETAILS_SLOT, 1 + XO_SEQUENCE_IDS);
    values[REMOVED_SLOT] = ATTRIBUTE_HEAD(REMOVED_SLOT, 1 + XO_SEQUENCE_IDS);
    xo->xnet_user_attrs_read(user, values, sizeof(values) / sizeof(values[0]));
    query_time = GetTickCount();
}

XoRecentMessages::XoRecentMessages()
{
    head = 0;
    tail = 0;
    overflowed = FALSE;
    for (int i = 0; i < XO_RECENT_MESSAGES; i++) {
        messages[i].id = 0;
    }
}

XoUserNotify::XoUserNotify()
{
    query_time = 0;
    first_poll = TRUE;
}

void XoRecentMessages::record(BYTE kind, DWORD id, DWORD flags)
{
    DWORD kept = 0;
    // overwrite the oldest entry if the ring is full
    if (head == tail && messages[head].id != 0) {
        overflowed = TRUE;
        next(tail);
    }
    messages[head].id = id;
    messages[head].kind = kind;
    if (flags & 8) {
        kept = 4;
    }
    if (flags & 0x10) {
        kept |= 8;
    }
    if (flags & 0x20) {
        kept |= 0x100;
    }
    messages[head].flags = (flags & 0xff0000) << 4 | kept;
    next(head);
}

void XoUserNotify::message_record(BYTE kind, DWORD id, DWORD flags,
                                  BOOL from_attributes)
{
    recent.record(kind, id, flags);
}

void CXoNotify::user_message_record(DWORD user, XoMessageSummary *message)
{
    users[user].message_record(message->kind, message->id, message->flags,
                               FALSE);
}

void CXoNotify::users_match(XONLINE_USER *old_users, XONLINE_USER *new_users)
{
    XoUserNotify saved[XONLINE_MAX_LOGON_USERS];
    memcpy(saved, users, sizeof(saved));
    for (int j = 0; j < XONLINE_MAX_LOGON_USERS; j++) {
        for (unsigned int i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (old_users[i].xuid.qwUserID != 0 &&
                old_users[i].xuid.qwUserID == new_users[j].xuid.qwUserID) {
                // @bug logic: users[j] still queries slot i after XNet moves
                // the user's attributes to j. slot i can be empty or belong to
                // another user. the game never initiates this change
                users[j] = saved[i];
                goto next;
            }
        }
        users[j].sequences_reset();
    next:;
    }
}

inline void XoUserNotify::user_set(DWORD user, CXo *xo)
{
    this->user = user;
    this->xo = xo;
    sequences_reset();
}

// the indices in sequences. nothing uses index 0
#define LAST_ADDED 1
#define LAST_DETAILS 2 // kept, and never compared
#define LAST_REMOVED 3

// a word of XoSequenceChange's details
#define DETAIL_KIND_SHIFT 24
#define DETAIL_FLAGS_MASK 0xffffff

BOOL XoUserNotify::sequences_update(BOOL record_messages,
                                    XoSequenceChange *added,
                                    XoSequenceChange *removed)
{
    sequences_query();
    BOOL changed =
        sequence_advance(TRUE, ADDED_SLOT, DETAILS_SLOT, &sequences[LAST_ADDED],
                         &sequences[LAST_DETAILS], added);
    if (changed && record_messages) {
        DWORD count = added->count;
        if (count > XO_SEQUENCE_IDS) {
            count = XO_SEQUENCE_IDS;
        }
        for (DWORD i = 0; i < count; i++) {
            BYTE kind = added->details[i] >> DETAIL_KIND_SHIFT;
            DWORD flags = added->details[i] & DETAIL_FLAGS_MASK;
            if (xo->message_kind_is_shown(kind, flags)) {
                message_record(kind, added->ids[i], flags, TRUE);
            }
        }
    }
    return sequence_advance(FALSE, REMOVED_SLOT, 0, &sequences[LAST_REMOVED], 0,
                            removed) |
           changed;
}

void CXoNotify::users_bind(CXo *xo)
{
    for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        users[i].user_set(i, xo);
    }
}

BOOL CXoNotify::user_update(DWORD user, BOOL record_messages,
                            XoSequenceChange *added, XoSequenceChange *removed)
{
    return users[user].sequences_update(record_messages, added, removed);
}
