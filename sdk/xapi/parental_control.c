// the owner's limit on the ratings of games

#include <xbox.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/types.h"

unsigned long __stdcall XGetParentalControlSetting(void)
{
    unsigned long type;
    unsigned long setting;

    if (NT_SUCCESS(ExQueryNonVolatileSetting(XC_PARENTAL_CONTROL_GAMES, &type,
                                             &setting, sizeof(setting), 0))) {
        return setting;
    }
    return 0;
}
