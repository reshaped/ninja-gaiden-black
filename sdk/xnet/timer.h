// the stack clock advances at TICKS_PER_SECOND
#ifndef XNET_TIMER_H
#define XNET_TIMER_H
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

// single inheritance keeps a pointer to an XnStack member function in one word
class __single_inheritance XnStack;
struct XnTimer;

// the callback runs at DPC level after the timer has expired and can rearm it
typedef void (XnStack::*XnTimerRoutine)(XnTimer *timer);

#define TICKS_PER_SECOND 5
#define TICKS_PER_MINUTE (TICKS_PER_SECOND * 60)
#define MSEC_PER_SECOND 1000
#define MSEC_PER_TICK (MSEC_PER_SECOND / TICKS_PER_SECOND)
// start one day ahead so subtracting a timeout leaves a positive tick count
#define TICKS_START (TICKS_PER_MINUTE * 60 * 24)
#define TIMER_INFINITE 0xffffffff // no expiration scheduled

// embed the timer in its owner. use init before the first call to
// XnStack::timer_set, which schedules or cancels it
struct XnTimer {
    LIST_ENTRY link; // in XnStack's timers. Flink is null while not set
    unsigned long tick; // when it runs out, or TIMER_INFINITE
    XnTimerRoutine routine;

    // the timer must not be set
    void init(XnTimerRoutine routine_to_run)
    {
        link.Flink = 0;
        tick = TIMER_INFINITE;
        routine = routine_to_run;
    }
};

// XnStack::event_timer_set schedules an XOnline timer. on expiry the timer
// signals event and releases its reference
struct XnEventTimer : XnTimer {
    KEVENT *event; // referenced until then, or null
};

#endif
