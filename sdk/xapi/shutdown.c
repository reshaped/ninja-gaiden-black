// XAPI shutdown lets the current hard disk request finish, starts no other, and
// restores the kernel code segment

#include <limits.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "xapi/init.h"
#include "xapi/kernel_patches.h"
#include "xboxkrnl/console.h"

typedef void(__stdcall *PIDE_START_PACKET_ROUTINE)(void *device, void *irp);
typedef void(__stdcall *PIDE_START_NEXT_PACKET_ROUTINE)(void);

// the part of the kernel's IDE channel that the shutdown uses
typedef struct IDE_CHANNEL_OBJECT {
    unsigned char unk_0[0x10];
    PIDE_START_PACKET_ROUTINE StartPacketRoutine; // starts a request
    // called as a request ends, to start the next
    PIDE_START_NEXT_PACKET_ROUTINE StartNextPacketRoutine;
    unsigned char unk_18[8];
    void *CurrentIrp; // the request under way, or null
} IDE_CHANNEL_OBJECT;

void __stdcall
XapiShutdownNotification(HAL_SHUTDOWN_REGISTRATION *registration);

// set when the request under way at the shutdown ends
KEVENT XapiShutdownChannelIdle = {
    NotificationEvent,
    0,
    sizeof(KEVENT) / sizeof(long),
    0,
    0,
    {&XapiShutdownChannelIdle.Header.WaitListHead,
     &XapiShutdownChannelIdle.Header.WaitListHead}};

// LONG_MIN is the lowest priority
HAL_SHUTDOWN_REGISTRATION XapiShutdownNotificationRegistration = {
    XapiShutdownNotification, LONG_MIN, {0, 0}};

void __stdcall XapiShutdownChannelStartNextPacket(void)
{
    IdexChannelObject.CurrentIrp = 0;
    KeSetEvent(&XapiShutdownChannelIdle, EVENT_INCREMENT, FALSE);
}

void __stdcall XapiShutdownChannelStartPacket(void *device, void *irp)
{
}

void __stdcall XapiShutdownNotification(HAL_SHUTDOWN_REGISTRATION *registration)
{
    IDE_CHANNEL_OBJECT *channel = &IdexChannelObject;
    KIRQL irql;

    irql = KeRaiseIrqlToDpcLevel();
    channel->StartPacketRoutine = XapiShutdownChannelStartPacket;
    channel->StartNextPacketRoutine = XapiShutdownChannelStartNextPacket;
    KfLowerIrql(irql);
    if (channel->CurrentIrp != 0) {
        KeWaitForSingleObject(&XapiShutdownChannelIdle, Executive, UserMode,
                              FALSE, 0);
    }
    if (XapiOldCodeSelector != 0) {
        XapiChangeCodeSelectorLimit(*(KGDTENTRY *)&XapiOldCodeSelector);
    }
}
