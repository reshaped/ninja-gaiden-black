// video modes enabled in console settings

#include <xbox.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/types.h"

// the flags are in the setting's high half, among others
#define VIDEO_FLAGS_SHIFT 16
#define VIDEO_FLAGS_KEPT                                                       \
    (XC_VIDEO_FLAGS_WIDESCREEN | XC_VIDEO_FLAGS_HDTV_720p |                    \
     XC_VIDEO_FLAGS_HDTV_1080i | XC_VIDEO_FLAGS_HDTV_480p |                    \
     XC_VIDEO_FLAGS_LETTERBOX | XC_VIDEO_FLAGS_PAL_60Hz)

#define VIDEO_FLAGS_HDTV                                                       \
    (XC_VIDEO_FLAGS_HDTV_720p | XC_VIDEO_FLAGS_HDTV_1080i |                    \
     XC_VIDEO_FLAGS_HDTV_480p)

unsigned long __stdcall XGetVideoFlags(void)
{
    unsigned long type;
    unsigned long flags;

    if (NT_SUCCESS(ExQueryNonVolatileSetting(XC_VIDEO_FLAGS, &type, &flags,
                                             sizeof(flags), 0))) {
        flags = (flags >> VIDEO_FLAGS_SHIFT) & VIDEO_FLAGS_KEPT;
    } else {
        flags = 0;
    }
    switch (XGetAVPack()) {
    case XC_AV_PACK_HDTV:
        if (XGetVideoStandard() != XC_VIDEO_STANDARD_PAL_I) {
            break;
        }
        // fall through
    default:
        flags &= ~VIDEO_FLAGS_HDTV;
    }
    return flags;
}
