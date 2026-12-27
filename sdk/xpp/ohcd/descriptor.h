// endpoint and transfer descriptors shared by the driver and controller, and
// their pools. each descriptor starts with controller words, which link by
// physical address, followed by driver words
#ifndef XPP_OHCD_DESCRIPTOR_H
#define XPP_OHCD_DESCRIPTOR_H
#include <xboxkrnl.h>

#include "xpp/ohcd/ohci.h"

struct OhcdIsochronousDescriptor;
struct Urb;

// opening an isochronous endpoint copies URB_ISOCHRONOUS_CONTINUOUS into
// OhcdEndpoint.flags
#define OHCD_ENDPOINT_CONTINUOUS 0x01
#define OHCD_ENDPOINT_STARTED 0x02 // set by ohcd_start_isochronous
#define OHCD_ENDPOINT_STOPPING 0x04 // set by ohcd_stop_isochronous
#define OHCD_ENDPOINT_CLOSING 0x10 // set by ohcd_close_endpoint alone
#define OHCD_ENDPOINT_PAUSING 0x20 // skipped while requests wait on it
// the pause began while ohcd_dpc was queued. the first ohcd_dpc from
// pause_frame on only clears this, and a later one finishes the pause
#define OHCD_ENDPOINT_PAUSE_LATE 0x40

// the most transfer descriptors that an interrupt endpoint's requests may have
// on the controller
#define OHCD_INTERRUPT_DESCRIPTORS_MAX 3

// an endpoint descriptor, 16-byte aligned. its first four words are OHCI's
typedef struct OhcdEndpoint {
    union {
        ULONG value;
        struct {
            ULONG function_address : 7;
            ULONG endpoint_number : 4;
            // an OHCI_DIRECTION_, but not OHCI_DIRECTION_SETUP
            ULONG direction : 2;
            ULONG low_speed : 1;
            ULONG skip : 1; // the controller passes the endpoint by
            ULONG isochronous : 1; // its descriptors are isochronous ones
            ULONG max_packet : 11; // the largest packet, in bytes
            ULONG reserved : 5;
        } bits;
    } control;
    // the descriptor to stop before, or 0 for none. it holds no request, except
    // in a full isochronous ring, where it holds the newest
    ULONG tail;
    ULONG head; // the next descriptor to carry out, and the OHCI_HEAD_ bits
    ULONG next; // the next endpoint to serve, or 0
    UCHAR flags; // OHCD_ENDPOINT_ bits
    UCHAR type; // a USB_ENDPOINT_TYPE_
    UCHAR node; // a periodic endpoint's node in the schedule
    UCHAR interval; // an interrupt endpoint's, in frames
    ULONG physical; // its own address
    struct OhcdEndpoint *next_endpoint; // on its list, its node or the pool
    ULONG pause_frame; // once skipped, the first frame that can't serve it
    UCHAR pauses; // the pauses asked for and not yet finished
    UCHAR pad_21;
    USHORT bandwidth; // the bit times its packet takes of a frame
    union {
        // a control, bulk or interrupt endpoint's requests
        struct {
            // the transfer descriptors that an interrupt endpoint's requests
            // have on the controller
            USHORT interrupt_descriptors;
            UCHAR queued; // requests waiting for descriptors
            UCHAR programmed; // requests on the controller
            // an interrupt endpoint's waiting requests, oldest first. a control
            // or bulk endpoint's wait in OhcdController
            struct Urb *pending;
            struct Urb *pending_tail;
        } transfer;
        // an isochronous endpoint's ring
        struct {
            UCHAR count; // its descriptors
            UCHAR programmed; // those with a request, the ones before next
            UCHAR next; // the index of the descriptor to queue next
            UCHAR pad_27;
            ULONG frame; // once started, the first frame no descriptor has
            struct OhcdIsochronousDescriptor *descriptors;
        } isochronous;
    } queue;
} OhcdEndpoint;

// OhcdTransferDescriptor.kind
#define OHCD_TRANSFER_DATA 0
#define OHCD_TRANSFER_SETUP 1
#define OHCD_TRANSFER_STATUS 2
#define OHCD_TRANSFER_TAIL 3 // the endpoint's tail, which carries nothing
// OhcdTransferDescriptor.flags
#define OHCD_TRANSFER_LAST 0x2 // it is its request's last

// OhcdTransferDescriptor.owner, when it is not a controller's number
#define OHCD_OWNER_FREE 0xff
// setup packet descriptors use OHCD_OWNER_SETUP minus the controller number as
// the owner
#define OHCD_OWNER_SETUP 0xfe

// a transfer descriptor, for one packet of a request. its first four words are
// the controller's
typedef struct OhcdTransferDescriptor {
    union {
        ULONG value;
        struct {
            ULONG reserved : 16;
            // the driver's bit, 0 here and 1 in an OhcdIsochronousDescriptor,
            // which tells them apart once they are done
            ULONG isochronous : 1;
            ULONG reserved2 : 1;
            ULONG buffer_rounding : 1; // a short packet is no error
            ULONG direction : 2; // an OHCI_DIRECTION_
            ULONG delay_interrupt : 3; // frames, or OHCI_NO_INTERRUPT
            // an OHCI_TOGGLE_, or 0 or 1 for the endpoint's own
            ULONG data_toggle : 2;
            ULONG error_count : 2;
            ULONG condition_code : 4; // an OHCI_CC_
        } bits;
    } control;
    // the next byte to move, or 0 once all have moved. a setup stage's buffer
    // is the setup packet, in the first eight bytes of a second descriptor
    ULONG buffer;
    ULONG next;
    ULONG buffer_end; // the buffer's last byte
    ULONG physical; // its own address
    union {
        struct OhcdTransferDescriptor *next_free;
        struct OhcdEndpoint *endpoint;
    };
    struct Urb *urb;
    UCHAR flags; // OHCD_TRANSFER_LAST or 0
    UCHAR length; // the data it was given to move, in bytes
    UCHAR kind; // an OHCD_TRANSFER_
    UCHAR owner; // a controller's number or an OHCD_OWNER_. nothing reads it
} OhcdTransferDescriptor;

// how an isochronous request ended, as the controller left its descriptor
typedef struct OhcdIsochronousStatus {
    ULONG condition_code; // an OHCI_CC_
    ULONG frames;
    USHORT offsets[OHCI_ISOCHRONOUS_FRAMES]; // a status word for each frame
} OhcdIsochronousStatus;

// called as an isochronous request ends. status lasts only the call
typedef void(__stdcall *OhcdIsochronousComplete)(OhcdIsochronousStatus *status,
                                                 void *context);

// an isochronous transfer descriptor, for one request. its first eight words
// are the controller's
typedef struct OhcdIsochronousDescriptor {
    union {
        ULONG value;
        struct {
            ULONG starting_frame : 16;
            ULONG isochronous : 1; // 1, as OhcdTransferDescriptor says
            ULONG reserved : 4;
            ULONG delay_interrupt : 3; // frames, or OHCI_NO_INTERRUPT
            ULONG frame_count : 3; // its frames, less 1
            ULONG reserved2 : 1;
            ULONG condition_code : 4; // an OHCI_CC_
        } bits;
    } control;
    ULONG buffer; // the buffer's first byte
    ULONG next; // or 0
    ULONG buffer_end; // the buffer's last byte
    // where each frame's data begins, with OHCI_OFFSET_NOT_ACCESSED set, until
    // the controller writes the frame's status there
    USHORT offsets[OHCI_ISOCHRONOUS_FRAMES];
    struct OhcdEndpoint *endpoint;
    OhcdIsochronousComplete complete;
    void *context;
    UCHAR index; // descriptor index in the ring, never read
    UCHAR previous; // preceding descriptor index
    UCHAR unk_2e[2]; // nothing reads or sets it
    // offsets as they were queued, which a continuous endpoint queues again
    USHORT saved_offsets[OHCI_ISOCHRONOUS_FRAMES];
} OhcdIsochronousDescriptor;

// a free isochronous endpoint, with its ring before it
typedef struct OhcdIsochronousBuffer {
    struct OhcdIsochronousBuffer *next_free;
} OhcdIsochronousBuffer;

// the pools, which lie in one block of contiguous memory
typedef struct OhcdPools {
    ULONG virtual_offset; // pool virtual address minus physical address
    OhciHcca *hcca[1]; // indexed by controller number
    OhcdEndpoint *free_endpoints;
    OhcdTransferDescriptor *free_transfers;
    // the pool's first and last transfer descriptors. nothing reads them
    OhcdTransferDescriptor *first_transfer;
    OhcdTransferDescriptor *last_transfer;
    ULONG unk_18; // set to 0. nothing reads it
    ULONG unk_1c; // set to 1000. nothing reads it
    // the transfer descriptors that each list's requests may hold at once, and
    // how many of those are free
    USHORT control_descriptors;
    USHORT control_descriptors_free;
    USHORT bulk_descriptors;
    USHORT bulk_descriptors_free;
    OhcdIsochronousBuffer *free_isochronous;
    ULONG isochronous_descriptors; // in each isochronous endpoint's ring
} OhcdPools;

#ifdef __cplusplus
extern "C" {
#endif

extern OhcdPools ohcd_pools;

// take a transfer descriptor from the pool, which must not be empty. its
// physical, owner and isochronous bit are set, and its next leads nowhere. the
// rest is left from its last use
OhcdTransferDescriptor *__stdcall ohcd_allocate_transfer(UCHAR owner);
void __stdcall ohcd_free_transfer(OhcdTransferDescriptor *descriptor);
// reserve count transfer descriptors for a request of the control or bulk list.
// it returns 0, and reserves none, when fewer are left
int __stdcall ohcd_reserve_control_descriptors(USHORT count);
int __stdcall ohcd_reserve_bulk_descriptors(USHORT count);

#ifdef __cplusplus
}
#endif

// the driver's address, as a ULONG, for a physical address in the pools, and
// the physical address for the driver's
#define OHCD_VIRTUAL(physical) ((physical) + ohcd_pools.virtual_offset)
#define OHCD_PHYSICAL(address) ((ULONG)(address) - ohcd_pools.virtual_offset)

#endif
