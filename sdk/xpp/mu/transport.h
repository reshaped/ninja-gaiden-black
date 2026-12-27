// USB mass storage bulk-only transport sends a command block wrapper, transfers
// the data and receives a command status wrapper
#ifndef XPP_MU_TRANSPORT_H
#define XPP_MU_TRANSPORT_H
#include <xboxkrnl.h>

struct MuInstance;

// the SCSI commands a unit is sent
#define SCSIOP_READ_CAPACITY 0x25
#define SCSIOP_READ 0x28
#define SCSIOP_WRITE 0x2a
#define SCSIOP_VERIFY 0x2f

#define MU_CBW_SIGNATURE 0x43425355
#define MU_CSW_SIGNATURE 0x53425355

// bmCBWFlags, for data in
#define MU_CBW_DATA_IN 0x80

// bCSWStatus
#define MU_CSW_PASSED 0
#define MU_CSW_FAILED 1
#define MU_CSW_PHASE_ERROR 2

// the class request, to the unit's interface, that resets its transport
#define MU_REQUEST_RESET 0xff

// the most of a command's data that one request moves, in bytes
#define MU_DATA_CHUNK 0x400

#pragma pack(push, 1)

// a ten-byte SCSI command, big-endian, in the wrapper's 16 bytes
typedef struct MuScsiCommand {
    UCHAR operation_code; // a SCSIOP_
    UCHAR flags;
    ULONG logical_block; // the first block
    UCHAR group;
    USHORT transfer_blocks;
    UCHAR control;
    UCHAR pad_a[6];
} MuScsiCommand;

typedef struct MuCommandBlockWrapper {
    ULONG dCBWSignature; // MU_CBW_SIGNATURE
    ULONG dCBWTag; // the unit returns it in dCSWTag
    ULONG dCBWDataTransferLength;
    UCHAR bmCBWFlags; // MU_CBW_DATA_IN, or 0 for data out or none
    UCHAR bCBWLUN;
    UCHAR bCBWCBLength;
    MuScsiCommand CBWCB;
} MuCommandBlockWrapper;

typedef struct MuCommandStatusWrapper {
    ULONG dCSWSignature; // MU_CSW_SIGNATURE
    ULONG dCSWTag;
    ULONG dCSWDataResidue;
    UCHAR bCSWStatus; // MU_CSW_PASSED, _FAILED or _PHASE_ERROR
} MuCommandStatusWrapper;

#pragma pack(pop)

// a command's data
typedef struct MuTransfer {
    UCHAR *buffer; // null for a command with none
    ULONG length;
} MuTransfer;

// called once a command has ended, with its status
typedef void(__stdcall *MuCommandComplete)(struct MuInstance *instance,
                                           NTSTATUS status);

// MuCommand.direction
#define MU_DATA_NONE 0
#define MU_DATA_IN 1
#define MU_DATA_OUT 2
#define MU_DATA_SPLIT 4 // with MU_DATA_OUT, for data from two buffers

// a command. the sender sets the fields up to direction, and wrapper.CBWCB
typedef struct MuCommand {
    MuTransfer transfer;
    MuCommandComplete complete;
    USHORT timeout; // the wait for its status, in tens of milliseconds
    // the times left to send it again after a failure. a failure with none left
    // wraps it to 255
    UCHAR retries;
    UCHAR direction;
    // the sender sets these too for MU_DATA_SPLIT. transfer.buffer then holds
    // only the data's bytes from split_start up to split_end.
    // mu_driver.page_buffer holds the rest, packed together, and
    // transfer.length counts them all. both offsets must be multiples of
    // MU_DATA_CHUNK
    ULONG split_start;
    ULONG split_end;
    MuCommandBlockWrapper wrapper;
    MuCommandStatusWrapper status;
    union {
        ULONG submitted; // the data's bytes that requests have been given
        NTSTATUS failure; // while it recovers, why the command failed
    };
} MuCommand;

// send the unit's command, whose complete runs at DISPATCH_LEVEL. for a unit
// that is gone, it runs at once, with STATUS_DEVICE_NOT_CONNECTED
void __fastcall mu_start_command(struct MuInstance *instance);
// the routine of a unit's timer, whose context is its MuInstance. it cancels
// the unit's pending requests, which end as failed
void __stdcall mu_timer_dpc(KDPC *dpc, void *context, void *argument_1,
                            void *argument_2);

#endif
