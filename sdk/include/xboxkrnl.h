// Xbox kernel entry points. xboxkrnl/ contains the subsystem headers. calls
// without __declspec(dllimport) go through a thunk before reaching the import
// table
#ifndef XBOXKRNL_H
#define XBOXKRNL_H
#include <winnt.h>

#include "xboxkrnl/io.h"
#include "xboxkrnl/types.h"

typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned long ULONG;
typedef short CSHORT;
typedef unsigned char BOOLEAN; // 0 is false
typedef unsigned char KIRQL;

#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2

#define InitializeListHead(ListHead)                                           \
    ((ListHead)->Flink = (ListHead)->Blink = (ListHead))
#define IsListEmpty(ListHead) ((ListHead)->Flink == (ListHead))
#define InsertHeadList(ListHead, Entry)                                        \
    {                                                                          \
        LIST_ENTRY *_EX_Flink;                                                 \
        LIST_ENTRY *_EX_ListHead;                                              \
        _EX_ListHead = (ListHead);                                             \
        _EX_Flink = _EX_ListHead->Flink;                                       \
        (Entry)->Flink = _EX_Flink;                                            \
        (Entry)->Blink = _EX_ListHead;                                         \
        _EX_Flink->Blink = (Entry);                                            \
        _EX_ListHead->Flink = (Entry);                                         \
    }
#define InsertTailList(ListHead, Entry)                                        \
    {                                                                          \
        LIST_ENTRY *_EX_Blink;                                                 \
        LIST_ENTRY *_EX_ListHead;                                              \
        _EX_ListHead = (ListHead);                                             \
        _EX_Blink = _EX_ListHead->Blink;                                       \
        (Entry)->Flink = _EX_ListHead;                                         \
        (Entry)->Blink = _EX_Blink;                                            \
        _EX_Blink->Flink = (Entry);                                            \
        _EX_ListHead->Blink = (Entry);                                         \
    }
#define RemoveEntryList(Entry)                                                 \
    {                                                                          \
        LIST_ENTRY *_EX_Blink;                                                 \
        LIST_ENTRY *_EX_Flink;                                                 \
        _EX_Flink = (Entry)->Flink;                                            \
        _EX_Blink = (Entry)->Blink;                                            \
        _EX_Blink->Flink = _EX_Flink;                                          \
        _EX_Flink->Blink = _EX_Blink;                                          \
    }

// what every object that a thread can wait on starts with
typedef struct DISPATCHER_HEADER {
    unsigned char Type;
    unsigned char Absolute;
    unsigned char Size; // in 4-byte words
    unsigned char Inserted;
    long SignalState; // not 0 while it is signalled
    LIST_ENTRY WaitListHead;
} DISPATCHER_HEADER;

typedef struct KEVENT {
    DISPATCHER_HEADER Header;
} KEVENT, *PKEVENT;

// a notification event stays signalled until it is reset. a synchronization one
// wakes one waiter, and resets
typedef enum EVENT_TYPE { NotificationEvent, SynchronizationEvent } EVENT_TYPE;

// make an event, signalled unless state is 0
#define KeInitializeEvent(event, type, state)                                  \
    ((event)->Header.Type = (unsigned char)(type),                             \
     (event)->Header.Size = sizeof(KEVENT) / sizeof(long),                     \
     (event)->Header.SignalState = (state),                                    \
     (event)->Header.WaitListHead.Flink = (event)->Header.WaitListHead.Blink = \
         &(event)->Header.WaitListHead)

typedef enum KWAIT_REASON { Executive = 0, UserRequest = 6 } KWAIT_REASON;
typedef enum WAIT_TYPE { WaitAll, WaitAny } WAIT_TYPE;
typedef char KPROCESSOR_MODE;
#define KernelMode 0
#define UserMode 1

// for a call's increment of priority
#define IO_NO_INCREMENT 0
#define EVENT_INCREMENT 1

typedef struct KWAIT_BLOCK {
    unsigned char unk_0[24];
} KWAIT_BLOCK;

typedef struct KDPC KDPC;
// argument_1 and argument_2 are KeInsertQueueDpc's
typedef void(__stdcall *PKDEFERRED_ROUTINE)(KDPC *dpc, void *context,
                                            void *argument_1, void *argument_2);

#define DpcObject 0x13

// a call that the kernel makes at DISPATCH_LEVEL, once it is queued
struct KDPC {
    short Type;
    unsigned char Inserted; // not 0 while it is queued
    unsigned char Padding;
    LIST_ENTRY DpcListEntry;
    PKDEFERRED_ROUTINE DeferredRoutine;
    void *DeferredContext;
    void *SystemArgument1;
    void *SystemArgument2;
};

typedef enum TIMER_TYPE { NotificationTimer } TIMER_TYPE;

// signalled when it is due, and then Dpc is queued
typedef struct KTIMER {
    DISPATCHER_HEADER Header;
    __int64 DueTime; // in 100 ns units
    LIST_ENTRY TimerListEntry;
    KDPC *Dpc;
    long Period; // in milliseconds, or 0 to go off once
} KTIMER;

typedef struct KINTERRUPT KINTERRUPT;
// returns TRUE for an interrupt that it served
typedef BOOLEAN(__stdcall *PKSERVICE_ROUTINE)(KINTERRUPT *interrupt,
                                              void *context);
// called with the interrupt held off
typedef BOOLEAN(__stdcall *PKSYNCHRONIZE_ROUTINE)(void *context);

typedef enum KINTERRUPT_MODE { LevelSensitive, Latched } KINTERRUPT_MODE;

#define DISPATCH_LENGTH 22

struct KINTERRUPT {
    PKSERVICE_ROUTINE ServiceRoutine;
    void *ServiceContext;
    unsigned long BusInterruptLevel;
    unsigned long Irql;
    unsigned char Connected;
    unsigned char ShareVector;
    unsigned char Mode; // a KINTERRUPT_MODE
    unsigned char pad_13;
    unsigned long ServiceCount;
    unsigned long DispatchCode[DISPATCH_LENGTH];
};

typedef struct HAL_SHUTDOWN_REGISTRATION HAL_SHUTDOWN_REGISTRATION;
typedef void(__stdcall *PHAL_SHUTDOWN_NOTIFICATION)(
    HAL_SHUTDOWN_REGISTRATION *registration);

// a routine that the kernel calls as it shuts down, in Priority's order. the
// record is the caller's, and must last while it is registered
struct HAL_SHUTDOWN_REGISTRATION {
    PHAL_SHUTDOWN_NOTIFICATION NotificationRoutine;
    long Priority;
    LIST_ENTRY ListEntry;
};

// the caller sets Length to the record's size, for MmQueryStatistics
typedef struct MM_STATISTICS {
    unsigned long Length;
    unsigned long TotalPhysicalPages;
    unsigned long AvailablePages;
    unsigned long VirtualMemoryBytesCommitted;
    unsigned long VirtualMemoryBytesReserved;
    unsigned long CachePagesCommitted;
    unsigned long PoolPagesCommitted;
    unsigned long StackPagesCommitted;
    unsigned long ImagePagesCommitted;
} MM_STATISTICS;

typedef struct DEVICE_OBJECT DEVICE_OBJECT;
typedef struct IRP IRP;

// an IRP's MajorFunction
#define IRP_MJ_READ 2
#define IRP_MJ_WRITE 3
#define IRP_MJ_DEVICE_CONTROL 0xa
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0xb
#define IRP_MJ_MAXIMUM_FUNCTION 0xd

typedef struct DRIVER_OBJECT {
    void(__stdcall *DriverStartIo)(DEVICE_OBJECT *device, IRP *irp);
    void(__stdcall *DriverDeleteDevice)(DEVICE_OBJECT *device);
    NTSTATUS(__stdcall *DriverDismountVolume)(DEVICE_OBJECT *device);
    NTSTATUS(__stdcall *MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1])(
        DEVICE_OBJECT *device, IRP *irp);
} DRIVER_OBJECT;

struct DEVICE_OBJECT {
    unsigned char unk_0[20];
    unsigned long Flags; // DO_ bits
    // points to the bytes that IoCreateDevice was asked for
    void *DeviceExtension;
    unsigned char unk_1c[2];
    unsigned char StackSize;
    unsigned char DeletePending;
};

// for DEVICE_OBJECT.Flags
#define DO_DIRECT_IO 0x4
#define DO_DEVICE_INITIALIZING 0x10

// what an IRP asks of a driver. Read is for reads and writes, and
// DeviceIoControl for the two device controls. the kernel packs the record to
// 4 bytes
#pragma pack(push, 4)
typedef struct IO_STACK_LOCATION {
    unsigned char MajorFunction;
    unsigned char MinorFunction;
    unsigned char Flags;
    unsigned char Control;
    union {
        struct {
            unsigned long Length;
            union {
                unsigned long BufferOffset;
                unsigned char *CacheBuffer;
            };
            LARGE_INTEGER ByteOffset;
        } Read;
        struct {
            unsigned long OutputBufferLength;
            void *InputBuffer;
            unsigned long InputBufferLength;
            unsigned long IoControlCode;
        } DeviceIoControl;
    } Parameters;
    DEVICE_OBJECT *DeviceObject;
} IO_STACK_LOCATION;
#pragma pack(pop)

// for Control: the driver has queued the request and answered STATUS_PENDING
#define SL_PENDING_RETURNED 0x1
// for Flags: the bytes are at CacheBuffer, not BufferOffset into UserBuffer
#define SL_FSCACHE_REQUEST 0x80

// a request to a driver
struct IRP {
    short Type;
    unsigned short Size;
    unsigned long Flags;
    LIST_ENTRY ThreadListEntry;
    IO_STATUS_BLOCK IoStatus; // the outcome, for the caller
    unsigned char unk_18[24];
    void *UserBuffer;
    unsigned char unk_34[32];
    LIST_ENTRY ListEntry; // links it in the driver's queue
    IO_STACK_LOCATION *CurrentStackLocation;
};

#define IOCTL_DISK_GET_DRIVE_GEOMETRY 0x70000
#define IOCTL_DISK_VERIFY 0x70014
#define IOCTL_DISK_GET_PARTITION_INFO 0x74004

typedef enum MEDIA_TYPE { FixedMedia = 12 } MEDIA_TYPE;

typedef struct DISK_GEOMETRY {
    LARGE_INTEGER Cylinders;
    unsigned long MediaType; // a MEDIA_TYPE
    unsigned long TracksPerCylinder;
    unsigned long SectorsPerTrack;
    unsigned long BytesPerSector;
} DISK_GEOMETRY;

// StartingOffset and PartitionLength are in bytes
typedef struct PARTITION_INFORMATION {
    LARGE_INTEGER StartingOffset;
    LARGE_INTEGER PartitionLength;
    unsigned long HiddenSectors;
    unsigned long PartitionNumber;
    unsigned char PartitionType;
    unsigned char BootIndicator;
    unsigned char RecognizedPartition;
    unsigned char RewritePartition;
} PARTITION_INFORMATION;

typedef struct VERIFY_INFORMATION {
    LARGE_INTEGER StartingOffset;
    unsigned long Length;
} VERIFY_INFORMATION;

#ifdef __cplusplus
extern "C" {
#endif

// KeInsertQueueDpc returns FALSE if the DPC is already queued. KeRemoveQueueDpc
// returns FALSE if the DPC is absent
__declspec(dllimport) void __stdcall
KeInitializeDpc(KDPC *dpc, PKDEFERRED_ROUTINE routine, void *context);
__declspec(dllimport) BOOLEAN __stdcall
KeInsertQueueDpc(KDPC *dpc, void *argument_1, void *argument_2);
__declspec(dllimport) BOOLEAN __stdcall KeRemoveQueueDpc(KDPC *dpc);

// return the vector, and give the level that its routine runs at in *irql
__declspec(dllimport) ULONG __stdcall HalGetInterruptVector(ULONG level,
                                                            KIRQL *irql);
__declspec(dllimport) void __stdcall
KeInitializeInterrupt(KINTERRUPT *interrupt, PKSERVICE_ROUTINE routine,
                      void *context, ULONG vector, KIRQL irql,
                      KINTERRUPT_MODE mode, BOOLEAN share);
__declspec(dllimport) BOOLEAN __stdcall
KeConnectInterrupt(KINTERRUPT *interrupt);
__declspec(dllimport) BOOLEAN __stdcall
KeDisconnectInterrupt(KINTERRUPT *interrupt);
// return what routine returns, called with the interrupt held off
__declspec(dllimport) BOOLEAN __stdcall
KeSynchronizeExecution(KINTERRUPT *interrupt, PKSYNCHRONIZE_ROUTINE routine,
                       void *context);

// the two raises return the level before, for KfLowerIrql
__declspec(dllimport) KIRQL __stdcall KeRaiseIrqlToDpcLevel(void);
__declspec(dllimport) KIRQL __fastcall KfRaiseIrql(KIRQL irql);
__declspec(dllimport) void __fastcall KfLowerIrql(KIRQL irql);

// KeSetEvent returns the previous signal state. KeWaitForSingleObject and
// KeWaitForMultipleObjects accept a timeout in 100 ns units. negative values
// are relative to now and positive values count from 1601. null waits
// indefinitely
__declspec(dllimport) LONG __stdcall KeSetEvent(KEVENT *event, LONG increment,
                                                BOOLEAN wait);
__declspec(dllimport) NTSTATUS __stdcall
KeWaitForSingleObject(void *object, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                      BOOLEAN alertable, LARGE_INTEGER *timeout);
__declspec(dllimport) NTSTATUS __stdcall
KeWaitForMultipleObjects(ULONG count, void **objects, WAIT_TYPE wait_type,
                         KWAIT_REASON reason, KPROCESSOR_MODE mode,
                         BOOLEAN alertable, LARGE_INTEGER *timeout,
                         KWAIT_BLOCK *wait_blocks);

// in 100 ns units
#define TIME_UNITS_PER_MILLISECOND 10000
#define FILETIME_UNITS_PER_SECOND 10000000
// a timeout, a due time or a delay, ms milliseconds from now
#define MS_FROM_NOW(ms) ((LONGLONG)(ms) * -TIME_UNITS_PER_MILLISECOND)

// due is in 100 ns units. a negative value is relative to now. KeSetTimer,
// KeSetTimerEx and KeCancelTimer return TRUE if the timer was already set
__declspec(dllimport) void __stdcall KeInitializeTimerEx(KTIMER *timer,
                                                         TIMER_TYPE type);
__declspec(dllimport) BOOLEAN __stdcall
KeSetTimer(KTIMER *timer, LARGE_INTEGER due, KDPC *dpc);
__declspec(dllimport) BOOLEAN __stdcall
KeSetTimerEx(KTIMER *timer, LARGE_INTEGER due, LONG period, KDPC *dpc);
__declspec(dllimport) BOOLEAN __stdcall KeCancelTimer(KTIMER *timer);

// a time of day is in 100 ns units since 1601
__declspec(dllimport) void __stdcall
KeStallExecutionProcessor(ULONG microseconds);
__declspec(dllimport) unsigned __int64 __stdcall
KeQueryPerformanceCounter(void);
__declspec(dllimport) unsigned __int64 __stdcall
KeQueryPerformanceFrequency(void);
__declspec(dllimport) void __stdcall KeQuerySystemTime(LARGE_INTEGER *time);
__declspec(dllimport) NTSTATUS __stdcall
NtSetSystemTime(LARGE_INTEGER *time, LARGE_INTEGER *previous);
// the milliseconds since the kernel started
// @hack type: KeTickCount has type ULONG rather than volatile ULONG
extern __declspec(dllimport) ULONG KeTickCount;

// run the registered routine at kernel shutdown or cancel it if add is FALSE
__declspec(dllimport) void __stdcall
HalRegisterShutdownNotification(HAL_SHUTDOWN_REGISTRATION *registration,
                                BOOLEAN add);
__declspec(dllimport) BOOLEAN __stdcall HalIsResetOrShutdownPending(void);

// for ObReferenceObjectByHandle's and ObReferenceObjectByName's type
extern __declspec(dllimport) UCHAR ExEventObjectType[];
extern __declspec(dllimport) UCHAR PsThreadObjectType[];

// give an object with a reference added, for ObfDereferenceObject to drop
__declspec(dllimport) NTSTATUS __stdcall
ObReferenceObjectByHandle(void *handle, void *type, void **object);
__declspec(dllimport) NTSTATUS __stdcall
ObReferenceObjectByName(STRING *name, ULONG attributes, void *type,
                        void *parse_context, void **object);
__declspec(dllimport) void __fastcall ObfDereferenceObject(void *object);

__declspec(dllimport) NTSTATUS __stdcall
IoCreateDevice(DRIVER_OBJECT *driver, ULONG extension_size, STRING *name,
               ULONG type, BOOLEAN exclusive, DEVICE_OBJECT **device);
__declspec(dllimport) NTSTATUS __stdcall
IoInvalidDeviceRequest(DEVICE_OBJECT *device, IRP *irp);
__declspec(dllimport) void __stdcall IoStartPacket(DEVICE_OBJECT *device,
                                                   IRP *irp, ULONG *key);
__declspec(dllimport) void __stdcall IoStartNextPacket(DEVICE_OBJECT *device);
__declspec(dllimport) void __stdcall IoMarkIrpMustComplete(IRP *irp);
__declspec(dllimport) NTSTATUS __fastcall IofCallDriver(DEVICE_OBJECT *device,
                                                        IRP *irp);
__declspec(dllimport) void __fastcall IofCompleteRequest(IRP *irp, char boost);
__declspec(dllimport) IRP *__stdcall
IoBuildSynchronousFsdRequest(ULONG major_function, DEVICE_OBJECT *device,
                             void *buffer, ULONG length, LARGE_INTEGER *offset,
                             KEVENT *event, IO_STATUS_BLOCK *io_status);
__declspec(dllimport) NTSTATUS __stdcall
IoSynchronousFsdRequest(ULONG major_function, DEVICE_OBJECT *device,
                        void *buffer, ULONG length, LARGE_INTEGER *offset);
__declspec(dllimport) NTSTATUS __stdcall IoSynchronousDeviceIoControlRequest(
    ULONG code, DEVICE_OBJECT *device, void *input, ULONG input_length,
    void *output, ULONG output_length, ULONG *returned, BOOLEAN internal);

#ifdef __cplusplus
}
#endif

// included last, since each includes this header for the types above
#include "xboxkrnl/av.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"

#endif
