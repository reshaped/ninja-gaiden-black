// time from the performance counter, the stack's entropy and the flags of
// the layers

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/stack.h"
#include "xnet/time.h"
#include "xnet/time/text.inc"

// the room left in xnet_entropy_gather's buffer
struct XnEntropyBuffer {
    BYTE *next;
    UINT left;

    // data that won't fit whole is left out
    void append(const void *data, UINT size);
};

void xnet_time_now(LARGE_INTEGER *time)
{
    time->QuadPart = KeQueryPerformanceCounter();
}

unsigned __int64 xnet_time_to_usec(const LARGE_INTEGER *time)
{
    LONGLONG frequency = KeQueryPerformanceFrequency();
    return time->QuadPart * USEC_PER_SECOND / frequency;
}

void XnEntropyBuffer::append(const void *data, UINT size)
{
    if (left >= size) {
        memcpy(next, data, size);
        next += size;
        left -= size;
    }
}

void XnStack::flags_set(DWORD set)
{
    LONG old;
    do {
        old = flags;
    } while (InterlockedCompareExchange(&flags, old | set, old) != old);
}

UINT __stdcall xnet_entropy_gather(BYTE *buffer, UINT size)
{
    LARGE_INTEGER count;
    // @hack redundant: count zeroed, which xnet_time_now then sets whole
    count.QuadPart = 0;
    XnEntropyBuffer out;
    out.next = buffer;
    out.left = size;
    DWORD kernel_ticks = KeTickCount;
    out.append(&kernel_ticks, sizeof(kernel_ticks));
    LARGE_INTEGER time;
    KeQuerySystemTime(&time);
    out.append(&time, sizeof(time));
    xnet_time_now(&count);
    DWORD count_folded = count.LowPart ^ count.HighPart;
    out.append(&count_folded, sizeof(count_folded));
    MM_STATISTICS memory;
    // @bug uninitialized: memory.Length, the record's size to
    // MmQueryStatistics, is never set. the call's status is not tested. where
    // the call refuses the record, the three fields appended from memory are
    // uninitialized
    MmQueryStatistics(&memory);
    WORD pages = (WORD)memory.AvailablePages;
    out.append(&pages, sizeof(pages));
    WORD pool_pages = (WORD)memory.PoolPagesCommitted;
    out.append(&pool_pages, sizeof(pool_pages));
    BYTE reserved = ((BYTE *)&memory.VirtualMemoryBytesReserved)[1];
    out.append(&reserved, sizeof(reserved));
    ULARGE_INTEGER free_to_caller;
    ULARGE_INTEGER total;
    ULARGE_INTEGER total_free;
    if (GetDiskFreeSpaceExA(TITLE_DRIVE_TEXT, &free_to_caller, &total,
                            &total_free)) {
        out.append(&free_to_caller, sizeof(free_to_caller));
        out.append(&total_free, sizeof(total_free));
    }
    ULONG type;
    BYTE settings[SETTINGS_SIZE];
    ULONG settings_size;
    if (NT_SUCCESS(ExQueryNonVolatileSetting(
            XC_MAX_ALL, &type, settings, sizeof(settings), &settings_size))) {
        out.append(settings, settings_size);
    }
    out.append(HalDiskModelNumber.Buffer, HalDiskModelNumber.Length);
    out.append(HalDiskSerialNumber.Buffer, HalDiskSerialNumber.Length);
    return size - out.left;
}
