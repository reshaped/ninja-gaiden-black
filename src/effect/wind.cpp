// the wind, and the waves its size is made of

#include <math.h>
#include <stdlib.h>
#include "effect/wind.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "scene/scene.h"

// return a random int from 0 to range - 1, or 0 for a range of 0
inline int random_modulo(int range)
{
    if (range) {
        return rand() % range;
    }
    return 0;
}

float wind_wave(unsigned char shape, short period, short time, float amount);

// return an angle's offset from its middle at time, as Wind.tilt_swing says
static inline int wind_swing(int time, int period, int swing)
{
    int offset = 0;
    int half = period / 2;
    if (half) {
        if (time >= half) {
            time = period - time - 1;
        }
        offset = (int)(((float)time / (float)half - 0.5F) * (float)swing);
    }
    return offset;
}

WindSettings wind_default = {
#include "effect/wind/wind_default.inc"
};

Vector wind_samples[WIND_SAMPLES];

int wind_samples_refill; // the next wind_step writes all of wind_samples

int wind_sample_next;

Wind wind;

int unread_d52aa0;

void wind_reset()
{
    if (wind_saved) {
        return;
    }
    wind_start(&wind_default);
    Vector *sample = wind_samples;
    for (int i = 0; i < WIND_SAMPLES; i++, sample++) {
        sample->x = 0.0F;
        sample->y = 0.0F;
        sample->z = 0.0F;
    }
    wind_sample_next = 0;
    wind_samples_refill = 1;
    unread_d52aa0 = 0;
}

#define BLOW_END_SIZE 0.001F

void wind_step()
{
    if (world_paused) {
        return;
    }
    wind.stopped = 0;
    int count;
    if (wind_samples_refill) {
        wind_samples_refill = 0;
        count = WIND_SAMPLES;
    } else {
        count = 1;
    }
    for (int i = 0; i < count; i++) {
        switch (wind.blowing) {
        case WIND_CALM: {
            Vector *sample = &wind_samples[wind_sample_next];
            sample->x = 0.0F;
            sample->y = 0.0F;
            sample->z = 0.0F;
            wind_sample_next = (wind_sample_next + 1) & (WIND_SAMPLES - 1);
            if (wind.blow_steps_least || wind.blow_steps_spread) {
                wind.phase_time++;
                if (wind.phase_time >= wind.phase_length) {
                    wind.phase_time = 0;
                    // @bug logic: a phase advances only if the next phase has a
                    // nonzero minimum or spread. wind_start also uses the calm
                    // duration for the first blow
                    wind.phase_length = wind.blow_steps_least +
                                        random_modulo(wind.blow_steps_spread);
                    wind.blowing = WIND_BLOWING;
                    wind.gust_time = 0;
                    wind.wave_time = 0;
                }
            }
            break;
        }
        case WIND_BLOWING: {
            float size = wind_wave(wind.gust_shape, wind.gust_period,
                                   wind.gust_time, wind.gust_amount);
            size += wind_wave(wind.wave_shape, wind.wave_period, wind.wave_time,
                              wind.wave_amount);
            size += wind.strength;
            if (size < 0.0F) {
                size = 0.0F;
            }
            wind.gust_time++;
            if (wind.gust_time >= wind.gust_period) {
                wind.gust_time = 0;
                wind.gust_period = wind.gust_period_least +
                                   random_modulo(wind.gust_period_spread);
                wind.gust_amount =
                    wind.gust_amount_least +
                    wind.gust_amount_spread * (rand() / (RAND_MAX + 1.0F));
            }
            wind.wave_time++;
            if (wind.wave_time >= wind.wave_period) {
                wind.wave_time = 0;
            }
            int tilt = wind.tilt + wind_swing(wind.tilt_time, wind.tilt_period,
                                              wind.tilt_swing);
            int turn = wind.turn + wind_swing(wind.turn_time, wind.turn_period,
                                              wind.turn_swing);
            wind.tilt_time++;
            if (wind.tilt_time >= wind.tilt_period) {
                wind.tilt_time = 0;
            }
            wind.turn_time++;
            if (wind.turn_time >= wind.turn_period) {
                wind.turn_time = 0;
            }
            Vector *sample = &wind_samples[wind_sample_next];
            wind_sample_next = (wind_sample_next + 1) & (WIND_SAMPLES - 1);
            float tilt_radians = angle_radians(tilt);
            float level = cos(tilt_radians);
            float turn_radians = angle_radians(turn);
            sample->x = sin(turn_radians) * level * size;
            sample->y = sin(tilt_radians) * size;
            sample->z = cos(turn_radians) * level * size;
            if (wind.calm_steps_least || wind.calm_steps_spread) {
                wind.phase_time++;
                if (wind.phase_time >= wind.phase_length) {
                    if (size <= BLOW_END_SIZE) {
                        wind.phase_time = 0;
                        wind.phase_length =
                            wind.calm_steps_least +
                            random_modulo(wind.calm_steps_spread);
                        wind.blowing = WIND_CALM;
                    } else {
                        wind.phase_time--;
                    }
                }
            }
            break;
        }
        }
    }
}

void wind_start(const WindSettings *settings)
{
    // @hack link: wind_start reaches wind through a pointer although it can
    // name wind directly. the program takes the address of wind nowhere else
    Wind *to = &wind;
    if (!settings) {
        to->blowing = WIND_CALM;
        to->stopped = 1;
        to->strength = 0.0F;
        to->gust_shape = WIND_WAVE_NONE;
        to->wave_shape = WIND_WAVE_NONE;
        return;
    }
    to->blowing = WIND_BLOWING;
    to->stopped = 0;
    to->strength = settings->strength;
    to->gust_shape = settings->gust_shape;
    to->gust_period_least = settings->gust_period_least;
    to->gust_period_spread = settings->gust_period_spread;
    to->gust_period =
        to->gust_period_least + random_modulo(to->gust_period_spread);
    to->gust_time = 0;
    to->gust_amount_least = settings->gust_amount_least;
    to->gust_amount_spread = settings->gust_amount_spread;
    to->gust_amount = to->gust_amount_least +
                      to->gust_amount_spread * (rand() / (RAND_MAX + 1.0F));
    to->wave_shape = settings->wave_shape;
    to->wave_period = settings->wave_period;
    to->wave_time = 0;
    to->wave_amount = settings->wave_amount;
    to->tilt = settings->tilt;
    to->turn = settings->turn;
    to->tilt_swing = settings->tilt_swing;
    to->tilt_time = 0;
    to->tilt_period = settings->tilt_period;
    to->turn_swing = settings->turn_swing;
    to->turn_time = 0;
    to->turn_period = settings->turn_period;
    to->blow_steps_least = settings->blow_steps_least;
    to->blow_steps_spread = settings->blow_steps_spread;
    to->calm_steps_least = settings->calm_steps_least;
    to->calm_steps_spread = settings->calm_steps_spread;
    to->phase_time = 0;
    to->phase_length =
        to->calm_steps_least + random_modulo(to->calm_steps_spread);
}

void wind_read(Vector *out, int back)
{
    if (wind.stopped) {
        out->x = out->y = out->z = 0.0F;
        return;
    }
    // @hack redundant: the sample is added to vector_zero rather than copied
    //
    // @hack link: vector_zero is read through a pointer, not copied with
    // vector_copy3. this holds in place particle_list_step, which has
    // wind_read in line
    Vector *zero = &vector_zero;
    out->x = zero->x;
    out->y = zero->y;
    out->z = zero->z;
    Vector *sample =
        &wind_samples[(wind_sample_next - back - 1) & (WIND_SAMPLES - 1)];
    out->x += sample->x;
    out->y += sample->y;
    out->z += sample->z;
}

// return amount as the WIND_WAVE_ shape has it at time in period. any other
// shape gives amount itself
float wind_wave(unsigned char shape, short period, short time, float amount)
{
    if (period == 0) {
        return 0.0F;
    }
    switch (shape) {
    case WIND_WAVE_NONE:
        amount = 0.0F;
        break;
    case WIND_WAVE_COSINE: {
        int angle = time * ANGLE_TURN / period + ANGLE_HALF_TURN;
        amount *= cos(angle_radians(angle)) * 0.5F + 1.0F;
        break;
    }
    case WIND_WAVE_RISE: {
        // a half turn up to a whole one in the first half of period, and 0 up
        // to a half turn in the second
        unsigned int angle =
            (time * ANGLE_TURN / period - ANGLE_HALF_TURN) & (ANGLE_TURN - 1);
        if (angle < ANGLE_HALF_TURN) {
            amount = 0.0F;
            break;
        }
        amount = amount * (cos(angle_radians(angle)) + 1.0F) * 0.5F;
        break;
    }
    case WIND_WAVE_TRIANGLE: {
        short half = period / 2;
        if (half == 0) {
            break;
        }
        if (time >= half) {
            time = period - time - 1;
        }
        amount *= (float)time / (float)half;
        break;
    }
    case WIND_WAVE_SINE_HUMPS: {
        int angle = time * ANGLE_TURN / period;
        float sine = sin(angle_radians(angle));
        amount *= ABS(sine);
        break;
    }
    case WIND_WAVE_SHARP_HUMPS: {
        int angle = time * ANGLE_TURN / period;
        float cosine = cos(angle_radians(angle));
        amount *= 1.0F - ABS(cosine);
        break;
    }
    case WIND_WAVE_SQUARE:
        if (time > period / 2) {
            amount = 0.0F;
        }
        break;
    }
    return amount;
}
