// DirectSound measures volume in hundredths of a decibel and pitch in 4096ths
// of an octave
#ifndef DSOUND_ARITHMETIC_H
#define DSOUND_ARITHMETIC_H
#include <math.h>

#include <d3d8types.h>
#include <winnt.h>

// return value truncated toward 0. it must stay out of line: its body reads the
// argument at [esp + 4], where only a call puts it
__declspec(noinline) LONG dsound_float_to_long(float value);
// what a volume gains as its amplitude grows tenfold
#define TENFOLD_VOLUME 2000.0F
// return 0 for amplitude >= 1 and DSBVOLUME_MIN for amplitude <= 0. positive
// amplitudes below 0.00001 can yield volumes below DSBVOLUME_MIN
LONG dsound_volume_from_amplitude(float amplitude);
// return the pitch of a frequency ratio, which must be positive, unchecked
LONG dsound_ratio_to_pitch(float ratio);
#define OCTAVE_PITCH 4096
// voice pitch limits
#define PITCH_MIN (-32767)
#define PITCH_MAX 0x1fff
// in samples a second. data of this frequency plays at a pitch of 0
#define APU_SAMPLE_RATE 48000

// @hack spelling: the compiler emits calls to dsound_vector_length even with
// the inline definition here instead of a separate definition in hrtf.cpp
inline float dsound_vector_length(const D3DVECTOR *v)
{
    return sqrt(v->x * v->x + v->y * v->y + v->z * v->z);
}
// scale *v to a length of 1, and return the length it had. a zero vector stays
// as it is, and returns 0. a vector with a component of FLT_MAX also stays as
// it is, and returns FLT_MAX
float dsound_vector_normalize(D3DVECTOR *v);
// set *pResult to b x a. with listener front as a and top as b, the result
// points right
void dsound_cross_product(const D3DVECTOR *a, const D3DVECTOR *b,
                          D3DVECTOR *pResult);

#endif
