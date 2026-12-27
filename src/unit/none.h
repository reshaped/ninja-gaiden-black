// what the xbox reads from units[UNIT_NONE], 191 records past the last unit.
// trails lies there, so these values are known. the arm64 build has other data
// at that address and asks here instead
#ifndef UNIT_NONE_H
#define UNIT_NONE_H
#ifdef NGB_ARM64
#include "effect/trail.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the family and the motion fall in a sample's padding, which stays 0
#define UNIT_NONE_FAMILY UNIT_CHARACTER
#define UNIT_NONE_MOTION 0

// the low half of trails[15].samples[0]'s address on the xbox
// (config/symbols.txt), and the size of a sample there
#define TRAIL_15_SAMPLES_LOW 0x4180
#define XBOX_TRAIL_SAMPLE 0x120

// the low half of trails[15].samples[10].next. it is CHAR_RYU's 0 until a
// sixteenth trail runs, and no kind after that
inline unsigned short unit_none_kind(void)
{
    const Trail &trail = trails[15];
    const TrailSample *next = trail.samples[10].next;
    return next ? (unsigned short)(TRAIL_15_SAMPLES_LOW +
                                   (next - trail.samples) * XBOX_TRAIL_SAMPLE)
                : 0;
}

// velocities[2] lies on a vertex of the fifteenth trail, 0 until that trail
// draws as many
inline const Vector *unit_none_last_velocity(void)
{
    return (const Vector *)&trails[14].vertices[459];
}
#endif
#endif
