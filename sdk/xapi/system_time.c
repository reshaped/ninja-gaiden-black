// system time in FILETIME format

#include <winbase.h>
#include <winnt.h>
#include <xboxkrnl.h>

void __stdcall GetSystemTimeAsFileTime(FILETIME *time)
{
    KeQuerySystemTime((LARGE_INTEGER *)time);
}
