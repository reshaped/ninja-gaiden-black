// a time in steps split into hours, minutes, seconds and hundredths

#include <math.h>
#include "game/frame.h"
#include "math/float.h"
#include "ui/digits.h"

void time_split(unsigned int time, unsigned short *hours,
                unsigned short *minutes, unsigned short *seconds,
                unsigned short *hundredths)
{
    unsigned int second_steps = steps_per_second;
    unsigned int minute_steps = second_steps * 60;
    unsigned int hour_steps = minute_steps * 60;
    unsigned short hour_count = time / hour_steps;
    time -= hour_count * hour_steps;
    if (hours) {
        *hours = hour_count;
    }
    unsigned short minute_count = time / minute_steps;
    time -= minute_count * minute_steps;
    if (minutes) {
        *minutes = minute_count;
    }
    unsigned short second_count = time / second_steps;
    time -= second_count * second_steps;
    if (seconds) {
        *seconds = second_count;
    }
    unsigned short hundredth_count =
        float_to_int(floor(time * (100.0F / second_steps)));
    if (hundredths) {
        *hundredths = hundredth_count;
    }
}
