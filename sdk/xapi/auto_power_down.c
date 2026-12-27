// the console turns off six hours after the last call to
// XAutoPowerDownResetTimer if the owner enables automatic power-down

#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/init.h"
#include "xboxkrnl/console.h"

KDPC XapiAutoPowerDownDpc;

KTIMER XapiAutoPowerDownTimer;

BOOL XapiAutoPowerDownEnabled;

// nothing reads it
BOOL XapiAutoPowerDownQueryFailed;

#define AUTO_POWER_DOWN_DELAY                                                  \
    (6 * 60 * 60 * 1000I64 * TIME_UNITS_PER_MILLISECOND)

void __stdcall XAutoPowerDownResetTimer(void)
{
    LARGE_INTEGER due;

    // a negative time is from now
    due.QuadPart = -AUTO_POWER_DOWN_DELAY;
    KeSetTimer(&XapiAutoPowerDownTimer, due, &XapiAutoPowerDownDpc);
}

void __stdcall XapiAutoPowerDownTimeout(KDPC *dpc, void *context,
                                        void *argument_1, void *argument_2)
{
    if (XapiAutoPowerDownEnabled) {
        HalInitiateShutdown();
    }
}

void __stdcall XapiInitAutoPowerDown(void)
{
    unsigned long type;
    unsigned long value;
    unsigned long length;

    KeInitializeDpc(&XapiAutoPowerDownDpc, XapiAutoPowerDownTimeout, 0);
    KeInitializeTimerEx(&XapiAutoPowerDownTimer, NotificationTimer);
    XapiAutoPowerDownEnabled = FALSE;
    XapiAutoPowerDownQueryFailed = FALSE;
    if (!(XboxHardwareInfo.Flags & XBOX_HW_FLAG_ARCADE)) {
        if (XQueryValue(XC_MISC_FLAGS, &type, &value, sizeof(value), &length) ==
            ERROR_SUCCESS) {
            XapiAutoPowerDownEnabled = value & XC_MISC_FLAG_AUTOPOWERDOWN;
        } else {
            XapiAutoPowerDownQueryFailed = TRUE;
        }
    }
    XAutoPowerDownResetTimer();
}
