// console video, sound and language settings

#include <xbox.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/types.h"

unsigned long __stdcall XGetVideoStandard(void)
{
    unsigned long type;
    unsigned long av_region;

    if (NT_SUCCESS(ExQueryNonVolatileSetting(
            XC_FACTORY_AV_REGION, &type, &av_region, sizeof(av_region), 0))) {
        return (av_region & AV_STANDARD_MASK) >> AV_STANDARD_BIT_SHIFT;
    }
    return 0;
}

unsigned long __stdcall XGetAudioFlags(void)
{
    unsigned long type;
    unsigned long flags;

    if (!NT_SUCCESS(ExQueryNonVolatileSetting(XC_AUDIO_FLAGS, &type, &flags,
                                              sizeof(flags), 0))) {
        flags = 0;
    }
    // the AV pack may not carry what the owner chose
    switch (XGetAVPack()) {
    case XC_AV_PACK_RFU:
        flags = XC_AUDIO_FLAGS_MONO;
        break;
    case XC_AV_PACK_STANDARD:
        flags = XC_AUDIO_FLAGS_BASIC(flags);
        break;
    }
    return flags;
}

#define LANGUAGE_LAST 9

unsigned long __stdcall XGetLanguage(void)
{
    unsigned long type;
    unsigned long language;

    if (NT_SUCCESS(ExQueryNonVolatileSetting(XC_LANGUAGE, &type, &language,
                                             sizeof(language), 0))) {
        if (language > LANGUAGE_LAST) {
            return XC_LANGUAGE_ENGLISH;
        }
        return language;
    }
    return 0;
}
