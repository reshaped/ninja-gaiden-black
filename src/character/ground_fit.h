// fit a plane to six samples per side of CHAR_TANK. all tanks share the most
// recent fit
#ifndef CHARACTER_GROUND_FIT_H
#define CHARACTER_GROUND_FIT_H

#include "math/vector.h"

struct Unit;

#define GROUND_FIT_SAMPLES 12

struct GroundFit {
    unsigned char met[GROUND_FIT_SAMPLES]; // 1 for a sample that met ground
    // ground height relative to the sample, negative below
    float heights[GROUND_FIT_SAMPLES];
    float mean; // average hit height or 0
    Vector normal; // world normal or straight up if no hits
};

extern GroundFit ground_fit;
// twice the horizontal distance to each sample
extern float ground_fit_spans[GROUND_FIT_SAMPLES];

// initialize spans before measuring the first fit
void ground_fit_reset(void);
// measure using the pose at step start. inactive units keep the last fit.
// move 0 and slot 4 also preserve it unless move_restart is set
void ground_fit_measure_current(void);
// copy the normal to both outputs, preserving w
void ground_fit_normal_get(Vector *a, Vector *b);
// project the mean point onto the character's local y axis. write three floats
// to point. always returns 1
int unit_ground_fit_point(Unit *unit, float *point);
// resample the previous pose. reset the mean to zero and normal to vertical.
// return 0 without sampling for non-tanks
int ground_fit_measure(Unit *unit);
// write one height relative to the mean per sample, zero for misses. return 0
// without writing for non-tanks
int ground_fit_heights_get(float *heights, Unit *unit);

#endif
