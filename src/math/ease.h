#ifndef MATH_EASE_H
#define MATH_EASE_H

// each curve maps progress t to a fraction of the range. unknown curves default
// to EASE_LINE
#define EASE_LINE 0 // t
#define EASE_IN_CUBIC 1 // t cubed, slow start
#define EASE_IN_SQUARE 2 // t squared
#define EASE_OUT_CUBIC 3 // 1 - (1 - t) cubed, slow finish
#define EASE_OUT_SQUARE 4 // 1 - (1 - t) squared
// ease_step skips EASE_NONE. ease treats it as EASE_LINE
#define EASE_NONE 5

// ease_step return values
#define EASE_STEP_BEFORE_LAST 0x1 // before the last frame
#define EASE_STEP_LAST 0x2 // reached the last frame
#define EASE_STEP_PAST 0x4 // repeated the last frame
#define EASE_STEP_NONE 0x8 // EASE_NONE leaves the output untouched
#define EASE_STEP_EMPTY 0x10 // no frames, wrote zero

struct Ease {
    int curve; // an EASE_ curve
    int frame; // next frame, starting at 0
    int last_frame; // inclusive, 0 means no frames
    float range[2]; // first and last values
};

// interpolate between the endpoints at t along the selected curve
float ease(int curve, float t, float from, float to);
inline float ease_inline(int curve, float t, float from, float to)
{
    switch (curve) {
    case EASE_IN_CUBIC:
        t = t * t * t;
        break;
    case EASE_IN_SQUARE:
        t = t * t;
        break;
    case EASE_OUT_CUBIC: {
        float u = 1.0F - t;
        t = 1.0F - u * u * u;
        break;
    }
    case EASE_OUT_SQUARE: {
        float u = 1.0F - t;
        t = 1.0F - u * u;
        break;
    }
    }
    return (to - from) * t + from;
}
// write the current value to out, advance one frame and return an EASE_STEP_
// code. calls past the end repeat the last value
int ease_step(Ease *ease, float *out);

// add 0 through 15 to EASE_POWER_IN or EASE_POWER_OUT to select exponents 2
// through 17. other modes default to EASE_POWER_LINE
#define EASE_POWER_LINE 0 // t
#define EASE_POWER_IN 0x10 // t to the power
#define EASE_POWER_OUT 0x20 // 1 - (1 - t) to the power
// interpolate between range[0] and range[1] at t
float ease_power(int mode, float t, const float *range);

#endif
