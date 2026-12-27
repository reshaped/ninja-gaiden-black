// per-controller driver state
#ifndef XPP_OHCD_CONTROLLER_H
#define XPP_OHCD_CONTROLLER_H
#include <xboxkrnl.h>

#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/ohcd.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/urb.h"

// HcFmInterval's FrameInterval at start, and its bounds
#define OHCD_FRAME_INTERVAL 11992
#define OHCD_FRAME_INTERVAL_MIN 11985
#define OHCD_FRAME_INTERVAL_MAX 12001
// HcFmInterval's FSLargestDataPacket. bit stuffing can add a bit to each 6
#define OHCD_LARGEST_DATA_PACKET                                               \
    ((OHCD_FRAME_INTERVAL - OHCI_MAXIMUM_OVERHEAD) * 6 / 7)

#define OHCD_SCHEDULE_NODES (2 * OHCI_INTERRUPT_LISTS)

// a node of the tree that spreads the periodic endpoints over the frames. node
// n's children are nodes 2n and 2n + 1, but node 0's only child is node 1.
// nodes 32 to 63 are the leaves. a frame serves one leaf, then each node above
// it up to node 0. each of nodes 16 to 31 is so served in one frame of 16
typedef struct OhcdScheduleNode {
    USHORT unk_0; // nothing reads or sets it
    // these count a frame's bit times
    USHORT bandwidth; // what its own endpoints take
    USHORT busiest_below; // the most that the nodes under it take in a frame
    USHORT bandwidth_above; // what the nodes above it take
    // its endpoints, newest first
    OhcdEndpoint *first;
    OhcdEndpoint *last;
} OhcdScheduleNode;

typedef struct OhcdSchedule {
    OhciHcca *hcca;
    OhcdScheduleNode nodes[OHCD_SCHEDULE_NODES];
} OhcdSchedule;

typedef struct OhcdFrameLimits {
    USHORT bandwidth; // the most bit times of a frame for periodic endpoints
    USHORT largest_data_packet; // nothing reads it
} OhcdFrameLimits;

// one controller's state, which the USB driver allocates and hands to ohcd.h's
// functions as extension
typedef struct OhcdController {
    OhciRegisters *registers;
    ULONG register_length; // in bytes. nothing reads it
    OhcdSchedule schedule;
    // the endpoints on the control and bulk lists, newest first
    OhcdEndpoint *control_endpoints;
    OhcdEndpoint *bulk_endpoints;
    OhcdFrameLimits limits;
    // the frame number ohcd_interrupt counts, with its low 15 bits clear
    ULONG frame_high;
    // the requests that wait for transfer descriptors, oldest first
    Urb *control_head;
    Urb *control_tail;
    Urb *bulk_head;
    Urb *bulk_tail;
    // the requests that wait for their endpoint to pause
    Urb *cancelling; // transfers, linked by transfer.next
    Urb *aborting; // linked by close.next, as closing is
    Urb *closing;
    // the OHCI_INTERRUPT_ bits left to ohcd_dpc, nonzero from the interrupt
    // until ohcd_dpc begins
    ULONG interrupts;
    ULONG unk_43c; // nothing reads or sets it
    KDPC dpc;
    ULONG number; // number passed to ohcd_start_controller minus 1
    UCHAR port_count;
    // the ports whose device the USB driver knows of, from bit 0 for port 1
    UCHAR ports_connected;
    UCHAR unk_462[14]; // nothing reads or sets it
    // the root port's reset under way, or null
    OhcdResetComplete reset_complete;
    void *reset_context;
    KTIMER reset_timer; // its routine fails a reset that takes too long
    KDPC reset_dpc;
    UCHAR unk_4bc[4]; // nothing reads or sets it
    HAL_SHUTDOWN_REGISTRATION shutdown;
    // the frames' lead over the audio processor's sample clock, which
    // ohcd_sync_frames keeps steady
    LONG sync_offset; // the lead at the start, in samples, or 0 before it
    LONG sync_drift; // the lead's change since the start, in frames
    // the frame when sync_drift last changed or moved the frame interval
    ULONG sync_frame;
    UCHAR pad_4dc[4];
} OhcdController;

#ifdef __cplusplus
extern "C" {
#endif

// have the controller skip the endpoint, for a request that the caller puts on
// cancelling, aborting or closing. ohcd_dpc finishes the request at pause_frame
// or soon after. the endpoint is served again once no request waits on it. call
// it at DISPATCH_LEVEL
void __fastcall ohcd_pause_endpoint(OhcdController *controller,
                                    OhcdEndpoint *endpoint);
// read and clear the root hub's changes. a reset that has ended runs
// reset_complete, and the USB driver is told of each device connected or
// removed
void __fastcall ohcd_root_hub_interrupt(OhcdController *controller);

#ifdef __cplusplus
}
#endif

#endif
