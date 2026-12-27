// helpers shared by the USB stack and host controller driver

#include <string.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/usbd.h"

UsbInitContext::UsbInitContext(ULONG count,
                               XDEVICE_PREALLOC_TYPE *preallocations)
{
    preallocation_count = count;
    this->preallocations = preallocations;
    node_count = 0;
    max_interfaces = 0;
    memset(needs[0], 0, sizeof(needs[0]));
    memset(needs[1], 0, sizeof(needs[1]));
    memset(needs[2], 0, sizeof(needs[2]));
    memset(&pools, 0, sizeof(pools));
}

void __stdcall usbd_complete_request(Urb *urb)
{
    if (urb->complete) {
        urb->complete(urb, urb->context);
    }
}

// bus overhead in bytes per packet, excluding the payload
#define ISOCHRONOUS_OVERHEAD 9
#define INTERRUPT_OVERHEAD 13
// USB adds a bit after every six 1s, so at most one after every six bits
#define WITH_STUFFING(bits) ((bits) * 7 / 6)
#define LOW_SPEED_BIT_TIMES 8 // one of its bits takes eight bit times

ULONG __stdcall usbd_bandwidth(USHORT max_packet, UCHAR type, BOOLEAN low_speed)
{
    // indexed by USB_ENDPOINT_TYPE_
    ULONG overhead[] = {0, ISOCHRONOUS_OVERHEAD, 0, INTERRUPT_OVERHEAD};
    ULONG bits = WITH_STUFFING((max_packet + overhead[type]) * 8);
    if (!overhead[type]) {
        bits = 0;
    }
    if (low_speed) {
        bits *= LOW_SPEED_BIT_TIMES;
    }
    return bits;
}

UsbClassDriver *__stdcall usbd_find_class_driver(UsbClass device_class)
{
    for (UsbClassDriver **driver = &usbd_class_drivers_begin + 1;
         driver < &usbd_class_drivers_end; driver++) {
        if (*driver &&
            device_class.class_code == (*driver)->device_class.class_code &&
            device_class.source == (*driver)->device_class.source) {
            return *driver;
        }
    }
    return 0;
}
