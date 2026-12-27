// hub driver entry point for enumerating downstream ports
#ifndef XPP_USBH_USBH_H
#define XPP_USBH_USBH_H
#include <xboxkrnl.h>

class UsbDevice;

// reset a hub port or disable it if disable is TRUE. ports start at 1. device
// must point to the attached device.
//
// all hubs share one request. wait for completion before issuing another, and
// avoid requests between adding a hub and its add_complete call. neither
// restriction is checked.
//
// reset_complete or disable_complete receives device within half a second. a
// timeout leaves the request active, so a second completion can arrive after
// the device is freed.
//
// a closed hub, missing port or port number above 7 fails immediately. even a
// disable request then calls reset_complete with USBD_STATUS_NO_SUCH_PORT
void __stdcall usbh_port_request(UsbDevice *hub, UCHAR port, UsbDevice *device,
                                 BOOLEAN disable);

#endif
