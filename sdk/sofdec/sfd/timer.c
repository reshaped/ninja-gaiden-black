// SFD timing and accumulated work counters

#include <limits.h>
#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include "adx/cfg.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/uty.h"
#include "sofdec/sfd/timer/text.inc"

// ticks per second from the last sfd_get_time call, initially 0
__int64 sfd_time_unit = 0;

#define NO_FREQUENCY 1 // sentinel for an unavailable counter
#define NO_CHANNEL (-1) // disable the counter

__int64 sfd_tmr_frequency; // 0 before sfd_tmr_init

int sfd_tmr_channel;

volatile int sfd_tmr_users;

void sfd_tmr_finish(void)
{
    // @hack redundant: the decrement has an empty branch at zero
    if (--sfd_tmr_users == 0) {
    }
    if (sfd_tmr_users < 0) {
        sfd_tmr_users = 0;
    }
}

__int64 sfd_tmr_get_count(void)
{
    LARGE_INTEGER count;
    if (sfd_tmr_users > 0 && sfd_tmr_channel != NO_CHANNEL &&
        QueryPerformanceCounter(&count) && count.QuadPart != 0) {
        return count.QuadPart;
    }
    return 0;
}

int sfd_tmr_unusable(void)
{
    if (sfd_tmr_frequency == NO_FREQUENCY || sfd_tmr_frequency == 0) {
        return 1;
    }
    return 0;
}

__int64 sfd_tmr_get_frequency(void)
{
    return sfd_tmr_frequency;
}

void sfd_tmr_init(int channel)
{
    int value;
    LARGE_INTEGER frequency;
    if (CFG_GetValue(TIMER_CHANNEL_NAME_TEXT, &value) == 0) {
        channel = value;
    }
    if (++sfd_tmr_users > 1 && sfd_tmr_channel == channel) {
        return;
    }
    sfd_tmr_channel = channel;
    if (channel != NO_CHANNEL && QueryPerformanceFrequency(&frequency) &&
        frequency.QuadPart != 0) {
        sfd_tmr_frequency = frequency.QuadPart;
        return;
    }
    sfd_tmr_frequency = NO_FREQUENCY;
}

// fill backwards, starting with the remainder and then 16 words at a time
#define BLOCK_SHIFT 4
#define BLOCK_WORDS (1 << BLOCK_SHIFT)

void UTY_MemsetDword(void *to, int value, unsigned int count)
{
    int *end = (int *)to + count;
    unsigned int n;
    for (n = count & (BLOCK_WORDS - 1); n != 0; n--) {
        *--end = value;
    }
    for (n = count >> BLOCK_SHIFT; n != 0; n--) {
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
        *--end = value;
    }
}

#define VSYNC_RATE_UNIT 1000 // SfdVsyncClock.rate is in thousandths

__int64 sfd_get_time(void)
{
    SfdHandle *sfd;
    int count;
    int unit;
    if (sfd_tmr_unusable() == 0) {
        sfd_time_unit = sfd_tmr_get_frequency();
        return sfd_tmr_get_count();
    }
    sfd = sfd_current;
    if (sfd != 0 && sfd->stat != SFD_STAT_FREE && sfd->clock.external != 0) {
        sfd->clock.external(sfd->clock.external_value, &count, &unit);
        sfd_time_unit = unit;
        return count;
    }
    sfd_time_unit = SFLIB_libwork.clock.rate;
    return SFLIB_libwork.clock.count * VSYNC_RATE_UNIT;
}

__int64 sfd_get_time_unit(void)
{
    if (sfd_time_unit == 0) {
        sfd_get_time();
    }
    return sfd_time_unit;
}

void sfd_timer_reset(SfdTimer *timer)
{
    timer->total = 0;
    timer->least = _I64_MAX;
    timer->most = 0;
    timer->count = 0;
}

void sfd_timer_record(SfdTimer *timer, __int64 time)
{
    timer->total += time;
    timer->least = time < timer->least ? time : timer->least;
    timer->most = time > timer->most ? time : timer->most;
    timer->count++;
}

void *UTY_MemcpyByte(void *to, const void *from, int size)
{
    return memcpy(to, from, size);
}
