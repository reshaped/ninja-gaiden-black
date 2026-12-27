// runtime error messages for the debugger

#include <winbase.h>
#include "libcmt/internal.h"
#include "libcmt/startup/crt0msg/text.inc"
#include "libcmt/startup/crt0msg/values.inc"

struct RuntimeErrorMessage {
    int number; // as _NMSG_WRITE takes it
    const char *message;
};

struct RuntimeErrorMessage rterrs[] = {
    {RUNTIME_ERROR_NUMBER_0, RUNTIME_ERROR_MESSAGE_0_TEXT},
    {RUNTIME_ERROR_NUMBER_1, RUNTIME_ERROR_MESSAGE_1_TEXT},
    {RUNTIME_ERROR_NUMBER_2, RUNTIME_ERROR_MESSAGE_2_TEXT},
    {RUNTIME_ERROR_NUMBER_3, RUNTIME_ERROR_MESSAGE_3_TEXT},
    {RUNTIME_ERROR_NUMBER_4, RUNTIME_ERROR_MESSAGE_4_TEXT},
    {RUNTIME_ERROR_NUMBER_5, RUNTIME_ERROR_MESSAGE_5_TEXT},
    {RUNTIME_ERROR_NUMBER_6, RUNTIME_ERROR_MESSAGE_6_TEXT},
    {RUNTIME_ERROR_NUMBER_7, RUNTIME_ERROR_MESSAGE_7_TEXT},
    {RUNTIME_ERROR_NUMBER_8, RUNTIME_ERROR_MESSAGE_8_TEXT},
    {RUNTIME_ERROR_NUMBER_9, RUNTIME_ERROR_MESSAGE_9_TEXT},
    {RUNTIME_ERROR_NUMBER_10, RUNTIME_ERROR_MESSAGE_10_TEXT},
    {RUNTIME_ERROR_NUMBER_11, RUNTIME_ERROR_MESSAGE_11_TEXT},
    {RUNTIME_ERROR_NUMBER_12, RUNTIME_ERROR_MESSAGE_12_TEXT},
    {RUNTIME_ERROR_NUMBER_13, RUNTIME_ERROR_MESSAGE_13_TEXT},
    {RUNTIME_ERROR_NUMBER_14, RUNTIME_ERROR_MESSAGE_14_TEXT},
    {RUNTIME_ERROR_NUMBER_15, RUNTIME_ERROR_MESSAGE_15_TEXT},
    {RUNTIME_ERROR_NUMBER_16, RUNTIME_ERROR_MESSAGE_16_TEXT},
    {RUNTIME_ERROR_NUMBER_17, RUNTIME_ERROR_MESSAGE_17_TEXT},
    {RUNTIME_ERROR_NUMBER_18, RUNTIME_ERROR_MESSAGE_18_TEXT},
};

#define RUNTIME_ERROR_COUNT (sizeof(rterrs) / sizeof(rterrs[0]))

// called between the banner's two messages, unless null. nothing sets it
_PVFV _adbgmsg = 0;

void _NMSG_WRITE(int rterrnum)
{
    unsigned int i;

    for (i = 0; i < RUNTIME_ERROR_COUNT; i++) {
        if (rterrnum == rterrs[i].number) {
            break;
        }
    }

    // @bug memory: a number the table lacks leaves i at RUNTIME_ERROR_COUNT,
    // and this reads the entry past its end. every caller's number is in the
    // table
    if (rterrnum == rterrs[i].number) {
        OutputDebugStringA(rterrs[i].message);
    }
}

void _FF_MSGBANNER(void)
{
    _NMSG_WRITE(_RT_CRNL);

    if (_adbgmsg != 0) {
        _adbgmsg();
    }

    _NMSG_WRITE(_RT_BANNER);
}
