// intrinsics absent from the compiler headers
#ifndef SYSTEM_COMPILER_H
#define SYSTEM_COMPILER_H

#ifdef __cplusplus
extern "C" {
#endif

// these barriers emit no instructions. _WriteBarrier prevents the compiler from
// moving stores across it. _ReadWriteBarrier also blocks loads
#ifdef NGB_ARM64
#define _ReadWriteBarrier() __atomic_signal_fence(__ATOMIC_SEQ_CST)
#define _WriteBarrier() __atomic_signal_fence(__ATOMIC_RELEASE)
#else
void _ReadWriteBarrier(void);
void _WriteBarrier(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
