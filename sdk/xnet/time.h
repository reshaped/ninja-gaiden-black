// the performance counter's time, and entropy for the stack's random stream
#ifndef XNET_TIME_H
#define XNET_TIME_H
#include <windef.h>
#include <winnt.h>

// a time is a count of the performance counter
void xnet_time_now(LARGE_INTEGER *time);
#define USEC_PER_SECOND 1000000
unsigned __int64 xnet_time_to_usec(const LARGE_INTEGER *time);

// fill buffer with up to size bytes that differ from console to console and
// from moment to moment. it returns how many it filled
extern "C" UINT __stdcall xnet_entropy_gather(BYTE *buffer, UINT size);

#endif
