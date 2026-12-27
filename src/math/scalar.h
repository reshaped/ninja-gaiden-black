// single-precision interpolation, clamping and rounding
#ifndef MATH_SCALAR_H
#define MATH_SCALAR_H

// linear interpolation. rounding can miss the endpoint even at t = 1
inline float lerp(float from, float to, float t)
{
    return (to - from) * t + from;
}
// weighted interpolation reaches the endpoint exactly at t = 1
inline float lerp_weighted(float from, float to, float t)
{
    return from * (1.0F - t) + to * t;
}

inline float level_clamp(float level)
{
    if (level > 1.0F) {
        level = 1.0F;
    } else if (level < 0.0F) {
        level = 0.0F;
    }
    return level;
}
inline void level_clamp_in_place(float *level)
{
    if (*level > 1.0F) {
        *level = 1.0F;
    } else if (*level < 0.0F) {
        *level = 0.0F;
    }
}

inline float float_abs(float x)
{
    return x >= 0.0F ? x : -x;
}
// float_abs for any type. x is evaluated twice
//
// @hack spelling: a test of the sign and a negation at each use. abs or fabsf
// could take the magnitude
#define ABS(x) ((x) > 0 ? (x) : -(x))

// the int nearest level, with a half rounded up. level must be -0.5 or more
inline int float_round(float level)
{
    level *= 10.0F;
    level += 5.0F;
    level *= 0.1F;
    return (int)level;
}

#endif
