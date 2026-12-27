// console address, user attributes, events and timers shared with XOnline,
// including the send rate and key exchange clock

#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/ip/sec.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"

DWORD XnStack::title_xnaddr_get(XNADDR *xnaddr)
{
    XnDpcScope dpc;
    memset(xnaddr, 0, sizeof(XNADDR));
    xnaddr->ina.s_addr = addr;
    memcpy(xnaddr->abEnet, enet_addr, sizeof(xnaddr->abEnet));
    DWORD result = XNET_GET_XNADDR_PENDING;
    if (network_status & XN_STATUS_DONE) {
        if (addressing_state == ADDRESSING_STATIC_DONE) {
            result = XNET_GET_XNADDR_STATIC;
        } else if (addressing_state == ADDRESSING_DHCP_BOUND ||
                   addressing_state == ADDRESSING_DHCP_RENEWING ||
                   addressing_state == ADDRESSING_DHCP_REBINDING) {
            result = XNET_GET_XNADDR_DHCP;
        } else if (addressing_state == ADDRESSING_PPP_UP) {
            result = XNET_GET_XNADDR_PPPOE | XNET_GET_XNADDR_GATEWAY;
        } else {
            result = XNET_GET_XNADDR_ETHERNET;
        }
        if (gateways[0] != 0) {
            result |= XNET_GET_XNADDR_GATEWAY;
        }
        if (dns[0] != 0) {
            result |= XNET_GET_XNADDR_DNS;
        }
        if (logon_state >= LOGON_DONE && logon_assoc) {
            xnaddr->inaOnline = logon_assoc->server_info.online_addr;
            // @hack spelling: assign wPortOnline by dereferencing a conditional
            // between two port addresses. the conditional can select the port
            // values directly
            xnaddr->wPortOnline =
                *(nat_port != 0 && (addressing_flags & ADDRESSING_NAT_PORT_SET)
                      ? &nat_port
                      : &logon_assoc->server_info.online_port);
            memcpy(xnaddr->abOnline, logon_assoc->server_info.online_id,
                   sizeof(xnaddr->abOnline));
            result |= XNET_GET_XNADDR_ONLINE;
        }
        if (network_status & XN_STATUS_TROUBLESHOOT) {
            result |= XNET_GET_XNADDR_TROUBLESHOOT;
        }
    }
    return result;
}

void XnStack::logon_users_finish(void)
{
    if (logon_state != LOGON_USERS) {
        return;
    }
    XnSecAssoc *assoc = sec_assocs;
    for (UINT left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if ((assoc->flags & SEC_ASSOC_SERVER) &&
            (assoc->state == SEC_STATE_USERS_SENT ||
             (assoc->state >= SEC_STATE_SENT &&
              assoc->state <= SEC_STATE_CHALLENGED))) {
            return;
        }
    }
    logon_state = LOGON_DONE;
    KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
}

DWORD XnStack::user_attr1_get(DWORD user)
{
    XnDpcScope dpc;
    return user < XN_USERS ? users[user].attrs[1] : 0;
}

// the part of an attribute's first word that gives its slot and its words
#define USER_ATTR_PLACE_MASK                                                   \
    (USER_ATTR_SLOT_MASK << USER_ATTR_SLOT_SHIFT | USER_ATTR_WORDS_MASK)

BOOL XnStack::user_attrs_read(DWORD user, DWORD *attrs, UINT count)
{
    XnDpcScope dpc;
    if (user < XN_USERS) {
        XnUser *record = &users[user];
        DWORD *attr = attrs;
        UINT left = count;
        while (left > 0) {
            DWORD first = *attr;
            UINT slot = (first >> USER_ATTR_SLOT_SHIFT) & USER_ATTR_SLOT_MASK;
            UINT words = (first & USER_ATTR_WORDS_MASK) + 1;
            DWORD *kept = &record->attrs[slot];
            if (words > left || words + slot > USER_ATTR_SLOTS) {
                break;
            }
            DWORD kept_first = *kept;
            // @hack redundant: the version test repeats below. one if can
            // enclose both blocks
            // @hack spelling: write both version tests with > 0, though != 0
            // gives the same result
            if ((kept_first & USER_ATTR_VERSION_MASK) > 0 &&
                (((kept_first >> USER_ATTR_SLOT_SHIFT) & USER_ATTR_SLOT_MASK) !=
                     slot ||
                 (kept_first & USER_ATTR_WORDS_MASK) != words - 1)) {
                break;
            }
            if ((kept_first & USER_ATTR_VERSION_MASK) > 0) {
                memcpy(attr, kept, words * sizeof(DWORD));
            } else {
                *attr = first & USER_ATTR_PLACE_MASK;
                if (words > 1) {
                    memset(attr + 1, 0, (words - 1) * sizeof(DWORD));
                }
            }
            left -= words;
            attr += words;
        }
        return TRUE;
    }
    return FALSE;
}

BOOL XnStack::user_attrs_update(DWORD user, const DWORD *attrs, UINT count)
{
    XnDpcScope dpc;
    if (user < XN_USERS) {
        XnUser *record = &users[user];
        const DWORD *attr = attrs;
        UINT left = count;
        BOOL changed = FALSE;
        while (left > 0) {
            DWORD first = *attr;
            UINT slot = (first >> USER_ATTR_SLOT_SHIFT) & USER_ATTR_SLOT_MASK;
            UINT words = (first & USER_ATTR_WORDS_MASK) + 1;
            DWORD *kept = &record->attrs[slot];
            DWORD version = first & USER_ATTR_VERSION_MASK;
            if (words > left) {
                break;
            }
            // @hack redundant: the version tested against 0, which the test
            // against the kept version implies
            if (version != 0 && words + slot <= USER_ATTR_SLOTS &&
                version > (*kept & USER_ATTR_VERSION_MASK)) {
                memcpy(kept, attr, words * sizeof(DWORD));
                changed = TRUE;
            }
            attr += words;
            left -= words;
        }
        if (changed) {
            for (int i = 0; i < USER_EVENTS; i++) {
                if (record->events[i]) {
                    KeSetEvent(record->events[i], EVENT_INCREMENT, FALSE);
                }
            }
        }
        return TRUE;
    }
    return FALSE;
}

DWORD XnStack::user_event_add(DWORD user, HANDLE event)
{
    XnDpcScope dpc;
    if (user < XN_USERS) {
        XnUser *record = &users[user];
        // @bug logic: kevent is not tested. for a handle that names no event,
        // the first free slot stays empty, and its number is returned. with no
        // slot free, ObfDereferenceObject is given null
        PKEVENT kevent = EVENT_FROM_HANDLE(event);
        for (int i = 0; i < USER_EVENTS; i++) {
            if (record->events[i] == 0) {
                record->events[i] = kevent;
                return i + 1;
            }
        }
        ObfDereferenceObject(kevent);
    }
    return 0;
}

DWORD XnStack::user_event_remove(DWORD user, DWORD slot)
{
    XnDpcScope dpc;
    if (user < XN_USERS && slot > 0 && slot <= USER_EVENTS) {
        XnUser *record = &users[user];
        if (record->events[slot - 1]) {
            ObfDereferenceObject(record->events[slot - 1]);
            record->events[slot - 1] = 0;
            return 1;
        }
    }
    return 0;
}

#define RATE_LIMIT_MIN 4000 // bits per second
#define RATE_LIMIT_MAX 100000000
#define RATE_WINDOW_SECONDS_MIN 1
#define RATE_WINDOW_SECONDS_MAX 3600

void XnStack::rate_limit_set(DWORD bits_per_sec, DWORD seconds)
{
    XnDpcScope dpc;
    rate_limit = bits_per_sec ? __min(__max(bits_per_sec, RATE_LIMIT_MIN),
                                      RATE_LIMIT_MAX)
                              : 0;
    rate_window = __min(__max(seconds, RATE_WINDOW_SECONDS_MIN),
                        RATE_WINDOW_SECONDS_MAX) *
                  MSEC_PER_SECOND;
    rate_tick = KeTickCount;
}

void XnStack::keyex_clock_reset(void)
{
    XnDpcScope dpc;
    KeQuerySystemTime(&keyex_clock);
}

#define EVENT_TIMER_EXTRA_MSEC 25 // added to every wait

void XnStack::event_timer_set(XnEventTimer *timer, HANDLE event, DWORD msec)
{
    XnDpcScope dpc;
    if (timer->routine == 0) {
        timer->init(&XnStack::event_timer_fire);
    }
    if (timer->event) {
        ObfDereferenceObject(timer->event);
        timer->event = 0;
    }
    if (msec != INFINITE) {
        DWORD elapsed = KeTickCount - kernel_ticks;
        if (elapsed > MSEC_PER_TICK) {
            elapsed = MSEC_PER_TICK;
        }
        // the milliseconds left until the clock's next tick
        DWORD to_next = MSEC_PER_TICK - elapsed;
        // @hack spelling: msec becomes the timer tick in place over two steps.
        // one sum into a separate local also gives the tick. INFINITE stays
        // unchanged since TIMER_INFINITE is the same number
        msec += EVENT_TIMER_EXTRA_MSEC;
        if (msec < to_next) {
            msec = 0;
        } else {
            // @bug arithmetic: the product passes 32 bits for a wait of about
            // 9.9 days or more, and the timer fires early by a multiple of
            // that. the sum above passes them too, from 0xffffffe7 on
            msec = (msec - to_next + MSEC_PER_TICK - 1) * TICKS_PER_SECOND /
                   MSEC_PER_SECOND;
        }
        msec += ticks + 1;
        timer->event = EVENT_FROM_HANDLE(event);
    }
    timer_set(timer, msec);
}
