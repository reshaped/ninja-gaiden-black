// integer angles use ANGLE_TURN units per turn. floats use radians or degrees
#ifndef MATH_ANGLE_H
#define MATH_ANGLE_H
#include <math.h>
#include "math/float_quotient.h"

#define ANGLE_TURN 0x10000
#define ANGLE_HALF_TURN 0x8000
#define ANGLE_QUARTER_TURN (ANGLE_TURN / 4)
#define TURN_RADIANS 6.2831855F
#define HALF_TURN_RADIANS 3.1415927F
#define QUARTER_TURN_RADIANS (HALF_TURN_RADIANS / 2)
#define TURN_DEGREES 360.0F
// multiply by one of these to convert
#define ANGLE_TO_RADIANS (TURN_RADIANS / ANGLE_TURN)
#define RADIANS_TO_ANGLE (ANGLE_TURN / TURN_RADIANS)
#define DEGREES_TO_RADIANS (TURN_RADIANS / TURN_DEGREES)
#define RADIANS_TO_DEGREES (TURN_DEGREES / TURN_RADIANS)
#define DEGREES_RADIANS(degrees)                                               \
    (((degrees) * TURN_RADIANS) * (1.0F / TURN_DEGREES))
#define EIGHTH_TURN_COSINE 0.70710677F // also the sine of one

#define ANGLE_RADIANS(angle) ((float)(((float)(angle)) * ANGLE_TO_RADIANS))

inline float angle_radians(int angle)
{
    float radians = (float)angle;
    radians *= ANGLE_TO_RADIANS;
    return radians;
}

inline void sin_cos(double radians, float *sine, float *cosine)
{
    *cosine = (float)cos(radians);
    *sine = (float)sin(radians);
}

inline void angle_sin_cos(int angle, float *sine, float *cosine)
{
    sin_cos(angle_radians(angle), sine, cosine);
}

inline void sin_cos_single(float radians, float *sine, float *cosine)
{
    *cosine = cosf(radians);
    *sine = sinf(radians);
}

inline void sin_cos_sine_first(double radians, float *sine, float *cosine)
{
    *sine = (float)sin(radians);
    *cosine = (float)cos(radians);
}

inline void angle_sin_cos_single(int angle, float *sine, float *cosine)
{
    float radians = (float)angle;
    radians = (float)(radians * ANGLE_TO_RADIANS);
    float s = sin(radians);
    float c = cos(radians);
    *sine = s;
    *cosine = c;
}

// convert radians or degrees to integer angles. the default range is 0 to
// ANGLE_TURN - 1. the _unwrapped variants keep whole turns. reciprocal
// multiplication can change rounding

inline int angle_from_radians(float radians)
{
    float angle = radians * ANGLE_TURN;
    FLOAT_DIVIDE(angle, TURN_RADIANS);
    return (int)angle & (ANGLE_TURN - 1);
}
inline int angle_from_radians_by_reciprocal(float radians)
{
    float angle = radians * ANGLE_TURN;
    angle *= 1.0F / TURN_RADIANS;
    return (int)angle & (ANGLE_TURN - 1);
}
inline int angle_from_radians_unwrapped(float radians)
{
    float angle = radians * ANGLE_TURN;
    angle *= 1.0F / TURN_RADIANS;
    return (int)angle;
}

inline int angle_from_degrees(float degrees)
{
    float angle = degrees * ANGLE_TURN;
    FLOAT_DIVIDE(angle, TURN_DEGREES);
    return (int)angle & (ANGLE_TURN - 1);
}
inline int angle_from_degrees_by_reciprocal(float degrees)
{
    float angle = degrees * ANGLE_TURN;
    angle *= 1.0F / TURN_DEGREES;
    return (int)angle & (ANGLE_TURN - 1);
}
inline int angle_from_degrees_negated(float degrees)
{
    float angle = -degrees;
    angle *= ANGLE_TURN;
    angle *= 1.0F / TURN_DEGREES;
    return (int)angle & (ANGLE_TURN - 1);
}
inline int angle_from_degrees_unwrapped(float degrees)
{
    float angle = degrees * ANGLE_TURN;
    angle *= 1.0F / TURN_DEGREES;
    return (int)angle;
}

inline float radians_from_degrees(float degrees)
{
    float radians = degrees * TURN_RADIANS;
    FLOAT_DIVIDE(radians, TURN_DEGREES);
    return radians;
}
inline float degrees_from_radians(float radians)
{
    return (radians * TURN_DEGREES) * (1.0F / TURN_RADIANS);
}

// arc cosine in radians, with input clamped to [-1, 1]
float acos_clamped(float cosine);

// angle_in_sectors mask bits for quarter turns centred on n / 4 turns, n = 0
// through 3
#define ANGLE_SECTOR_QUARTER_ABOUT(n) (0x1 << (n))
// the quarter of a turn that starts at n / 4 of a turn, for n from 0 to 3
#define ANGLE_SECTOR_QUARTER_FROM(n) (0x10 << (n))
// the eighth of a turn centred on n / 8 of a turn, for n from 0 to 7
#define ANGLE_SECTOR_EIGHTH_ABOUT(n) (((n) & 1 ? 0x1000 : 0x100) << ((n) >> 1))
// discard whole turns before testing the sector mask
int angle_in_sectors(int angle, unsigned short mask);

// the bands of angle_in_bands's mask
#define ANGLE_BAND_SIXTH 0x1 // <= 60 degrees, including negative angles
#define ANGLE_BAND_THIRD 0x4 // past a sixth of a turn, up to a third
#define ANGLE_BAND_BEYOND 0x8 // past a third of a turn
// test the band mask without discarding whole turns
int angle_in_bands(int angle, int mask);

// the bands of a direction's lean from straight up
#define TILT_BAND_UP 0 // up to a sixth of a turn
#define TILT_BAND_LEVEL 1 // past a sixth, up to a third
#define TILT_BAND_DOWN 2 // past a third
// return the TILT_BAND_ of direction, which is three floats
int direction_tilt_band(const float *direction);

#endif
