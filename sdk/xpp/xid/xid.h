// XInput uses this driver for supported controller types. only one handle can
// be open per controller
#ifndef XPP_XID_XID_H
#define XPP_XID_XID_H
#include <xboxkrnl.h>
#include <xinput.h>

#include "xpp/urb.h"

class UsbDevice;
struct XidHandle;
struct XidTypeDescription;

// an XID report begins with its ID and its length, a byte each. the length
// counts these two bytes
#define XID_REPORT_HEADER_SIZE 2
// the most bytes of an input report, with its header. a controller whose XID
// descriptor gives more is turned away
#define XID_INPUT_REPORT_SIZE_MAX 0x20
// a report's type, for wValue's high byte in the requests about reports
#define HID_REPORT_TYPE_INPUT 0x01
#define HID_REPORT_TYPE_OUTPUT 0x02

#pragma pack(push, 1)

// a type's input or output report
struct XidDefaultReport {
    UCHAR length; // in bytes, without the header
    // for an input report, what a handle holds until the controller sends one.
    // for an output report, nothing reads it
    void *report;
};

// a controller the driver has taken, the extension of its UsbDevice
struct XidNode {
    UsbDevice *device;
    UCHAR used : 1; // 0 while the node is free
    // the controller is gone. the node is freed once its endpoints close
    UCHAR removed : 1;
    UCHAR unk_4_2 : 1; // cleared for each controller. nothing reads it
    UCHAR ready : 1; // the controller can be opened
    UCHAR failed_reports : 4; // the reads that have failed in a row
    UCHAR interface_number;
    // the interrupt endpoints' wMaxPacketSize and bEndpointAddress. both out_
    // fields are 0 for a controller with no out endpoint
    UCHAR in_max_packet;
    UCHAR out_max_packet;
    UCHAR in_endpoint;
    UCHAR out_endpoint;
    UCHAR type_index; // index in the class driver's type table
    UCHAR subtype; // XID bSubType or 0 for HID
    UCHAR input_size; // bytes requested per input report
    UCHAR output_size; // maximum output report bytes, or 0 for none
    XidTypeDescription *type;
    XidHandle *handle; // open handle for this controller, or null
};

// open controller handle returned by XInputOpen
struct XidHandle {
    XidNode *node; // null once its endpoints have closed
    ULONG unk_4; // cleared at each report. nothing reads it
    ULONG packet_number; // reports received since open
    // interrupt endpoint handles, 0 while closed
    ULONG interrupt_in;
    ULONG interrupt_out;
    // the last input report, without its header. until one comes, it is the
    // type's input_report
    UCHAR report[XID_INPUT_REPORT_SIZE_MAX - XID_REPORT_HEADER_SIZE];
    UCHAR buffer[XID_INPUT_REPORT_SIZE_MAX]; // where each report is read to
    Urb urb; // for the opens, and then each read
    UrbCloseEndpoint close_urb;
    KEVENT *close_event; // what xid_close waits on
    UCHAR closing : 1; // xid_close has begun, and no more reports are taken
    UCHAR default_open : 1; // endpoint 0 is open
    UCHAR close_started : 1; // the endpoints are being closed
    UCHAR auto_poll : 1; // each read starts the next
    // a report has come since XInputGetState. nothing reads it
    UCHAR new_report : 1;
    XidTypeDescription *type;
    XidHandle *next_free; // next handle in the free list
};

#pragma pack(pop)

// XidTypeDescription.flags. no type in the table sets any
#define XID_TYPE_NO_CAPABILITIES 0x01 // XInputGetCapabilities fails
// a report is sent without its header, and with two bytes past its end
#define XID_TYPE_OUTPUT_NO_HEADER 0x02
// the UsbResources group that counts the type's controllers. a type with
// neither flag is in group 0
#define XID_TYPE_GROUP_1 0x04
#define XID_TYPE_GROUP_2 0x08
#define XID_TYPE_NO_STATE 0x10 // XInputGetState fails
#define XID_TYPE_NO_OUTPUT 0x20 // XInputSetState fails
#define XID_TYPE_NO_INITIAL_REPORT 0x40 // xid_open asks for no report

// the xid_type that stands for a HID device, which has no XID descriptor
#define XID_KEYBOARD 2
#define XID_MOUSE 4

// a type of controller
struct XidTypeDescription {
    UCHAR xid_type; // the XID descriptor's bType
    // the handles that may still be opened on the type. it starts at the count
    // in XInitDevices's list, or at the type's default without a list
    UCHAR available;
    UCHAR pad_2[2];
    XPP_DEVICE_TYPE *device_type;
    XidDefaultReport *input_report;
    // null for types without output reports. those types must set
    // XID_TYPE_NO_CAPABILITIES and XID_TYPE_NO_OUTPUT
    XidDefaultReport *output_report;
    // defaults when XInputOpen receives no polling parameters
    XINPUT_POLLING_PARAMETERS *default_polling;

    // start, open, close and remove may be null. all but start are called at
    // DISPATCH_LEVEL

    void(__stdcall *start)(void); // called once, as XInitDevices begins
    // called after the endpoints open. return 0 to fail the open
    int(__fastcall *open)(XidHandle *handle);
    // called when a handle starts closing, even after a failed open. removal
    // may have closed the endpoints already
    void(__fastcall *close)(XidHandle *handle);
    // called when an open controller is removed
    void(__fastcall *remove)(XidHandle *handle);
    // called with each input report, to copy it from the handle's buffer to its
    // report. the handle's urb.transfer.length holds the bytes read
    void(__fastcall *report)(XidHandle *handle);
    ULONG flags; // XID_TYPE_ bits
};

// the driver's view of an XINPUT_FEEDBACK. the fields from handle to
// report_length lie in its Header.Reserved, and report is its Rumble
struct XidFeedback {
    ULONG status;
    void *event; // an event's handle, or null
    XidHandle *handle;
    // event's object, referenced until the report ends, or null
    void *event_object;
    Urb urb;
    // the report's header, which goes out with report
    UCHAR report_id;
    UCHAR report_length;
    UCHAR report[1];
};

// the table of types lies between these two. an entry may be null
extern XidTypeDescription *xid_descriptions_begin;
extern XidTypeDescription *xid_descriptions_end;

extern XidTypeDescription xid_gamepad_description;
extern XidTypeDescription xid_remote_description;

// open the controller of this type on the given USB port. polling must be
// nonnull. this call can wait, so run it below DISPATCH_LEVEL. return 0 with
// the handle in *opened or a Win32 error with *opened set to null.
//
// the caller must ensure a handle is free. the per-type limits together allow
// more opens than the shared pool can satisfy
ULONG __fastcall xid_open(XidTypeDescription *type, ULONG port,
                          XidHandle **opened,
                          XINPUT_POLLING_PARAMETERS *polling);
// wait for all endpoints to close. call below DISPATCH_LEVEL
void __fastcall xid_close(XidHandle *handle);
// set report_id and report_length before submitting feedback. report ID 0
// limits the transfer to the controller's output_size
ULONG __fastcall xid_set_state(XidHandle *handle, XidFeedback *feedback);
// wait for the request's callback to signal event. after 50 ms, cancel the
// request on its device and wait for completion. call below DISPATCH_LEVEL
void __fastcall xid_wait_request(UsbDevice *device, Urb *urb, KEVENT *event);
// return the matching type and put its class driver index in *index. a miss
// returns null with *index set to 0
XidTypeDescription *__fastcall xid_find_type(UCHAR xid_type, UCHAR *index);

// gamepad and remote report handlers. a read shorter than the report header
// makes xid_copy_report write beyond the report buffer
void __fastcall xid_gamepad_report(XidHandle *handle);
void __fastcall xid_copy_report(XidHandle *handle);

#endif
