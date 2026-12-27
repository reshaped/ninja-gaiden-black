// peripheral detection, controller input and vibration
#ifndef XINPUT_H
#define XINPUT_H
#include <windef.h>
#include <winnt.h>

// the ports that have a device of a type. each word has bit 1 << port for a
// port's top slot, and 0x10000 << port for its bottom slot
typedef struct XPP_DEVICE_TYPE {
    DWORD CurrentConnected;
    DWORD ChangeConnected; // came or went since the title last looked
    DWORD PreviousConnected; // as the title last looked
} XPP_DEVICE_TYPE;

// for XInitDevices
typedef struct XDEVICE_PREALLOC_TYPE {
    XPP_DEVICE_TYPE *DeviceType;
    DWORD dwPreallocCount;
} XDEVICE_PREALLOC_TYPE;

extern XPP_DEVICE_TYPE XDEVICE_TYPE_GAMEPAD_TABLE;
extern XPP_DEVICE_TYPE XDEVICE_TYPE_MEMORY_UNIT_TABLE;
#define XDEVICE_TYPE_GAMEPAD (&XDEVICE_TYPE_GAMEPAD_TABLE)
#define XDEVICE_TYPE_MEMORY_UNIT (&XDEVICE_TYPE_MEMORY_UNIT_TABLE)

// for XInputOpen's slot
#define XDEVICE_TOP_SLOT 0
#define XDEVICE_BOTTOM_SLOT 1

// for XGetDeviceEnumerationStatus
#define XDEVICE_ENUMERATION_IDLE 0
#define XDEVICE_ENUMERATION_BUSY 1

// how XInputOpen polls a controller. the intervals are in milliseconds
typedef struct XINPUT_POLLING_PARAMETERS {
    // read reports as they come. without it only the first is read
    BYTE fAutoPoll : 1;
    // send reports over the controller output endpoint if available
    BYTE fInterruptOut : 1;
    BYTE ReservedMBZ1 : 6;
    BYTE bInputInterval;
    BYTE bOutputInterval;
    BYTE ReservedMBZ2;
} XINPUT_POLLING_PARAMETERS;

#pragma pack(push, 1)

// an analog button goes from 0 to 255, and a value below 32 is given as 0
typedef struct XINPUT_GAMEPAD {
    WORD wButtons; // XINPUT_GAMEPAD_ bits of those held
    BYTE bAnalogButtons[8];
    short sThumbLX;
    short sThumbLY;
    short sThumbRX;
    short sThumbRY;
} XINPUT_GAMEPAD;

#define XINPUT_GAMEPAD_DPAD_UP 0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN 0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT 0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x0008
#define XINPUT_GAMEPAD_START 0x0010
#define XINPUT_GAMEPAD_BACK 0x0020

// from 0 to 65535
typedef struct XINPUT_RUMBLE {
    WORD wLeftMotorSpeed;
    WORD wRightMotorSpeed;
} XINPUT_RUMBLE;

typedef struct XINPUT_STATE {
    DWORD dwPacketNumber; // the reports so far
    XINPUT_GAMEPAD Gamepad;
} XINPUT_STATE;

// a bit set in In or Out is one that the controller can change
typedef struct XINPUT_CAPABILITIES {
    BYTE SubType; // an XINPUT_DEVSUBTYPE_
    WORD Reserved;
    XINPUT_GAMEPAD In;
    XINPUT_RUMBLE Out;
} XINPUT_CAPABILITIES;

#define XINPUT_DEVSUBTYPE_GC_GAMEPAD 0x01
#define XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT 0x02

typedef struct XINPUT_FEEDBACK_HEADER {
    // ERROR_IO_PENDING while the report is sent, and then 0 or an error
    DWORD dwStatus;
    HANDLE hEvent; // set once it is sent, or null
    BYTE Reserved[58];
} XINPUT_FEEDBACK_HEADER;

// the title sets Rumble and Header.hEvent
typedef struct XINPUT_FEEDBACK {
    XINPUT_FEEDBACK_HEADER Header;
    XINPUT_RUMBLE Rumble;
} XINPUT_FEEDBACK;

#pragma pack(pop)

#ifdef __cplusplus
extern "C" {
#endif

// call once before using any devices. null preallocations selects defaults.
// otherwise supply count entries giving the maximum simultaneous devices of
// each type. omitted types get none. memory units receive one extra slot
void __stdcall XInitDevices(DWORD count, XDEVICE_PREALLOC_TYPE *preallocations);
// return the port mask for type and reset the baseline for XGetDeviceChanges
DWORD __stdcall XGetDevices(XPP_DEVICE_TYPE *type);
// report insertions and removals by port since the last check. a device removed
// and reinserted sets both bits for its port. return TRUE if either mask has
// any bits set
BOOL __stdcall XGetDeviceChanges(XPP_DEVICE_TYPE *type, DWORD *insertions,
                                 DWORD *removals);
// return XDEVICE_ENUMERATION_BUSY while a device is being made ready
DWORD __stdcall XGetDeviceEnumerationStatus(void);

// open the controller at port and slot, polled by its type's defaults where
// polling is null. it waits up to 50 ms for a first report. it returns a handle
// for XInputClose, or null, with ERROR_DEVICE_NOT_CONNECTED or another error
HANDLE __stdcall XInputOpen(XPP_DEVICE_TYPE *type, DWORD port, DWORD slot,
                            XINPUT_POLLING_PARAMETERS *polling);
void __stdcall XInputClose(HANDLE device);
// ask what the reports can hold, which takes up to 100 ms. it returns 0, or
// ERROR_DEVICE_NOT_CONNECTED or another error. an answer that is cut short
// still returns 0, and In.sThumbRY may then be wrong
DWORD __stdcall XInputGetCapabilities(HANDLE device,
                                      XINPUT_CAPABILITIES *capabilities);
// give the last report. it returns 0, or ERROR_DEVICE_NOT_CONNECTED once the
// controller is gone, when *state is still filled
DWORD __stdcall XInputGetState(HANDLE device, XINPUT_STATE *state);
// send feedback and keep the structure valid until Header.dwStatus changes from
// ERROR_IO_PENDING. return that status or ERROR_DEVICE_NOT_CONNECTED if the
// controller is gone
DWORD __stdcall XInputSetState(HANDLE device, XINPUT_FEEDBACK *feedback);

#ifdef __cplusplus
}
#endif

#endif
