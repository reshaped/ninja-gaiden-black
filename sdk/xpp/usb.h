// USB descriptors and constants shared by XPP drivers
#ifndef XPP_USB_H
#define XPP_USB_H
#include <xboxkrnl.h>

// what a control transfer's setup stage sends
typedef struct UsbSetupPacket {
    UCHAR bmRequestType; // USB_DIRECTION_, USB_TYPE_ and USB_RECIPIENT_
    UCHAR bRequest;
    USHORT wValue;
    USHORT wIndex;
    USHORT wLength; // the bytes of the data stage
} UsbSetupPacket;

// bmRequestType's bits. with none set, it is a standard request to the whole
// device, whose data comes from the host
#define USB_DIRECTION_IN 0x80 // the data comes from the device
#define USB_TYPE_CLASS 0x20
#define USB_TYPE_VENDOR 0x40
#define USB_RECIPIENT_INTERFACE 0x01
#define USB_RECIPIENT_ENDPOINT 0x02
#define USB_RECIPIENT_OTHER 0x03 // in a hub's class request, a port

// bRequest, for the standard requests
#define USB_REQUEST_GET_STATUS 0x00
#define USB_REQUEST_CLEAR_FEATURE 0x01
#define USB_REQUEST_SET_FEATURE 0x03
#define USB_REQUEST_SET_ADDRESS 0x05
#define USB_REQUEST_GET_DESCRIPTOR 0x06
#define USB_REQUEST_SET_CONFIGURATION 0x09

// USB_REQUEST_CLEAR_FEATURE's wValue, which clears an endpoint's halt
#define USB_FEATURE_ENDPOINT_HALT 0x00

// USB_REQUEST_GET_DESCRIPTOR takes one of these in the high byte of wValue
#define USB_DEVICE_DESCRIPTOR_TYPE 0x01
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 0x02
#define USB_INTERFACE_DESCRIPTOR_TYPE 0x04
#define USB_ENDPOINT_DESCRIPTOR_TYPE 0x05

// what every descriptor begins with
typedef struct UsbDescriptor {
    UCHAR bLength; // in bytes
    UCHAR bDescriptorType;
} UsbDescriptor;

#define USB_NEXT_DESCRIPTOR(descriptor)                                        \
    ((UsbDescriptor *)((UCHAR *)(descriptor) + (descriptor)->bLength))

// a device descriptor's first eight bytes
typedef struct UsbDeviceDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType; // USB_DEVICE_DESCRIPTOR_TYPE
    USHORT bcdUSB;
    UCHAR bDeviceClass;
    UCHAR bDeviceSubClass;
    UCHAR bDeviceProtocol;
    UCHAR bMaxPacketSize0; // endpoint 0's, in bytes
} UsbDeviceDescriptor;

// a device sends its interfaces' and endpoints' descriptors after this one
typedef struct UsbConfigurationDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType; // USB_CONFIGURATION_DESCRIPTOR_TYPE
    USHORT wTotalLength; // the bytes of this one and of those after it
    UCHAR bNumInterfaces;
    UCHAR bConfigurationValue; // for USB_REQUEST_SET_CONFIGURATION
    UCHAR iConfiguration;
    UCHAR bmAttributes;
    UCHAR MaxPower;
} UsbConfigurationDescriptor;

typedef struct UsbInterfaceDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType; // USB_INTERFACE_DESCRIPTOR_TYPE
    UCHAR bInterfaceNumber;
    UCHAR bAlternateSetting;
    UCHAR bNumEndpoints;
    UCHAR bInterfaceClass;
    UCHAR bInterfaceSubClass;
    UCHAR bInterfaceProtocol;
    UCHAR iInterface;
} UsbInterfaceDescriptor;

// a device's or an interface's class
#define USB_CLASS_HID 0x03
#define USB_CLASS_HUB 0x09

// an endpoint descriptor, found between the descriptor of its interface and
// that of the next interface
typedef struct UsbEndpointDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType; // USB_ENDPOINT_DESCRIPTOR_TYPE
    UCHAR bEndpointAddress; // the endpoint's number, and USB_ENDPOINT_IN
    UCHAR bmAttributes; // a USB_ENDPOINT_TYPE_ in USB_ENDPOINT_TYPE_MASK
    USHORT wMaxPacketSize; // in bytes
    UCHAR bInterval;
} UsbEndpointDescriptor;

#define USB_ENDPOINT_IN 0x80
#define USB_ENDPOINT_TYPE_MASK 0x03

#define USB_ENDPOINT_TYPE_CONTROL 0
#define USB_ENDPOINT_TYPE_ISOCHRONOUS 1
#define USB_ENDPOINT_TYPE_BULK 2
#define USB_ENDPOINT_TYPE_INTERRUPT 3

#endif
