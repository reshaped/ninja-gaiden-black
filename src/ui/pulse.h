// a level swinging between two values, to pulse screens' colours and sizes
#ifndef UI_PULSE_H
#define UI_PULSE_H

// return the level at time, in steps, of a swing from start_level to half_level
// in half_steps, and back in as many. it is rounded to a whole number.
// half_steps must not be 0, and time and both levels must not be negative
inline int pulse(int time, int start_level, int half_level, int half_steps)
{
    float slope = (float)(start_level - half_level) / (float)half_steps;
    int phase = time % (half_steps * 2);
    int distance =
        phase - half_steps > 0 ? phase - half_steps : -(phase - half_steps);
    float offset = (float)distance * slope;
    return (int)(((offset + (float)half_level) * 10.0F + 5.0F) * 0.1F);
}

#endif
