// effect lights fade over a fixed lifetime. object lights flicker by scaling
// their original colour with three sine waves

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "game/play.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/feature.h"
#include "object/state.h"
#include "unit/unit.h"

#define LEASE_FADES 8
#define LIGHT_FLICKERS 8

struct LeaseFade {
    int used;
    int lease; // light lease or -1 if allocation failed
    unsigned int steps; // original lifetime in steps
    D3DVECTOR color; // starting colour
};

struct LightFlicker {
    int used;
    float color[3]; // colour before modulation
    // phases in 65536ths of a turn
    int phases[3];
    ObjectState *state; // owner
};

// light record at feature[3] in section 1
struct LeaseFadeRecord {
    D3DVECTOR color;
    char pad_c[4];
    float point[3]; // in the object's space
    char pad_1c[4];
    float attenuation[3]; // same order as PointLight
    float range;
};

LeaseFade lease_fades[LEASE_FADES] = {0};

LightFlicker light_flickers[LIGHT_FLICKERS] = {0};

void light_flicker_take(int index, int *feature);
void light_flicker_release(int index);

void object_lights_reset(void)
{
    for (int i = 0; i < LEASE_FADES; i++) {
        lease_fades[i].used = 0;
    }
    for (int i = 0; i < LIGHT_FLICKERS; i++) {
        light_flickers[i].used = 0;
        light_flickers[i].state = 0;
    }
}

int *lease_fade_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    ModelFile *file = units[index].file;
    unsigned int start_step = feature[1];
    int steps = feature[2];
    LeaseFadeRecord *record =
        (LeaseFadeRecord *)model_file_section_1_at(file, feature[3]);
    if (world_paused) {
        return feature + FEATURE_WORDS;
    }
    if (state->move_steps == start_step) {
        LeaseFade *fade = lease_fades;
        for (unsigned int i = 0; i < LEASE_FADES; i++, fade++) {
            if (!fade->used) {
                fade->used = 1;
                PointLight light;
                Vector position;
                light.color[0] = record->color.x;
                light.color[1] = record->color.y;
                light.color[2] = record->color.z;
                point_transform_inline(&position.x, record->point,
                                       &matrix_current);
                light.position[0] = position.x;
                light.position[1] = position.y;
                light.position[2] = position.z;
                floats3_copy(light.attenuation, record->attenuation);
                light.range = record->range;
                light.priority = 0;
                light.group = 1;
                // @bug logic: allocation failure gives lease -1.
                // effect_light_steps_left returns zero for it, so the negative
                // lifetime test never frees this slot. only object_lights_reset
                // clears it
                fade->lease = effect_light_take(&light, steps);
                fade->color.x = record->color.x;
                fade->color.y = record->color.y;
                fade->color.z = record->color.z;
                fade->steps = steps;
                break;
            }
        }
    }
    LeaseFade *fade = lease_fades;
    for (unsigned int i = 0; i < LEASE_FADES; i++, fade++) {
        if (fade->used) {
            int left = effect_light_steps_left(fade->lease);
            if (left < 0) {
                fade->used = 0;
            } else {
                float share = (float)left / (float)fade->steps;
                share *= share;
                effect_light_set_color(fade->lease, share * fade->color.x,
                                       share * fade->color.y,
                                       share * fade->color.z);
            }
        }
    }
    return feature + FEATURE_WORDS;
}

int *light_flicker_feature_take(int index, int *feature)
{
    light_flicker_take(index, feature);
    return feature + FEATURE_WORDS;
}

// phase increments per step
#define FLICKER_RATE_0 0x1555
#define FLICKER_RATE_1 0x2d8
#define FLICKER_RATE_2 0xccc

int *light_flicker_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    if (world_paused) {
        return feature + FEATURE_WORDS;
    }
    if (units[index].light.on == 0) {
        light_flicker_take(index, feature);
    }
    LightFlicker *flicker = light_flickers;
    for (unsigned int i = 0; i < LIGHT_FLICKERS; i++, flicker++) {
        if (flicker->used && flicker->state == state) {
            flicker->phases[0] += FLICKER_RATE_0;
            flicker->phases[1] += FLICKER_RATE_1;
            flicker->phases[2] += FLICKER_RATE_2;
            // from about 0.62 to 1.06
            float scale =
                (sin(flicker->phases[0] * ANGLE_TO_RADIANS) * 0.0625F +
                 0.9375F) *
                (sin(flicker->phases[1] * ANGLE_TO_RADIANS) * 0.125F + 0.875F) *
                (sin(flicker->phases[2] * ANGLE_TO_RADIANS) * 0.0625F + 1.0F);
            float *color = units[index].light.color;
            color[0] = scale * flicker->color[0];
            color[1] = scale * flicker->color[1];
            color[2] = scale * flicker->color[2];
            return feature + FEATURE_WORDS;
        }
    }
    return feature + FEATURE_WORDS;
}

int *light_flicker_feature_release(int index, int *feature)
{
    light_flicker_release(index);
    return feature + FEATURE_WORDS;
}

void light_flicker_take(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    LightFlicker *flicker = light_flickers;
    for (unsigned int i = 0; i < LIGHT_FLICKERS; i++, flicker++) {
        if (!flicker->used) {
            flicker->state = state;
            ModelFile *file = units[index].file;
            flicker->used = 1;
            UnitLight *light =
                (UnitLight *)model_file_section_1_at(file, feature[3]);
            units[index].light = *light;
            floats3_copy(flicker->color, light->color);
            flicker->phases[0] = rand();
            flicker->phases[1] = rand();
            flicker->phases[2] = rand();
            return;
        }
    }
}

void light_flicker_release(int index)
{
    ObjectState *state = &object_states[units[index].record];
    units[index].light.on = 0;
    LightFlicker *flicker = light_flickers;
    for (unsigned int i = 0; i < LIGHT_FLICKERS; i++, flicker++) {
        if (flicker->used && flicker->state == state) {
            flicker->used = 0;
            flicker->state = 0;
            return;
        }
    }
}
