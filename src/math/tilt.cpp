// measure from straight up. the bands end at 60 and 120 degrees

#include <math.h>
#include "math/angle.h"
#include "math/vector.h"

int direction_tilt_band(const float *direction)
{
    int tilt =
        (int)(atan2(length_xz(direction[0], direction[2]), direction[1]) *
              RADIANS_TO_ANGLE);
    if (tilt <= ANGLE_TURN / 6) {
        return TILT_BAND_UP;
    }
    if (tilt <= ANGLE_TURN / 3) {
        return TILT_BAND_LEVEL;
    }
    return TILT_BAND_DOWN;
}
