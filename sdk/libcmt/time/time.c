#include <time.h>
#include <winbase.h>
#include <winnt.h>
#include <xboxkrnl.h>

// the start of 1970 as a FILETIME, in 100 ns units from the start of 1601
#define EPOCH_BIAS 116444736000000000UI64

// time_t is 32 bits, so the result turns negative in January 2038
time_t time(time_t *timer)
{
    FILETIME file_time;
    ULARGE_INTEGER now;
    time_t seconds;

    GetSystemTimeAsFileTime(&file_time);
    now.LowPart = file_time.dwLowDateTime;
    now.HighPart = file_time.dwHighDateTime;
    seconds = (time_t)((now.QuadPart - EPOCH_BIAS) / FILETIME_UNITS_PER_SECOND);
    if (timer) {
        *timer = seconds;
    }
    return seconds;
}
