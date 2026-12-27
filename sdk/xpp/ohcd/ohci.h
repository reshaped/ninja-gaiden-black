// OHCI registers and descriptors. each USB frame lasts one millisecond. a bit
// time is the duration of one bit at full speed
#ifndef XPP_OHCD_OHCI_H
#define XPP_OHCD_OHCI_H
#include <xboxkrnl.h>

#define OHCD_ROOT_PORTS 4 // taken as given, not read from the root hub
#define OHCI_INTERRUPT_LISTS 32 // one for each frame number modulo 32
#define OHCI_ISOCHRONOUS_FRAMES 8 // the most in one descriptor

typedef struct OhciRegisters {
    volatile ULONG HcRevision;
    volatile ULONG HcControl; // OHCI_CONTROL_ bits
    // OHCI_COMMAND_ bits. a 0 written leaves its bit as it was
    volatile ULONG HcCommandStatus;
    // OHCI_INTERRUPT_ bits. writing 1 acknowledges, enables or disables one
    volatile ULONG HcInterruptStatus;
    volatile ULONG HcInterruptEnable;
    volatile ULONG HcInterruptDisable;
    volatile ULONG HcHCCA; // an OhciHcca's physical address
    volatile ULONG HcPeriodCurrentED;
    volatile ULONG HcControlHeadED;
    volatile ULONG HcControlCurrentED;
    volatile ULONG HcBulkHeadED;
    volatile ULONG HcBulkCurrentED;
    volatile ULONG HcDoneHead;
    volatile ULONG HcFmInterval; // an OhciFrameInterval
    volatile ULONG HcFmRemaining;
    volatile ULONG HcFmNumber;
    volatile ULONG HcPeriodicStart;
    volatile ULONG HcLSThreshold;
    volatile ULONG HcRhDescriptorA; // OHCI_ROOT_HUB_ bits
    volatile ULONG HcRhDescriptorB;
    volatile ULONG HcRhStatus;
    volatile ULONG HcRhPortStatus[OHCD_ROOT_PORTS]; // OhciRootHubStatus
} OhciRegisters;

// HcControl. the ratio of 3 serves three control endpoints to a bulk one
#define OHCI_CONTROL_BULK_RATIO_3 0x002
#define OHCI_CONTROL_PERIODIC_ENABLE 0x004
#define OHCI_CONTROL_ISOCHRONOUS_ENABLE 0x008
#define OHCI_CONTROL_CONTROL_ENABLE 0x010
#define OHCI_CONTROL_BULK_ENABLE 0x020
#define OHCI_CONTROL_STATE(state) ((state) << 6) // an OHCI_STATE_
// the firmware owns the controller, and gets its interrupts
#define OHCI_CONTROL_INTERRUPT_ROUTING 0x100

#define OHCI_STATE_RESET 0
#define OHCI_STATE_RESUME 1
#define OHCI_STATE_OPERATIONAL 2

// HcCommandStatus
#define OHCI_COMMAND_RESET 0x1
#define OHCI_COMMAND_CONTROL_LIST_FILLED 0x2
#define OHCI_COMMAND_BULK_LIST_FILLED 0x4
#define OHCI_COMMAND_OWNERSHIP_CHANGE_REQUEST 0x8 // asked of the firmware

// HcInterruptStatus, HcInterruptEnable and HcInterruptDisable
#define OHCI_INTERRUPT_SCHEDULING_OVERRUN 0x1
#define OHCI_INTERRUPT_WRITEBACK_DONE_HEAD 0x2
#define OHCI_INTERRUPT_START_OF_FRAME 0x4
#define OHCI_INTERRUPT_UNRECOVERABLE_ERROR 0x10
#define OHCI_INTERRUPT_FRAME_NUMBER_OVERFLOW 0x20 // bit 15 has changed
#define OHCI_INTERRUPT_ROOT_HUB_STATUS_CHANGE 0x40
#define OHCI_INTERRUPT_MASTER_ENABLE 0x80000000

// HcRhDescriptorA
#define OHCI_ROOT_HUB_NO_POWER_SWITCHING 0x0200
#define OHCI_ROOT_HUB_NO_OVER_CURRENT_PROTECTION 0x1000

// HcRhStatus
#define OHCI_ROOT_HUB_CLEAR_REMOTE_WAKEUP_ENABLE 0x80000000

// a port's state
#define OHCI_PORT_CONNECTED 0x0001 // a 1 written disables the port
#define OHCI_PORT_RESET 0x0010 // a 1 written resets it
#define OHCI_PORT_LOW_SPEED 0x0200
// a port's changes. a 1 written clears one
#define OHCI_PORT_CHANGED_CONNECTION 0x0001
#define OHCI_PORT_CHANGED_RESET 0x0010

// HcRhStatus or one of HcRhPortStatus
typedef union OhciRootHubStatus {
    ULONG value;
    struct {
        USHORT state;
        USHORT changes;
    };
} OhciRootHubStatus;

// HcFmInterval
typedef union OhciFrameInterval {
    ULONG value;
    struct {
        ULONG FrameInterval : 14; // a frame's bit times, less 1
        ULONG Reserved : 2;
        ULONG FSLargestDataPacket : 15; // maximum packet size in bits
        ULONG FrameIntervalToggle : 1; // flipped for each new FrameInterval
    } bits;
} OhciFrameInterval;

#define OHCI_MAXIMUM_OVERHEAD 210 // a transaction's, in bit times

// the communication area, which the controller and the driver share
typedef struct OhciHcca {
    // the physical address of the first periodic endpoint to serve, by the
    // frame number modulo 32
    ULONG InterruptTable[OHCI_INTERRUPT_LISTS];
    USHORT FrameNumber; // its low 16 bits
    USHORT Pad1;
    // the physical address of the descriptor done last, which leads to the one
    // done before it
    ULONG DoneHead;
} OhciHcca;

// the low bits of an endpoint's head, and the mask of the address above them
#define OHCI_HEAD_HALTED 0x1 // set by the controller on an error
#define OHCI_HEAD_TOGGLE_CARRY 0x2 // the endpoint's data toggle
#define OHCI_ADDRESS_MASK 0xfffffff0

// a transfer descriptor's direction
#define OHCI_DIRECTION_SETUP 0
#define OHCI_DIRECTION_OUT 1
#define OHCI_DIRECTION_IN 2
// an endpoint's direction, when each of its descriptors gives its own
#define OHCI_DIRECTION_FROM_DESCRIPTOR 0

// a transfer descriptor's data toggle, in place of its endpoint's
#define OHCI_TOGGLE_DATA0 2
#define OHCI_TOGGLE_DATA1 3

#define OHCI_NO_INTERRUPT 7 // a descriptor's delay_interrupt, for never

// a descriptor's condition code
#define OHCI_CC_NO_ERROR 0x0
#define OHCI_CC_DATA_UNDERRUN 0x9
#define OHCI_CC_NOT_ACCESSED 0xe // the driver's, for a new descriptor
// the driver's, for one it cancels. in OHCI this too means not accessed
#define OHCI_CC_CANCELED 0xf

// set in an isochronous frame's offset until the frame is carried out. the low
// 13 bits are its first byte, from the start of the buffer's first page
#define OHCI_OFFSET_NOT_ACCESSED 0xe000

#endif
