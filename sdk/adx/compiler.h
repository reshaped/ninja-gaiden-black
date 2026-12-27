// compiler intrinsics that ADX sources call but no compiler header declares
#ifndef ADX_COMPILER_H
#define ADX_COMPILER_H

#ifdef __cplusplus
extern "C" {
#endif

long _InterlockedExchange(long volatile *target, long value);
long _InterlockedIncrement(long volatile *target);
long _InterlockedDecrement(long volatile *target);

#ifdef __cplusplus
}
#endif

#endif
