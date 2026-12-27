// The SDK's small floating point routines against numbers worked out from their
// Xbox instructions. The inputs are synthetic.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <d3d8types.h>
#include <utility>
#include "d3d8/math.h"

extern float power_curve_first[32];
extern float dsound_amplitude_from_volume(LONG volume);

// A logarithm rounded before the product would put a power of 16 on entry 12.
// The curve is made up here.
static void check_power_curve()
{
    const float below = std::exchange(power_curve_first[11], 0.0F);
    const float above = std::exchange(power_curve_first[12], 1.0F);
    float first, second;
    power_curve_fit(16.0F, &first, &second);
    assert(first == 0x1.ffffep-1F);
    power_curve_first[11] = below;
    power_curve_first[12] = above;
}

// The exponent rounds before its whole part comes out.
static void check_amplitudes()
{
    assert(dsound_amplitude_from_volume(0) == 1.0F);
    assert(dsound_amplitude_from_volume(-1234) == 0x1.eeafb6p-3F);
    assert(dsound_amplitude_from_volume(-3000) == 0x1.030dcp-5F);
    assert(dsound_amplitude_from_volume(-6000) == 0x1.0624d4p-10F);
}

void check_device_math()
{
    // A negative determinant exercises the sign restored after reciprocal
    // square root. The translation must also move to the inverse frame.
    D3DMATRIX matrix{};
    matrix._11 = -2;
    matrix._22 = 4;
    matrix._33 = matrix._44 = 1;
    matrix._41 = 6;
    matrix._42 = 8;
    assert(d3d_matrix_invert(&matrix, &matrix, 1) == 0);
    const float inverse[4][4] = {
        {-.5F, 0, 0, 0}, {0, .25F, 0, 0}, {0, 0, 1, 0}, {3, -2, 0, 1}};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            assert(std::abs(matrix.m[i][j] - inverse[i][j]) < 1e-5F);
        }
    }
    assert(float_cosine(0x1.451c16p+0F) == 0x1.2f6e5p-2F);
    assert(float_cosine(0x1.b52b0ep-1F) == 0x1.506e22p-1F);
    assert(float_log(1.0F) == 0.0F && float_log(8.0F) == 0x1.0a2b24p+1F);
    // Each step of the exponential rounds, so the last bits are not the exact
    // result's.
    assert(float_exp(-0x1.d59a0cp+2F) == 0x1.5521bep-11F);
    assert(float_exp(0x1.6613f8p+0F) == 0x1.0334ep+2F);
    assert(float_exp(-0x1.1d8768p+3F) == 0x1.17962p-13F);
    assert(float_exp(0.0F) == 1.0F);
    // So does each step of the reciprocal root. The refinement's constants are
    // made up here.
    const float scale = reciprocal_sqrt_scale, base = reciprocal_sqrt_base;
    reciprocal_sqrt_scale = 0.53F;
    reciprocal_sqrt_base = 1.53F;
    assert(reciprocal_sqrt(0x1.a1aaeap+5F) == 0x1.1b609cp-3F);
    assert(reciprocal_sqrt(0x1.86496ap+8F) == 0x1.9e8f9ap-5F);
    assert(reciprocal_sqrt(0x1.03b2cep+9F) == 0x1.676516p-5F);
    assert(reciprocal_sqrt(0x1.04a7ccp+8F) == 0x1.fb683p-5F);
    reciprocal_sqrt_scale = scale;
    reciprocal_sqrt_base = base;
    check_power_curve();
    check_amplitudes();
    std::puts("The SDK's cosine, logarithm, exponential, reciprocal root, "
              "power curve and amplitudes kept the console's rounding");
}
