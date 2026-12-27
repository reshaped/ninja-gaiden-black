// class drivers submit USB requests through UsbDevice::submit_request. the host
// controller carries them out and numbers each one-millisecond bus frame
#ifndef XPP_URB_H
#define XPP_URB_H
#include <xboxkrnl.h>

#include "xpp/usb.h"

struct OhcdEndpoint;
struct OhcdIsochronousRequest;
struct Urb;

// Urb.function
#define URB_FUNCTION_OPEN_ENDPOINT 0x02
#define URB_FUNCTION_GET_ENDPOINT_STATE 0x04
#define URB_FUNCTION_SET_ENDPOINT_STATE 0x05
#define URB_FUNCTION_GET_FRAME 0x07
#define URB_FUNCTION_OPEN_ISOCHRONOUS_ENDPOINT 0x09
#define URB_FUNCTION_QUEUE_ISOCHRONOUS 0x0b
#define URB_FUNCTION_START_ISOCHRONOUS 0x0c
#define URB_FUNCTION_STOP_ISOCHRONOUS 0x0d
#define URB_FUNCTION_CONTROL_TRANSFER 0x40
#define URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER 0x41
#define URB_FUNCTION_CLOSE_ENDPOINT 0x43
// by a shipped bug, an abort that returns USBD_STATUS_PENDING has the host
// controller driver follow whatever its transfer.next holds
#define URB_FUNCTION_ABORT_ENDPOINT 0x46
#define URB_FUNCTION_CLOSE_ISOCHRONOUS_ENDPOINT 0x4a
// endpoint 0's open and close, for UsbDevice::submit_request alone. a composite
// device's interfaces share the endpoint
#define URB_FUNCTION_OPEN_DEFAULT_ENDPOINT 0x82
#define URB_FUNCTION_CLOSE_DEFAULT_ENDPOINT 0xc3
// set in the functions whose request may end after its submit returns: the
// transfers, the closes and the abort
#define URB_FUNCTION_ASYNCHRONOUS 0x40

// Urb.size, the bytes a request's function uses. nothing in XPP reads it
#define URB_ENDPOINT_STATE_SIZE 0x18
#define URB_CLOSE_ENDPOINT_SIZE 0x1c
#define URB_OPEN_ENDPOINT_SIZE 0x20
#define URB_BULK_OR_INTERRUPT_TRANSFER_SIZE 0x28
#define URB_CONTROL_TRANSFER_SIZE 0x30

// the USB stack's statuses. a failure has the top bit set
#define USBD_STATUS_SUCCESS 0
// a port's reset, which found a low-speed device
#define USBD_STATUS_LOW_SPEED 0x01000000
#define USBD_STATUS_PENDING 0x40000000
// what a cancel returns when its transfer ends later
#define USBD_STATUS_CANCELING 0x40020000
#define USBD_STATUS_ERROR 0x80000000
#define USBD_STATUS_NO_MEMORY 0x80000100
#define USBD_STATUS_INVALID_PARAMETER 0x80000200
#define USBD_STATUS_NO_SUCH_PORT 0x80000300
#define USBD_STATUS_UNSUPPORTED_DEVICE 0x80000400
#define USBD_STATUS_REQUEST_TOO_LARGE 0x80000500
#define USBD_STATUS_REQUEST_FAILED 0x80000600
#define USBD_STATUS_DEVICE_GONE 0x80000700
#define USBD_STATUS_NO_BANDWIDTH 0x80000800
// a transfer the controller ends in error has its OHCI_CC_ in the low bits
#define USBD_STATUS_HALTED 0xc0000000
#define USBD_STATUS_STALL 0xc0000004
// a transfer cancelled, or ended by its endpoint's abort or close
#define USBD_STATUS_CANCELED 0xc000000f
// the isochronous requests' failures
#define USBD_STATUS_BAD_START_FRAME 0xc0000b00
#define USBD_STATUS_RING_FULL 0xc0000d00
#define USBD_STATUS_ALREADY_STARTED 0xc0000e00
#define USBD_STATUS_NOT_STARTED 0xc0000f00
#define USBD_STATUS_RING_NOT_FULL 0xc0001000

#define USBD_SUCCESS(status) ((LONG)(status) >= 0)
#define USBD_ERROR(status) ((LONG)(status) < 0)
#define USBD_STATUS_PENDING_MASK 0xc0000000
// whether a submitted request is yet to end
#define USBD_PENDING(status)                                                   \
    (((status) & USBD_STATUS_PENDING_MASK) == USBD_STATUS_PENDING)

// called once the request has ended and its status is set. it may run before
// the submit returns, and at DISPATCH_LEVEL
typedef void(__stdcall *UrbComplete)(struct Urb *urb, void *context);

// transfer.direction, in OHCI's codes
#define URB_DIRECTION_OUT 1
#define URB_DIRECTION_IN 2

// endpoint_state's bits. URB_FUNCTION_GET_ENDPOINT_STATE gives the first two,
// and URB_FUNCTION_SET_ENDPOINT_STATE takes the others. an error halts a bulk
// or interrupt endpoint, which then carries nothing until a
// URB_FUNCTION_SET_ENDPOINT_STATE without URB_ENDPOINT_HALTED
#define URB_ENDPOINT_HALTED 0x1
#define URB_ENDPOINT_BUSY 0x2 // it has transfers yet to end
#define URB_ENDPOINT_RESET_TOGGLE 0x4 // its next packet is DATA0
#define URB_ENDPOINT_SET_TOGGLE 0x8 // its next packet is DATA1

// transfer.state's bits
#define URB_CANCELLING 0x1
#define URB_QUEUED 0x2 // waiting for transfer descriptors
#define URB_PROGRAMMED 0x4 // put on the controller
#define URB_DONE 0x8 // ended after it was put on the controller

// open.toggles and close.toggles point at a device's data toggles, a bit for
// each endpoint, set for DATA1. OUT endpoint n has bit n, and IN endpoint n has
// bit n + URB_TOGGLES_IN_SHIFT
#define URB_TOGGLES_IN_SHIFT 16

// isochronous_open.flags: each request, once done, is queued again as it was
#define URB_ISOCHRONOUS_CONTINUOUS 0x1
// isochronous_start.flags: start at the next frame, whatever
// isochronous_start.frame holds
#define URB_ISOCHRONOUS_START_NEXT_FRAME 0x1

// a request, which the caller keeps, unmoved, until it has ended. its function
// says which case of the union it uses
typedef struct Urb {
    UCHAR size;
    UCHAR function;
    ULONG status; // a USBD_STATUS_, set as the request ends
    UrbComplete complete; // null for none
    void *context;
    // the endpoint, which its open sets here, but not for endpoint 0. a control
    // transfer names endpoint 0 with a handle of 0
    union {
        ULONG endpoint_handle;
        struct OhcdEndpoint *endpoint;
    };
    union {
        // the opens. UsbDevice::submit_request sets function_address, toggles
        // and low_speed. for endpoint 0 it sets every field but interval
        struct {
            UCHAR function_address; // the device's USB address
            UCHAR endpoint_address; // bEndpointAddress
            UCHAR endpoint_type; // a USB_ENDPOINT_TYPE_
            UCHAR interval; // an interrupt endpoint's, in frames, from 1
            ULONG *toggles; // where its toggle was saved, or null for DATA0
            USHORT max_packet; // wMaxPacketSize
            UCHAR low_speed; // TRUE for a low-speed device
        } open;
        // the transfers. the caller leaves descriptor_count, buffer_length,
        // state and next to the host controller driver
        struct {
            // the bytes to move, under 65536. only a control transfer may have
            // none. once the controller has the transfer, this counts the bytes
            // moved
            ULONG length;
            void *buffer;
            UCHAR direction; // a URB_DIRECTION_
            UCHAR short_ok; // TRUE where fewer bytes are no error
            // the frames the controller may take to report the end, 0 to 6, or
            // OHCI_NO_INTERRUPT
            UCHAR delay_interrupt;
            union {
                // the transfer descriptors it needs, while it waits for them
                USHORT descriptor_count;
                // the bytes asked for, once the controller has it
                USHORT buffer_length;
            };
            USHORT state; // the bits from URB_CANCELLING to URB_DONE
            struct Urb *next; // on its queue, or on the list of cancels
            union {
                UsbSetupPacket setup; // a control transfer's
                ULONG setup_words[2];
            };
        } transfer;
        ULONG endpoint_state; // URB_ENDPOINT_ bits
        ULONG frame; // URB_FUNCTION_GET_FRAME's answer, the current frame
        // the closes and the abort
        struct {
            struct Urb *next; // the next that waits for a pause
            // where a close saves the endpoint's toggle, or null.
            // UsbDevice::submit_request sets it
            ULONG *toggles;
        } close;
        // URB_FUNCTION_OPEN_ISOCHRONOUS_ENDPOINT
        struct {
            UCHAR function_address;
            UCHAR endpoint_address;
            USHORT max_packet;
            UCHAR flags; // URB_ISOCHRONOUS_CONTINUOUS or 0
        } isochronous_open;
        // URB_FUNCTION_QUEUE_ISOCHRONOUS
        struct {
            UCHAR delay_interrupt; // as transfer.delay_interrupt
            struct OhcdIsochronousRequest *request;
        } isochronous_queue;
        // URB_FUNCTION_START_ISOCHRONOUS
        struct {
            ULONG frame; // as ohcd_start_isochronous takes it
            UCHAR flags; // URB_ISOCHRONOUS_START_NEXT_FRAME or 0
        } isochronous_start;
    };
} Urb;

// the part of a Urb that a close uses, for a driver that keeps a request for
// its closes alone. it is submitted cast to Urb
typedef struct UrbCloseEndpoint {
    UCHAR size;
    UCHAR function;
    ULONG status;
    UrbComplete complete;
    void *context;
    ULONG endpoint_handle;
    struct Urb *next;
    ULONG *toggles;
} UrbCloseEndpoint;

// fill in a request. a control transfer also needs URB_BUILD_SETUP_PACKET, on
// its transfer.setup
#define URB_BUILD_TRANSFER(urb, request_size, request_function, handle, data,  \
                           data_length, data_direction, accept_short, routine, \
                           routine_context)                                    \
    do {                                                                       \
        (urb)->size = (request_size);                                          \
        (urb)->function = (request_function);                                  \
        (urb)->complete = (routine);                                           \
        (urb)->context = (routine_context);                                    \
        (urb)->endpoint_handle = (handle);                                     \
        (urb)->transfer.buffer = (data);                                       \
        (urb)->transfer.length = (data_length);                                \
        (urb)->transfer.direction = (data_direction);                          \
        (urb)->transfer.short_ok = (accept_short);                             \
        (urb)->transfer.delay_interrupt = 0;                                   \
    } while (0)

#define URB_BUILD_CONTROL_TRANSFER(urb, handle, data, data_length,             \
                                   data_direction, accept_short, routine,      \
                                   routine_context)                            \
    URB_BUILD_TRANSFER(urb, URB_CONTROL_TRANSFER_SIZE,                         \
                       URB_FUNCTION_CONTROL_TRANSFER, handle, data,            \
                       data_length, data_direction, accept_short, routine,     \
                       routine_context)

#define URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(urb, handle, data, data_length,   \
                                             data_direction, accept_short,     \
                                             routine, routine_context)         \
    URB_BUILD_TRANSFER(urb, URB_BULK_OR_INTERRUPT_TRANSFER_SIZE,               \
                       URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, handle, data,  \
                       data_length, data_direction, accept_short, routine,     \
                       routine_context)

#define URB_BUILD_SETUP_PACKET(packet, request_type, request, value, index,    \
                               data_length)                                    \
    do {                                                                       \
        (packet)->bmRequestType = (request_type);                              \
        (packet)->bRequest = (request);                                        \
        (packet)->wValue = (value);                                            \
        (packet)->wIndex = (index);                                            \
        (packet)->wLength = (data_length);                                     \
    } while (0)

// urb is a Urb or a UrbCloseEndpoint, for UsbDevice::submit_request, which sets
// its toggles
#define URB_BUILD_CLOSE_ENDPOINT(urb, handle, routine, routine_context)        \
    do {                                                                       \
        (urb)->size = URB_CLOSE_ENDPOINT_SIZE;                                 \
        (urb)->function = URB_FUNCTION_CLOSE_ENDPOINT;                         \
        (urb)->complete = (routine);                                           \
        (urb)->context = (routine_context);                                    \
        (urb)->endpoint_handle = (handle);                                     \
    } while (0)

#endif
