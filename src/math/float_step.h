// one operation in an expression of doubles. the game sets the x87 to 24 bits,
// so the operation rounds as a float's does and only a stored double has room
// for more. an expression with one operation that becomes a float needs no
// help. an x87 register also keeps results past a float's range, which this
// and plain floats lose. no caller is known to have any
#ifndef MATH_FLOAT_STEP_H
#define MATH_FLOAT_STEP_H
#ifdef NGB_ARM64
#define FLOAT_STEP(value) ((float)(value))
#else
#define FLOAT_STEP(value) value
#endif
#endif
