// the console: its hardware, its keys, its settings, its disk, the title it
// runs, and its restart
#ifndef XBOXKRNL_CONSOLE_H
#define XBOXKRNL_CONSOLE_H
#include <xboxkrnl.h>

struct IDE_CHANNEL_OBJECT;
struct XBOX_KRNL_VERSION;
struct XbeSectionHeader;

typedef struct XBOX_HARDWARE_INFO {
    unsigned long Flags; // XBOX_HW_FLAG_ bits
    unsigned char GpuRevision;
    unsigned char McpRevision;
    unsigned char reserved[2];
} XBOX_HARDWARE_INFO;

#define XBOX_HW_FLAG_INTERNAL_USB_HUB 0x1
#define XBOX_HW_FLAG_DEVKIT_KERNEL 0x2
// XAPI doesn't link D: to the DVD drive, or turn an idle console off
#define XBOX_HW_FLAG_ARCADE 0x8
// Direct3D leaves a mode's RAMDAC settings as AvSetDisplayMode made them
#define XBOX_HW_FLAG_KEEP_RAMDAC_MODE 0x200

// what one title leaves for the next. it fills a page, PAGE_SIZE bytes
typedef struct LAUNCH_DATA_PAGE {
    unsigned long dwLaunchDataType; // an LDT_ value
    unsigned long dwTitleId;
    // the path of the title to start, or empty for the dashboard. what D: links
    // to, and a semicolon, may come before the path
    char szLaunchPath[520];
    unsigned long dwFlags;
    unsigned char Pad[492]; // XAPI keeps an XapiKeptMapping here
    unsigned char LaunchData[3072];
} LAUNCH_DATA_PAGE;

// for ExQueryNonVolatileSetting's index
#define XC_LANGUAGE 7
#define XC_VIDEO_FLAGS 8
#define XC_AUDIO_FLAGS 9
#define XC_PARENTAL_CONTROL_GAMES 0xa
#define XC_MISC_FLAGS 0x11
#define XC_MAX_OS 0xff // all of the user's settings
#define XC_FACTORY_SERIAL_NUMBER 0x100
#define XC_FACTORY_ETHERNET_ADDR 0x101
#define XC_FACTORY_ONLINE_KEY 0x102
#define XC_FACTORY_AV_REGION 0x103
#define XC_FACTORY_GAME_REGION 0x104
#define XC_MAX_ALL 0xffff // all settings, SETTINGS_SIZE bytes
#define SETTINGS_SIZE 0x100

// for XC_MISC_FLAGS
#define XC_MISC_FLAG_AUTOPOWERDOWN 0x1 // turn an idle console off
#define XC_MISC_FLAG_DONT_USE_DST 0x2 // keep no daylight time

// for HalReturnToFirmware's routine
#define HalQuickRebootRoutine 2
#define HalFatalErrorRebootRoutine 4

#define XBOX_KEY_LENGTH 16
// the alternate titles that a certificate can name
#define ALTERNATE_SIGNATURE_COUNT 16

#ifdef __cplusplus
extern "C" {
#endif

extern __declspec(dllimport) XBOX_HARDWARE_INFO XboxHardwareInfo;
extern __declspec(dllimport) struct XBOX_KRNL_VERSION XboxKrnlVersion;
// the page the last title left, or null. to take it, set this to null and free
// the page with MmFreeContiguousMemory. to leave one for the next title, point
// this at contiguous memory and persist it with MmPersistContiguousMemory
extern __declspec(dllimport) LAUNCH_DATA_PAGE *LaunchDataPage;
// the AV pack the console started with, as <xbox.h>'s XC_AV_PACK_
extern __declspec(dllimport) ULONG HalBootSMCVideoMode;

extern __declspec(dllimport) ULONG HalDiskCachePartitionCount;
extern __declspec(dllimport) STRING HalDiskModelNumber;
extern __declspec(dllimport) STRING HalDiskSerialNumber;
extern __declspec(dllimport) struct IDE_CHANNEL_OBJECT IdexChannelObject;

// XboxHDKey is this console's own. the signature and LAN keys are the running
// title's, and the same on every console
extern __declspec(dllimport) UCHAR XboxHDKey[XBOX_KEY_LENGTH];
extern __declspec(dllimport) UCHAR XboxSignatureKey[XBOX_KEY_LENGTH];
// in the order of the certificate's alternate_title_ids
extern __declspec(dllimport) UCHAR
    XboxAlternateSignatureKeys[ALTERNATE_SIGNATURE_COUNT][XBOX_KEY_LENGTH];
extern __declspec(dllimport) UCHAR XboxLANKey[XBOX_KEY_LENGTH];
// for XcVerifyPKCS1Signature
extern __declspec(dllimport) UCHAR XePublicKeyData[];

extern __declspec(dllimport) STRING XeImageFileName; // the title's path
__declspec(dllimport) NTSTATUS __stdcall
XeLoadSection(struct XbeSectionHeader *section);
__declspec(dllimport) NTSTATUS __stdcall
XeUnloadSection(struct XbeSectionHeader *section);

// read a setting into value, which has room for length bytes. *type gets the
// setting's type, and *result_length its size. result_length may be null
NTSTATUS __stdcall ExQueryNonVolatileSetting(ULONG index, ULONG *type,
                                             void *value, ULONG length,
                                             ULONG *result_length);

// HalReturnToFirmware reboots the console. HalInitiateShutdown turns it off
__declspec(dllimport) __declspec(noreturn) void __stdcall
HalReturnToFirmware(ULONG routine);
__declspec(dllimport) void __stdcall HalInitiateShutdown(void);
// read length bytes of a PCI device's configuration space into buffer, or write
// them from it where write is TRUE
__declspec(dllimport) void __stdcall
HalReadWritePCISpace(ULONG bus, ULONG slot, ULONG offset, void *buffer,
                     ULONG length, BOOLEAN write);

// call PhyInitialize before PhyGetLinkState. the result of PhyGetLinkState is a
// set of XNET_ETHERNET_LINK_* flags. pass TRUE for update to read them again
// from the PHY
__declspec(dllimport) NTSTATUS __stdcall PhyInitialize(BOOLEAN force_reset,
                                                       void *parameter);
__declspec(dllimport) ULONG __stdcall PhyGetLinkState(ULONG update);

ULONG __cdecl DbgPrint(const char *format, ...);
void __stdcall DbgBreakPoint(void);
// stop the console with code. it never returns
__declspec(dllimport) void __stdcall KeBugCheck(ULONG code);

#ifdef __cplusplus
}
#endif

#endif
