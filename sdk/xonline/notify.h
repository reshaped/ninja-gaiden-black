// XNet tracks additions and removals separately. each sequence number occupies
// the upper 24 bits of a word. each user has a ring of pending notifications
#ifndef XONLINE_NOTIFY_H
#define XONLINE_NOTIFY_H

#include <xonline.h>

class CXo;
struct XoMessageSummary;

#define XO_SEQUENCE_NONE 0x100 // the word of a sequence that hasn't moved
#define XO_SEQUENCE_IDS 3 // how many of a sequence's messages XNet keeps
#define XO_RECENT_MESSAGES 8 // the messages a user's ring keeps

#pragma pack(push, 1)

struct XoRecentMessage {
    BYTE kind;
    DWORD id; // 0 for a free entry
    // some of the message's flags, each moved to another bit by record
    DWORD flags;
};

#pragma pack(pop)

// a ring of a user's last messages that the title is to hear of. nothing in
// the game reads it
class XoRecentMessages
{
  public:
    DWORD head; // the entry the next message takes
    DWORD tail; // the oldest message's entry
    BOOL overflowed; // a message has replaced the oldest
    XoRecentMessage messages[XO_RECENT_MESSAGES];

    XoRecentMessages();
    void record(BYTE kind, DWORD id, DWORD flags);
    // advance index, wrapping to zero after the last entry
    void next(DWORD &index)
    {
        // @hack spelling: next updates index by reference. it could return the
        // new index
        if (++index >= XO_RECENT_MESSAGES) {
            index = 0;
        }
    }
};

// total number of changes and the most recent IDs, newest last
struct XoSequenceChange {
    DWORD count; // may exceed XO_SEQUENCE_IDS
    DWORD ids[XO_SEQUENCE_IDS]; // first min(count, XO_SEQUENCE_IDS) are valid
    // message kind in the high byte and flags in the low 24 bits. zero if the
    // sequence has no details
    DWORD details[XO_SEQUENCE_IDS];
};

// notification state for one logged-in user
class XoUserNotify
{
  public:
    CXo *xo;
    BOOL first_poll; // as XO_PRESENCE_USER_FIRST_POLL. nothing reads it
    DWORD user; // the index by which it reads XNet's attributes
    DWORD query_time; // the GetTickCount of its last read, or 0
    // _SLOT constants in notify.cpp index the sequence words read from XNet.
    // each word precedes the IDs or details of the last XO_SEQUENCE_IDS
    // messages, newest first
    DWORD values[15];
    DWORD sequences[4]; // the words last seen, by notify.cpp's LAST_ indices
    XoRecentMessages recent;

    XoUserNotify();
    void sequences_reset()
    {
        sequences[0] = XO_SEQUENCE_NONE;
        sequences[1] = XO_SEQUENCE_NONE;
        sequences[2] = XO_SEQUENCE_NONE;
        sequences[3] = XO_SEQUENCE_NONE;
    }
    void user_set(DWORD user, CXo *xo);
    void sequences_query();
    // return FALSE if change is null or the sequence hasn't advanced. in the
    // latter case set only change->count to zero. otherwise report the changes
    // since *last and update *last from values[index] with the low byte
    // cleared. with_details also fills change->details and updates *last_detail
    // from values[detail_index] with the same mask
    BOOL sequence_advance(BOOL with_details, int index, int detail_index,
                          DWORD *last, DWORD *last_detail,
                          XoSequenceChange *change);
    void message_record(BYTE kind, DWORD id, DWORD flags, BOOL from_attributes);
    BOOL sequences_update(BOOL record_messages, XoSequenceChange *added,
                          XoSequenceChange *removed);
};

// notification state in logon order
class CXoNotify
{
  public:
    XoUserNotify users[XONLINE_MAX_LOGON_USERS];

    // reset the sequences for this user
    void user_reset(DWORD user);
    // read attributes through xo and reset each user's sequences
    void users_bind(CXo *xo);
    // restore notification state for returning users and reset sequences for
    // new users. a user who moves retains the old slot index, so later queries
    // read the wrong attributes
    void users_match(XONLINE_USER *old_users, XONLINE_USER *new_users);
    // add a message to the user's ring
    void user_message_record(DWORD user, XoMessageSummary *message);
    // query XNet at most once every 15 ms. return FALSE with both counts zero
    // if nothing changed. if record_messages is set, add each new message
    // accepted by message_kind_is_shown to the user's ring
    BOOL user_update(DWORD user, BOOL record_messages, XoSequenceChange *added,
                     XoSequenceChange *removed);
};

#endif
