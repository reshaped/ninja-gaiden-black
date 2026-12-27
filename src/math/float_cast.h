// a sine, a tangent or an arc tangent cast to float where an operation uses it.
// the xbox compiler leaves the result in its x87 register, so the cast rounds
// nothing and only the operation does. one that it stores first keeps its cast
#ifndef MATH_FLOAT_CAST_H
#define MATH_FLOAT_CAST_H
#ifdef NGB_ARM64
#define FLOAT_UNROUNDED(value) value
#else
#define FLOAT_UNROUNDED(value) (float)value
#endif
#endif
