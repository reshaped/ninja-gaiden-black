// Win32 performance timing uses the processor timestamp counter

#include <windef.h>
#include <winbase.h>
#include <winnt.h>

// the processor's clock, in counts a second
#define TIME_STAMP_RATE 733333333

BOOL __stdcall QueryPerformanceCounter(LARGE_INTEGER *counter)
{
    // @asm opcode: rdtsc
    // clang-format off
    __asm {
        mov ecx, counter
        rdtsc
        mov [ecx], eax
        mov [ecx+4], edx
    }
    // clang-format on
    return TRUE;
}

BOOL __stdcall QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    frequency->QuadPart = TIME_STAMP_RATE;
    return TRUE;
}
