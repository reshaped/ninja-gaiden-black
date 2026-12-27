// the pulls that draw a bouncing piece's spins toward rest, and the wrap of
// an angle into one turn about 0

#include <math.h>
#include "debris/kinds.h"
#include "math/angle.h"
#include "math/float_quotient.h"

#define SPIN_DAMP_PULLS 3.0F

// @hack spelling: both arms of the margin test check the sign of spin. a single
// sign check could come before that test
float spin_pull_to_half_turns(float radians, float spin, float pull,
                              float factor)
{
    float result;
    int angle = angle_from_radians(radians);
    float limit = pull * SPIN_DAMP_PULLS;
    int margin = angle_from_radians(limit);
    if (angle < ANGLE_TURN / 4) {
        if (angle > margin) {
            if (spin < 0.0F) {
                result = spin - pull;
            } else {
                result = spin * factor;
            }
        } else if (spin < 0.0F) {
            result = spin - pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else if (angle < ANGLE_HALF_TURN) {
        if (angle < ANGLE_HALF_TURN - margin) {
            if (spin > 0.0F) {
                result = spin + pull;
            } else {
                result = spin * factor;
            }
        } else if (spin > 0.0F) {
            result = spin + pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else if (angle < ANGLE_TURN * 3 / 4) {
        if (angle > ANGLE_HALF_TURN + margin) {
            if (spin < 0.0F) {
                result = spin - pull;
            } else {
                result = spin * factor;
            }
        } else if (spin < 0.0F) {
            result = spin - pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else {
        if (angle < ANGLE_TURN - margin) {
            if (spin > 0.0F) {
                result = spin + pull;
            } else {
                result = spin * factor;
            }
        } else if (spin > 0.0F) {
            result = spin + pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    }
    return result;
}

// @hack spelling: both arms of the margin test check the sign of spin. a single
// sign check could come before that test
float spin_pull_to_zero(float radians, float spin, float pull, float factor)
{
    float result;
    int angle = angle_from_radians(radians);
    float limit = pull * SPIN_DAMP_PULLS;
    int margin = angle_from_radians(limit);
    if (angle < ANGLE_TURN / 4) {
        if (angle > margin) {
            if (spin < 0.0F) {
                result = spin - pull;
            } else {
                result = spin * factor;
            }
        } else if (spin < 0.0F) {
            result = spin - pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else if (angle < ANGLE_HALF_TURN) {
        // @bug logic: on either side of a half turn, speed_damp can stop a slow
        // spin heading toward the half turn. zero spin stays zero, so the angle
        // sticks near a half turn instead of returning to zero
        if (angle < ANGLE_HALF_TURN - margin) {
            if (spin < 0.0F) {
                result = spin - pull;
            } else {
                result = spin * factor;
            }
        } else if (spin < 0.0F) {
            result = spin - pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else if (angle < ANGLE_TURN * 3 / 4) {
        if (angle > ANGLE_HALF_TURN + margin) {
            if (spin > 0.0F) {
                result = spin + pull;
            } else {
                result = spin * factor;
            }
        } else if (spin > 0.0F) {
            result = spin + pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    } else {
        if (angle < ANGLE_TURN - margin) {
            if (spin > 0.0F) {
                result = spin + pull;
            } else {
                result = spin * factor;
            }
        } else if (spin > 0.0F) {
            result = spin + pull;
        } else {
            result = speed_damp(spin, limit, factor);
        }
    }
    return result;
}

float angle_wrap_pi(float radians)
{
    float turns = FLOAT_QUOTIENT((radians + HALF_TURN_RADIANS), TURN_RADIANS);
    return (turns - floor(turns)) * TURN_RADIANS - HALF_TURN_RADIANS;
}
