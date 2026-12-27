// the regions whose discs the console plays

#include <xbox.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/types.h"

unsigned long __stdcall XGetGameRegion(void)
{
    unsigned long type;
    unsigned long regions;

    if (NT_SUCCESS(ExQueryNonVolatileSetting(XC_FACTORY_GAME_REGION, &type,
                                             &regions, sizeof(regions), 0))) {
        return regions;
    }
    return 0;
}
