// fit a power curve for fixed-function lighting

#include "d3d8/math.h"
#include "d3d8/section.h"

#define LN_2 0.6931472F

// entry i in each table corresponds to power = 2^(i/3)
#define POWER_CURVE_ENTRIES 32
#define POWER_ENTRIES_PER_OCTAVE 3.0F

// for nonzero power below one, *first = -((1/64)^(1/power))
#define LN_ONE_64TH (-6.0F * LN_2)

float power_curve_second[POWER_CURVE_ENTRIES] = {
#include "d3d8/math/power/power_curve_second.inc"
};

float power_curve_first[POWER_CURVE_ENTRIES] = {
#include "d3d8/math/power/power_curve_first.inc"
};

void __stdcall power_curve_fit(float power, float *first, float *second)
{
    if (power < 1.0F) {
        float root;
        if (power == 0.0F) {
            root = 0.0F;
        } else {
            root = float_exp(LN_ONE_64TH / power);
        }
        *first = -root;
        *second = 1.0F - (1.0F - root) * power;
    } else {
#ifdef NGB_ARM64
        // float_log would round the logarithm. on the x87 the product is the
        // first to round
        float position = log(power) * (POWER_ENTRIES_PER_OCTAVE / LN_2);
#else
        float position = float_log(power) * (POWER_ENTRIES_PER_OCTAVE / LN_2);
#endif
        int entry = float_truncate(position);
#ifdef NGB_ARM64
        if (entry < 0 || entry >= POWER_CURVE_ENTRIES - 1) {
            __builtin_trap();
        }
#endif
        float high = position - entry;
        float low = 1.0F - high;
        // @bug memory: near 2^(31/3), about 1290, entry reaches 31 and entry +
        // 1 exceeds both tables. reads past power_curve_second reach
        // power_curve_first, then the data that follows
        *first = low * power_curve_first[entry] +
                 high * power_curve_first[entry + 1];
        *second = low * power_curve_second[entry] +
                  high * power_curve_second[entry + 1];
    }
}
