// convert Win32 names and timeouts to kernel arguments

#include <winbase.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/format.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

OBJECT_ATTRIBUTES *__stdcall
XapiFormatObjectAttributes(OBJECT_ATTRIBUTES *attributes, STRING *name,
                           const char *path)
{
    RtlInitAnsiString(name, path);
    attributes->ObjectName = name;
    attributes->RootDirectory = ObWin32NamedObjectsDirectory();
    attributes->Attributes = OBJ_OPENIF;
    return attributes;
}

LARGE_INTEGER *__stdcall XapiFormatTimeOut(LARGE_INTEGER *timeout,
                                           unsigned long milliseconds)
{
    if (milliseconds == INFINITE) {
        return 0;
    }
    // a negative time is from now
    // @hack redundant: the product stored before it is negated
    timeout->QuadPart =
        (unsigned __int64)milliseconds * TIME_UNITS_PER_MILLISECOND;
    timeout->QuadPart = -timeout->QuadPart;
    return timeout;
}
