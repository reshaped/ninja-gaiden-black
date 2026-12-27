#include "math/ease.h"

// interpolate at t = frame / frames
float ease_at_frame(int curve, int frame, int frames, const float *range)
{
    float t = (float)frame / (float)frames;
    switch (curve) {
    case EASE_IN_CUBIC:
        t = t * t * t;
        break;
    case EASE_IN_SQUARE:
        t = t * t;
        break;
    case EASE_OUT_CUBIC:
        t = 1.0F - (1.0F - t) * (1.0F - t) * (1.0F - t);
        break;
    case EASE_OUT_SQUARE:
        t = 1.0F - (1.0F - t) * (1.0F - t);
        break;
    }
    return (range[1] - range[0]) * t + range[0];
}

float ease(int curve, float t, float from, float to)
{
    switch (curve) {
    case EASE_IN_CUBIC:
        t = t * t * t;
        break;
    case EASE_IN_SQUARE:
        t = t * t;
        break;
    case EASE_OUT_CUBIC:
        t = 1.0F - (1.0F - t) * (1.0F - t) * (1.0F - t);
        break;
    case EASE_OUT_SQUARE:
        t = 1.0F - (1.0F - t) * (1.0F - t);
        break;
    }
    return (to - from) * t + from;
}

int ease_step(Ease *ease, float *out)
{
    if (ease->curve == EASE_NONE) {
        return EASE_STEP_NONE;
    }
    if (ease->last_frame == 0) {
        *out = 0.0F;
        return EASE_STEP_EMPTY;
    }
    int result;
    if (ease->frame > ease->last_frame) {
        ease->frame = ease->last_frame;
        result = EASE_STEP_PAST;
    } else if (ease->frame == ease->last_frame) {
        result = EASE_STEP_LAST;
    } else {
        result = EASE_STEP_BEFORE_LAST;
    }
    *out =
        ease_at_frame(ease->curve, ease->frame, ease->last_frame, ease->range);
    ease->frame++;
    return result;
}
