// memory units accept whole-page writes. for partial writes the driver reads
// the rest of the page into mu_driver.page_buffer first
#ifndef XPP_MU_MU_H
#define XPP_MU_MU_H
#include <xboxkrnl.h>

#include "xpp/mu/device.h"
#include "xpp/mu/transport.h"
#include "xpp/urb.h"
#include "xpp/usbd/device.h"

struct MuSlot;

// four ports, with a top slot and a bottom one each
#define MU_SLOTS 8
#define MU_SLOT_INDEX(port, slot) ((port) * 2 + (slot))
// the wMaxPacketSize of a unit's two bulk endpoints. any other is refused
#define MU_MAX_PACKET 0x40
#define MU_POOL_TAG '__UM'
// in bytes. a unit with larger pages opens, but its geometry and partition
// queries fail
#define MU_PAGE_SIZE_MAX 0x4000

// MuInstance.flags
#define MU_CLOSE_WAITING 0x1 // mu_close_device waits on close_event
#define MU_REMOVE_PENDING 0x2 // the unit is gone, its endpoints still open
#define MU_CLOSED 0x4 // the state is free, or its unit is gone
#define MU_NOT_CONNECTED (MU_REMOVE_PENDING | MU_CLOSED)
#define MU_TIMER_SET 0x100
#define MU_URB_PENDING 0x200
#define MU_DATA_URB_PENDING 0x400
// urb or data_urb has failed, and the other is being cancelled. the recovery
// begins once the cancelled one ends
#define MU_FAILING 0x800
// a recovery's steps, in order. each endpoint's halt is cleared, and then the
// unit's transport is reset
#define MU_CLEARING_IN_HALT 0x1000
#define MU_CLEARING_OUT_HALT 0x2000
#define MU_RESETTING 0x4000
#define MU_RECOVERY (MU_CLEARING_IN_HALT | MU_CLEARING_OUT_HALT | MU_RESETTING)
// the endpoints that are open
#define MU_DEFAULT_OPEN 0x10000
#define MU_BULK_IN_OPEN 0x20000
#define MU_BULK_OUT_OPEN 0x40000
#define MU_CLOSING 0x80000 // a close of the endpoints is under way
// the parts of a write that are not whole pages: the end of its first page, the
// start of its last, or the inside of its only one
#define MU_WRITE_HEAD 0x2000000
#define MU_WRITE_TAIL 0x4000000
#define MU_WRITE_WITHIN 0x8000000
#define MU_WRITE_PARTS (MU_WRITE_HEAD | MU_WRITE_TAIL | MU_WRITE_WITHIN)
// the stage of a write's parts, a number in the top four bits
#define MU_STAGE 0xf0000000
#define MU_STAGE_INCREMENT 0x10000000
#define MU_STAGE_QUEUED 0x10000000 // waiting for the page buffer
// a write with a head or a tail then goes through these in order. with no head
// it skips the head's two, and with no tail the tail's
#define MU_STAGE_READ_HEAD 0x20000000 // the first page up to the write
#define MU_STAGE_WRITE_HEAD 0x30000000 // the whole first page
#define MU_STAGE_READ_TAIL 0x40000000 // the last page from the write's end
#define MU_STAGE_WRITE_TAIL 0x50000000 // the whole last page
#define MU_STAGE_END 0x60000000
// a write within one page goes through these in place of the five above
#define MU_STAGE_READ_BEFORE 0x20000000 // the page up to the write
#define MU_STAGE_READ_AFTER 0x30000000 // the page from the write's end
#define MU_STAGE_WRITE_PAGE 0x40000000 // the whole page
#define MU_STAGE_WITHIN_END 0x50000000

// an open unit's state, the extension of its kernel device
struct MuInstance {
    DEVICE_OBJECT *device_object;
    ULONG number; // the digit that ends its device's name
    union {
        MuInstance *next_free; // the next free state, while this one is free
        MuSlot *slot; // the slot it is open in, until its endpoints close
    };
    ULONG flags; // the MU_ flags, and a write's MU_STAGE
    IRP *irp; // the request being served
    ULONG unk_14; // nothing reads or sets it
    // the number of bytes from the write's start to the end of its first page,
    // for MU_WRITE_HEAD and MU_WRITE_WITHIN
    ULONG head;
    union {
        ULONG tail; // the write's bytes in its last page, for MU_WRITE_TAIL
        ULONG after; // the page's bytes after the write, for MU_WRITE_WITHIN
    };
    // the bulk endpoints' handles, 0 while they are closed
    ULONG bulk_in;
    ULONG bulk_out;
    MuCommand command;
    KTIMER timer; // its routine cancels a request that takes too long
    KDPC dpc;
    UCHAR unk_b4[4]; // nothing reads or sets it
    Urb urb; // every request but the closes and data_urb's
    union {
        Urb data_urb; // a command's data moves on urb and this
        struct {
            // the part of data_urb a bulk transfer uses, clear of close_urb
            UCHAR pad_e8[URB_BULK_OR_INTERRUPT_TRANSFER_SIZE];
            UrbCloseEndpoint close_urb;
            KEVENT close_event; // what mu_close_device waits on
            UCHAR pad_13c[4];
        };
    };
    // these come from the unit's capacity, once a geometry or partition query
    // has read it. size is 0 until then
    DISK_GEOMETRY geometry;
    ULONG block_shift; // log2 of a block's bytes. commands count in blocks
    ULONG pad_15c;
    LARGE_INTEGER size; // in bytes
    ULONG page_size; // in bytes, whole sectors up to MU_PAGE_SIZE_MAX

    // begin to close the open endpoints. it may return before they close
    void close();
};

// a port's slot, and the unit in it
struct MuSlot {
    UsbDevice *device; // null while the slot is empty
    UCHAR interface_number; // where MU_REQUEST_RESET goes
    // the bulk endpoints' addresses
    UCHAR in_endpoint;
    UCHAR out_endpoint;
    UCHAR pad_7;
    // null for a closed slot. it outlives the unit until mu_close_device
    MuInstance *instance;
};

struct MuDriver {
    MuInstance *free_instances;
    // IRP.ListEntry links the writes with parts. the first has page_buffer
    LIST_ENTRY page_buffer_queue;
    // the bytes of a page a write leaves out, at most a page less a sector
    UCHAR page_buffer[MU_PAGE_SIZE_MAX - MU_SECTOR_SIZE];
    MuSlot *slots; // by MU_SLOT_INDEX
};

extern MuDriver mu_driver;

// the driver's dispatch routine. it queues irp for mu_start_io and returns
// STATUS_PENDING, or fails it with STATUS_DEVICE_NOT_CONNECTED for a unit that
// is gone
NTSTATUS __stdcall mu_dispatch(DEVICE_OBJECT *device, IRP *irp);
// the driver's start routine. it serves reads and writes of whole sectors, and
// the disk's geometry, partition and verify controls. a read or a write fails
// until a geometry or partition query has read the unit's capacity. a verify
// before then asks for the wrong blocks. by a shipped bug, a verify under 64 KB
// fails, and one of 65536 blocks or more leaves some unchecked. an
// IRP_MJ_INTERNAL_DEVICE_CONTROL never ends, and no later request starts
void __stdcall mu_start_io(DEVICE_OBJECT *device, IRP *irp);

// complete the unit's request with status, and start the next. the request's
// Information is command.transfer.length, or 0 for an error
void __stdcall mu_finish_request(MuInstance *instance, NTSTATUS status);
// give the page buffer to the first write in page_buffer_queue, if there is
// one. the write that had the buffer must be off the queue
void __stdcall mu_pass_page_buffer(void);
// mark every sector in the transfer's buffer as corrupt. once a marked sector
// is written to the unit, a read of it fails with STATUS_DATA_ERROR
void __fastcall mu_mark_corrupt(MuTransfer *transfer);

// reverse value's bytes, for a command's big-endian numbers
ULONG __stdcall mu_swap_ulong(ULONG value);
// return whether value is a power of two above 1
int __stdcall mu_is_power_of_two(ULONG value);
// return the index of value's lowest set bit, or 32 for 0
UCHAR __stdcall mu_lowest_bit_index(ULONG value);

#endif
