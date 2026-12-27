// the debug monitor reports title events to a debugger. KPRCB.DebugMonitorData
// points to the monitor and is null without a debugger
#ifndef XAPI_DEBUG_H
#define XAPI_DEBUG_H

struct DebugMonitorErrorInfo;
struct DebugMonitorInfo;

// events for DebugMonitor.notify. data is null unless specified
#define DEBUG_MONITOR_REBOOT 2
#define DEBUG_MONITOR_HEAP_ALLOCATE 10 // data is a DebugMonitorHeapEvent
#define DEBUG_MONITOR_HEAP_FREE 11 // data is a DebugMonitorHeapEvent
// a nonzero result keeps the title's top-level filter from being called
#define DEBUG_MONITOR_UNHANDLED_EXCEPTION 12

typedef struct DebugMonitor {
    unsigned char unk_0[20];
    long(__stdcall *notify)(unsigned long event, void *data);
    unsigned char unk_18[8];
    // the title fills in each requested record. a null pointer skips that
    // record
    struct DebugMonitorInfo *device_info; // describes Direct3D's device
    // tells where a thread's storage holds XapiLastError
    struct DebugMonitorErrorInfo *error_info;
} DebugMonitor;

// a block the heap allocated or freed
typedef struct DebugMonitorHeapEvent {
    void *address;
    unsigned long size; // bytes, or 0 for a free
    unsigned long unk_8; // always 0
} DebugMonitorHeapEvent;

#endif
