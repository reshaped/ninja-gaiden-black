// AV pack detected at startup

#include <xbox.h>
#include "xboxkrnl/console.h"

unsigned long __stdcall XGetAVPack(void)
{
    return HalBootSMCVideoMode;
}
