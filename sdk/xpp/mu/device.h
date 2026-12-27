// valid ports are 0 through 3. slots are XDEVICE_TOP_SLOT and
// XDEVICE_BOTTOM_SLOT. the driver checks neither. except for
// mu_get_device_object, these calls can wait and require IRQL below
// DISPATCH_LEVEL
#ifndef XPP_MU_DEVICE_H
#define XPP_MU_DEVICE_H
#include <xboxkrnl.h>

#define MU_SECTOR_SIZE 0x1000 // bytes

#ifdef __cplusplus
extern "C" {
#endif

// open the unit in the slot, which must not be open already. name->Buffer gets
// the device's name, and must have room for 13 bytes. it returns
// STATUS_DEVICE_NOT_CONNECTED for an empty slot, STATUS_NO_MEMORY when every
// device is in use, or the error of an endpoint that didn't open. any failure
// leaves nothing open
NTSTATUS __stdcall mu_create_device(ULONG port, ULONG slot, STRING *name);
// return the device open in the slot, which must have one
DEVICE_OBJECT *__stdcall mu_get_device_object(ULONG port, ULONG slot);
// close what mu_create_device opened in the slot, even if its unit is gone
void __stdcall mu_close_device(ULONG port, ULONG slot);

// copy length bytes from offset in the first sector of the unit in the slot,
// which must not be open. nothing checks that they lie in the sector. it
// returns ERROR_SUCCESS, or a Win32 error, as for a unit that is not a FATX
// volume. an error leaves buffer as it was
ULONG __stdcall XReadMUMetaData(ULONG port, ULONG slot, void *buffer,
                                ULONG offset, ULONG length);

#ifdef __cplusplus
}
#endif

#endif
