#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include "render/graphics.h"

// the levels of each channel of a D3DGAMMARAMP
#define GAMMA_LEVELS 256

float gamma_contrast;

float gamma;

float gamma_brightness;

D3DGAMMARAMP gamma_ramp;

void gamma_set(float gamma, float contrast, float brightness)
{
    ::gamma = gamma;
    gamma_contrast = contrast;
    gamma_brightness = brightness;
    gamma_ramp_build();
    D3DDevice_SetGammaRamp(D3DSGR_CALIBRATE, &gamma_ramp);
}

void gamma_ramp_build(void)
{
    float power = 1.0F / gamma;
    float scale = (gamma_contrast + 50.0F) * 0.02F;
    float offset = gamma_brightness / GAMMA_LEVELS;
    for (int i = 0; i <= GAMMA_LEVELS - 1; i++) {
        int level =
            (int)((pow(i / (float)GAMMA_LEVELS, power) * scale + offset) *
                  GAMMA_LEVELS);
        if (level < 0) {
            level = 0;
        } else if (level > GAMMA_LEVELS - 1) {
            level = GAMMA_LEVELS - 1;
        }
        gamma_ramp.red[i] = level;
        gamma_ramp.green[i] = level;
        gamma_ramp.blue[i] = level;
    }
}
