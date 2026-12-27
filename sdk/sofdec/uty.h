// shared Sofdec utilities
#ifndef SOFDEC_UTY_H
#define SOFDEC_UTY_H

#ifdef __cplusplus
extern "C" {
#endif

// store value in count words
void UTY_MemsetDword(void *to, int value, unsigned int count);
void *UTY_MemcpyByte(void *to, const void *from, int size); // memcpy
// return 1 if time_a is no later than time_b, else 0. unit_a and unit_b give
// the respective ticks per second and must both be positive
int UTY_CmpTime(int time_a, int unit_a, int time_b, int unit_b);
// truncate left * right / divisor toward zero. keep the low 32 bits if the
// quotient overflows. a zero divisor gives INT_MIN when the factors differ in
// sign, otherwise INT_MAX
int UTY_MulAbDivC(int left, int right, int divisor);

#ifdef __cplusplus
}
#endif

#endif
