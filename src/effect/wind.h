// the wind, which blows, falls calm and blows again. lengths and periods are in
// steps. angles count ANGLE_TURN to a whole turn
#ifndef EFFECT_WIND_H
#define EFFECT_WIND_H

#include "math/vector.h"

enum WindPhase { WIND_CALM, WIND_BLOWING };

#define WIND_SAMPLES 32 // a power of 2

// wave shapes scale the amplitude over one period. a zero period produces zero
// for every shape
#define WIND_WAVE_NONE 0
#define WIND_WAVE_COSINE 1 // 0.5 at either end, 1.5 in the middle
#define WIND_WAVE_TRIANGLE 2 // 0 at either end, up to 1 in the middle
#define WIND_WAVE_SINE_HUMPS 3 // two round humps, from 0 up to 1
#define WIND_WAVE_SHARP_HUMPS 4 // two pointed humps, from 0 up to 1
#define WIND_WAVE_RISE 5 // from 0 up to 1 over the first half, then 0
#define WIND_WAVE_SQUARE 6 // 1 over the first half, then 0

// what wind_start takes. each field sets the Wind field of the same name. a
// value drawn at random is its _least plus a random part below its _spread
struct WindSettings {
    float strength;
    unsigned char gust_shape; // a WIND_WAVE_ shape
    float gust_amount_least;
    short gust_period_least;
    float gust_amount_spread;
    short gust_period_spread;
    unsigned char wave_shape; // a WIND_WAVE_ shape
    float wave_amount;
    short wave_period;
    short tilt;
    short turn;
    short tilt_swing;
    short tilt_period;
    short turn_swing;
    unsigned short turn_period;
    unsigned short blow_steps_least;
    unsigned short blow_steps_spread;
    short calm_steps_least;
    short calm_steps_spread;
};

// tilt and turn set the wind direction. add the gust and wave to strength and
// clamp the result at zero for the magnitude. samples are zero during a calm.
//
// calm_steps_least and calm_steps_spread set the duration of each calm and the
// first blow. subsequent blows use blow_steps_least and blow_steps_spread. a
// blow continues past its duration until its magnitude drops to 0.001. setting
// both calm durations to zero prevents a blow from ending. setting both blow
// durations to zero prevents a calm from ending
struct Wind {
    unsigned char blowing;
    // set by wind_start(NULL), until the next unpaused wind_step or the next
    // wind_start with settings. wind_read gives 0 while it is set
    unsigned char stopped;
    unsigned char gust_shape;
    unsigned char wave_shape;
    short gust_period_least;
    short gust_period_spread;
    short gust_period; // drawn anew, as gust_amount is, when the gust ends
    short gust_time; // the steps into gust_period
    short wave_period;
    short wave_time;
    float strength;
    float gust_amount_least;
    float gust_amount_spread;
    float gust_amount;
    float wave_amount;
    int unk_24;
    unsigned short tilt; // up from level
    unsigned short turn; // about y, from z toward x
    // over tilt_period, the wind swings from tilt_swing / 2 below tilt to as
    // far above it and back. for a period of 0 or 1 it stays at tilt
    unsigned short tilt_swing;
    short tilt_time;
    short tilt_period;
    unsigned short turn_swing; // same oscillation centred on turn
    short turn_time;
    short turn_period;
    short blow_steps_least;
    short blow_steps_spread;
    short calm_steps_least;
    short calm_steps_spread;
    short phase_time; // the steps into the blow or the calm
    short phase_length;
};

extern Wind wind;
extern Vector wind_samples[WIND_SAMPLES]; // the last steps' samples
extern int wind_sample_next; // where the next sample goes

// start the default wind. wind_read gives 0 until the next unpaused wind_step,
// which steps the wind WIND_SAMPLES times. the call does nothing while
// wind_saved is set
void wind_reset(void);
// step the wind and write its next sample, unless world_paused is set
void wind_step(void);
// start a wind of settings blowing, or stop the wind if they are null
void wind_start(const WindSettings *settings);
// read sample back into x, y and z. zero selects the newest sample and
// WIND_SAMPLES - 1 the oldest. stopped wind returns zero. leave w unchanged
void wind_read(Vector *out, int back);
// wind_read(out, 0)
//
// @hack redundant: the sample is added to vector_zero and the sum copied,
// though one copy of the sample is enough
inline void wind_read_newest_inline(Vector *out)
{
    if (wind.stopped) {
        out->x = out->y = out->z = 0.0F;
    } else {
        Vector sum;
        sum.x = vector_zero.x;
        sum.y = vector_zero.y;
        sum.z = vector_zero.z;
        Vector *sample =
            &wind_samples[(wind_sample_next - 1) & (WIND_SAMPLES - 1)];
        sum.x += sample->x;
        sum.y += sample->y;
        sum.z += sample->z;
        out->x = sum.x;
        out->y = sum.y;
        out->z = sum.z;
    }
}

#endif
