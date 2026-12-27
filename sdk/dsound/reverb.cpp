// I3DL2 reverb parameters, source levels and filters

#include <dsound.h>
#include <math.h>
#include <stdlib.h>
#include <windef.h>
#include <winnt.h>
#include "dsound/section.h"
#include "dsound/arithmetic.h"
#include "dsound/ds3d.h"
#include "dsound/reverb.h"

#define REVERB_SAMPLE_RATE 24000.0F // in samples a second

// 1 with 16 fraction bits, and the most a 16-bit coefficient holds
#define FIXED_16_ONE 65536.0F
#define FIXED_16_MAX 0xffff
// 1 with 23 fraction bits, and the most a 24-bit number holds
#define FIXED_23_ONE 8388608.0F
#define FIXED_23_MAX 0x7fffff

#define TWO_PI 6.28318548F

#define MODAL_DENSITY_MIN 1.0F
#define MODAL_DENSITY_MAX 60.0F
// the modal delays grow from none at the first density to full at the second
#define MODAL_DENSITY_ZERO 0.8F
#define MODAL_DENSITY_FULL 2.5F

// what a reverb loses in its decay time, in hundredths of a decibel
#define DECAY_VOLUME (-6000.0F)

#define ONE_PERCENT 0.01F

#define ROLLOFF_MIN 1e-05F // its volume is DSBVOLUME_MIN

// each tap reads a delay line for one reflection after the first
struct ReverbTap {
    float flLevel; // the reflection's share of the reflections' amplitude
    float unk_4; // never read
    float flDelay; // the reflection's delay, a share of the reverb delay
    // delay line offset in seconds = flStart + flSlope * reverb delay in
    // seconds
    float flStart;
    float flSlope;
};

ReverbTap reverb_taps[REVERB_TAPS] = {
#include "dsound/reverb/reverb_taps.inc"
};

// the sign of each diffusion coefficient
float reverb_diffusion_signs[REVERB_DIFFUSION_COEFFICIENTS / 2][2] = {
#include "dsound/reverb/reverb_diffusion_signs.inc"
};

float unread_396590[4] = {
#include "dsound/reverb/unread_396590.inc"
};

// the modal delays at their full length, in seconds: every pair's first, and
// then every pair's second
float reverb_modal_delays[2][REVERB_MODAL_PAIRS] = {
#include "dsound/reverb/reverb_modal_delays.inc"
};

DWORD unread_3965c0[2] = {
#include "dsound/reverb/unread_3965c0.inc"
};

// @hack link: this file calls its own copy, dsound_float_to_long_local, not
// dsound_float_to_long. functions here compile differently when the body they
// call is out of view
// @asm operand: cvttss2si reads value straight from the stack. the
// _mm_cvtt_ss2si code loads value into a register first
__declspec(noinline) LONG dsound_float_to_long_local(float value)
{
#ifdef NGB_ARM64
    // cvttss2si gives this for what an int can't hold
    return value >= -2147483648.0F && value < 2147483648.0F ? (int)value
                                                            : (-2147483647 - 1);
#else
    // clang-format off
    __asm {
        cvttss2si eax, [esp + 4]
    }
    // clang-format on
#endif
}

// return the amplitude of a volume, 10 to the power lVolume / TENFOLD_VOLUME
float dsound_amplitude_from_volume(LONG lVolume)
{
    float flExponent = lVolume * (1.0F / TENFOLD_VOLUME);
    float flLog2Of10 = 3.32192802F;
    float flOne = 1.0F;
    float flInteger;
    float flIntegerCopy;
    float flResult;
#ifdef NGB_ARM64
    (void)flOne;
    (void)flInteger;
    (void)flIntegerCopy;
    // the product rounds to 24 bits before its whole part comes out
    flResult = pow(2.0, flLog2Of10 * flExponent);
#else
    // @asm opcode: f2xm1 and fscale
    // clang-format off
    __asm {
        fld flLog2Of10
        fmul flExponent
        frndint
        fst flInteger
        fwait
        fld1
        fscale
        fxch st(1)
        fstp flIntegerCopy
        fld flLog2Of10
        fmul flExponent
        fsub flInteger
        f2xm1
        fadd flOne
        fmulp st(1), st
        fstp flResult
        fwait
    }
    // clang-format on
#endif
    return flResult;
}

void ReverbCalculator::SetModalDensity(float flModalDensity)
{
    float flScale;
    if (flModalDensity < MODAL_DENSITY_FULL) {
        flScale = (flModalDensity - MODAL_DENSITY_ZERO) /
                  (MODAL_DENSITY_FULL - MODAL_DENSITY_ZERO);
    } else {
        flScale = 1.0F;
    }
    for (int i = 0; i < REVERB_MODAL_PAIRS; i++) {
        for (int j = 0; j < 2; j++) {
            m_pParams->aadwModalDelayPairs[i][j] = dsound_float_to_long_local(
                flScale * reverb_modal_delays[j][i] * REVERB_SAMPLE_RATE);
        }
    }
    m_pParams->dwModalDelay =
        dsound_float_to_long_local(flScale * REVERB_SAMPLE_RATE);
}

void ReverbCalculator::SetReflectionsLevel(float flAmplitude)
{
    for (int i = 0; i < REVERB_TAPS; i++) {
        m_pParams->alReflectionsLevel[i] = dsound_float_to_long_local(
            flAmplitude * reverb_taps[i].flLevel * FIXED_16_ONE);
    }
}

void ReverbCalculator::SetReflectionsDelay(float flSeconds)
{
    m_pParams->adwReflectionsDelay[0] =
        dsound_float_to_long_local(flSeconds * REVERB_SAMPLE_RATE);
}

void ReverbCalculator::SetReverbLevel(float flAmplitude)
{
    // @hack redundant: SetReverbLevel converts flLevel once for lReverbLevel
    // and again for unk_1a0. one result can fill both fields
    float flLevel = flAmplitude * FIXED_16_ONE;
    m_pParams->lReverbLevel = dsound_float_to_long_local(flLevel);
    m_pParams->unk_1a0 = dsound_float_to_long_local(flLevel);
}

void ReverbCalculator::SetReverbDelay(float flSeconds)
{
    m_pParams->dwReverbDelay =
        dsound_float_to_long_local(flSeconds * REVERB_SAMPLE_RATE);
    for (int i = 0; i < REVERB_TAPS; i++) {
        m_pParams->adwReflectionsDelay[1 + i] = dsound_float_to_long_local(
            m_pParams->dwReverbDelay * reverb_taps[i].flDelay);
    }
    for (int i = 0; i < REVERB_TAPS; i++) {
        m_pParams->adwReverbTapDelays[i] = dsound_float_to_long_local(
            (reverb_taps[i].flStart + flSeconds * reverb_taps[i].flSlope) *
            REVERB_SAMPLE_RATE);
    }
}

void ReverbCalculator::SetDiffusion(float flDiffusion)
{
    for (int i = 0; i < REVERB_DIFFUSION_COEFFICIENTS / 2; i++) {
        for (int j = 0; j < 2; j++) {
            m_pParams->alDiffusionCoefficients[i * 2 + j] =
                dsound_float_to_long_local(
                    flDiffusion * reverb_diffusion_signs[i][j] * FIXED_23_ONE);
        }
    }
    m_pParams->lDiffusionGain =
        dsound_float_to_long_local(flDiffusion * (FIXED_23_ONE / 5));
    m_pParams->lUndiffusedGain =
        dsound_float_to_long_local((1.0F - flDiffusion) * FIXED_23_ONE);
}

void ReverbCalculator::InitializeParams()
{
    // @hack spelling: round up in three statements rather than one expression
    for (DWORD i = 0; i < REVERB_LINES; i++) {
        m_pParams->aLines[i].dwLength--;
        m_pParams->aLines[i].dwLength /= sizeof(DWORD);
        m_pParams->aLines[i].dwLength++;
    }
    m_pParams->unk_1a4 = 4;
    for (DWORD i = 0; i < REVERB_FILTERS; i++) {
        m_pParams->aFilters[i].unk_0 = 0;
    }
}

void ReverbCalculator::CalculateLowpass(LONG lLevel, LONG lLevelHF,
                                        float flHFReference, float flSampleRate,
                                        float *pflCoefficient, float *pflGain)
{
    double dblAngle = flHFReference / flSampleRate * TWO_PI;
    if (lLevel <= DSBVOLUME_MIN) {
        *pflCoefficient = 0.0F;
        *pflGain = 0.0F;
    } else if (lLevel == 0 && lLevelHF == 0) {
        *pflCoefficient = 0.0F;
        *pflGain = 1.0F;
    } else if (lLevelHF == 0) {
        *pflCoefficient = 0.0F;
        *pflGain = dsound_amplitude_from_volume(lLevel);
    } else {
        double dblGain = dsound_amplitude_from_volume(lLevel);
        // the filter must pass dblPower times as much power at dblAngle as at
        // an angle of 0. a power is an amplitude squared, hence the 2
        double dblPower = dsound_amplitude_from_volume(lLevelHF * 2);
        double dblCos = cos(dblAngle);
        double dblCoefficient =
            (1.0 - dblCos * dblPower -
             sqrt((1.0 - dblCos) * dblPower * 2 -
                  (1.0 - dblCos * dblCos) * dblPower * dblPower)) /
            (1.0 - dblPower);
        *pflCoefficient = (float)dblCoefficient;
        *pflGain = (float)((1.0 - dblCoefficient) * dblGain);
    }
}

// return CalculateLowpass's coefficient alone, with 16 fraction bits
LONG dsound_lowpass_coefficient(LONG lLevel, LONG lLevelHF, float flHFReference,
                                float flSampleRate)
{
    // @hack redundant: three cases produce 0. the third covers the second, so a
    // single combined test is enough
    LONG lCoefficient;
    if (lLevel <= DSBVOLUME_MIN) {
        lCoefficient = 0;
    } else if (lLevel == 0 && lLevelHF == 0) {
        lCoefficient = 0;
    } else if (lLevelHF == 0) {
        lCoefficient = 0;
    } else {
        double dblCos = cos(flHFReference / flSampleRate * TWO_PI);
        double dblPower = dsound_amplitude_from_volume(lLevelHF * 2);
        float flCoefficient =
            (1.0 - dblCos * dblPower -
             sqrt((1.0 - dblCos) * dblPower * 2 -
                  (1.0 - dblCos * dblCos) * dblPower * dblPower)) /
            (1.0 - dblPower);
        if (flCoefficient >= 1.0F) {
            lCoefficient = FIXED_16_MAX;
        } else {
            lCoefficient =
                dsound_float_to_long_local(flCoefficient * FIXED_16_ONE);
        }
    }
    return lCoefficient;
}

void ReverbCalculator::SetRoomFilter(LONG lRoomHF, float flHFReference)
{
    float flCoefficient;
    float flGain;
    CalculateLowpass(0, lRoomHF, flHFReference, APU_SAMPLE_RATE, &flCoefficient,
                     &flGain);
    m_pParams->aFilters[REVERB_ROOM_FILTER].lCoefficient =
        dsound_float_to_long_local(flCoefficient * FIXED_23_ONE);
    m_pParams->aFilters[REVERB_ROOM_FILTER].lGain =
        dsound_float_to_long_local(flGain * FIXED_23_ONE);
}

void ReverbCalculator::SetDecayFilter(ReverbFilter *pFilter, DWORD dwDelay,
                                      float flDecayTime, float flDecayHFRatio,
                                      float flHFReference)
{
    float flLevel = DECAY_VOLUME * (dwDelay / REVERB_SAMPLE_RATE) / flDecayTime;
    LONG lLevel = dsound_float_to_long_local(flLevel);
    if (flDecayHFRatio < 1.0F) {
        flLevel /= flDecayHFRatio;
    }
    LONG lLevelHF = dsound_float_to_long_local(flLevel);
    float flCoefficient;
    float flGain;
    CalculateLowpass(lLevel, lLevelHF - lLevel, flHFReference,
                     REVERB_SAMPLE_RATE, &flCoefficient, &flGain);
    pFilter->lCoefficient =
        dsound_float_to_long_local(flCoefficient * FIXED_23_ONE);
    pFilter->lGain = dsound_float_to_long_local(flGain * FIXED_23_ONE);
}

void dsound_i3dl2_source_levels(float flDistance, float flRoomRolloffFactor,
                                float flHFReference,
                                const I3dl2Source3d *pSource, LONG *plDirect,
                                LONG *plRoom, LONG *plDirectCoefficient,
                                LONG *plRoomCoefficient)
{
    float flRolloff =
        flDistance * pSource->flRoomRolloffFactor * flRoomRolloffFactor;
    float flObstruction =
        pSource->lObstructionHF * pSource->flObstructionLFRatio;
    float flOcclusion = pSource->lOcclusionHF * pSource->flOcclusionLFRatio;
    *plDirect = dsound_float_to_long_local(flObstruction + flOcclusion) +
                pSource->lDirect;
    float flObstructionHF =
        (1.0F - pSource->flObstructionLFRatio) * pSource->lObstructionHF;
    float flOcclusionHF =
        (1.0F - pSource->flOcclusionLFRatio) * pSource->lOcclusionHF;
    LONG lDirectHF =
        dsound_float_to_long_local(flObstructionHF + flOcclusionHF) +
        pSource->lDirectHF;
    if (lDirectHF < DSBVOLUME_MIN) {
        lDirectHF = DSBVOLUME_MIN;
    } else if (lDirectHF > 0) {
        lDirectHF = 0;
    }
    float flRoom = flOcclusion;
    if (flRolloff > 1.0F) {
        LONG lRolloff;
        // @bug logic: treating rolloff as amplitude adds gain as distance
        // increases. flRolloff is already above one, so the ROLLOFF_MIN branch
        // is unreachable
        if (flRolloff <= ROLLOFF_MIN) {
            lRolloff = DSBVOLUME_MIN;
        } else {
            lRolloff =
                dsound_float_to_long_local(log10(flRolloff) * TENFOLD_VOLUME);
        }
        flRoom = lRolloff + flOcclusion;
    }
    *plRoom = dsound_float_to_long_local(flRoom) + pSource->lRoom;
    // @bug logic: the high-frequency calculation adds pSource->lRoom instead of
    // pSource->lRoomHF. nothing reads lRoomHF
    LONG lRoomHF = dsound_float_to_long_local(flOcclusionHF) + pSource->lRoom;
    if (lRoomHF < DSBVOLUME_MIN) {
        lRoomHF = DSBVOLUME_MIN;
    } else if (lRoomHF > 0) {
        lRoomHF = 0;
    }
    *plDirectCoefficient = dsound_lowpass_coefficient(
        0, lDirectHF, flHFReference, APU_SAMPLE_RATE);
    *plRoomCoefficient =
        dsound_lowpass_coefficient(0, lRoomHF, flHFReference, APU_SAMPLE_RATE);
}

void ReverbCalculator::SetDecayFilters(float flDecayTime, float flDecayHFRatio,
                                       float flHFReference)
{
    ReverbFilter filter;
    SetDecayFilter(&filter, m_pParams->dwModalDelay / 4, flDecayTime,
                   flDecayHFRatio, flHFReference);
    for (int i = 0; i < REVERB_QUARTER_COUNT; i++) {
        m_pParams->aFilters[REVERB_QUARTER_FILTERS + i].lCoefficient =
            filter.lCoefficient;
        m_pParams->aFilters[REVERB_QUARTER_FILTERS + i].lGain = filter.lGain;
    }
    SetDecayFilter(&filter, m_pParams->dwModalDelay, flDecayTime,
                   flDecayHFRatio, flHFReference);
    for (int i = 0; i < REVERB_MODAL_COUNT; i++) {
        m_pParams->aFilters[REVERB_MODAL_FILTERS + i].lCoefficient =
            filter.lCoefficient;
        m_pParams->aFilters[REVERB_MODAL_FILTERS + i].lGain = filter.lGain;
    }
    for (int i = 0; i < REVERB_DECAY_COUNT; i++) {
        SetDecayFilter(&m_pParams->aFilters[REVERB_DECAY_FILTERS + i],
                       m_pParams->aLines[REVERB_DECAY_LINES + i].dwLength,
                       flDecayTime, flDecayHFRatio, flHFReference);
    }
}

void ReverbCalculator::Calculate(const I3dl2Listener3d *pListener,
                                 ReverbParams *pParams)
{
    int i;
    DWORD j;
    m_pParams = pParams;
    float flDiffusion = pListener->flDiffusion * ONE_PERCENT;
    float flModalDensity = (2.0F - pListener->flDensity * ONE_PERCENT) *
                           ((pListener->flDecayTime - 1.0F) * 5.0F);
    if (flModalDensity < MODAL_DENSITY_MIN) {
        flModalDensity = MODAL_DENSITY_MIN;
    }
    if (flModalDensity > MODAL_DENSITY_MAX) {
        flModalDensity = MODAL_DENSITY_MAX;
    }
    InitializeParams();
    SetRoomFilter(pListener->lRoomHF, pListener->flHFReference);
    SetReflectionsLevel(dsound_amplitude_from_volume(pListener->lReflections +
                                                     pListener->lRoom));
    SetReflectionsDelay(pListener->flReflectionsDelay);
    SetReverbLevel(
        dsound_amplitude_from_volume(pListener->lReverb + pListener->lRoom));
    SetReverbDelay(pListener->flReverbDelay);
    SetModalDensity(flModalDensity);
    SetDecayFilters(pListener->flDecayTime, pListener->flDecayHFRatio,
                    pListener->flHFReference);
    SetDiffusion(flDiffusion);

    // round each length and delay to a multiple of 4 samples, and then make
    // each length one less
    for (j = 0; j < REVERB_LINES; j++) {
        m_pParams->aLines[j].dwLength =
            (m_pParams->aLines[j].dwLength + 1) & ~3;
    }
    for (i = 0; i < 1 + REVERB_TAPS; i++) {
        m_pParams->adwReflectionsDelay[i] =
            (m_pParams->adwReflectionsDelay[i] + 1) & ~3;
    }
    for (i = 0; i < REVERB_MODAL_PAIRS * 2; i++) {
        m_pParams->adwModalDelays[i] = (m_pParams->adwModalDelays[i] + 1) & ~3;
    }
    m_pParams->dwReverbDelay = (m_pParams->dwReverbDelay + 1) & ~3;
    for (i = 0; i < REVERB_TAPS; i++) {
        m_pParams->adwReverbTapDelays[i] =
            (m_pParams->adwReverbTapDelays[i] + 1) & ~3;
    }
    m_pParams->dwModalDelay = (m_pParams->dwModalDelay + 1) & ~3;
    for (j = 0; j < REVERB_LINES; j++) {
        m_pParams->aLines[j].dwLength--;
    }

    for (i = 1; i < 1 + REVERB_TAPS; i++) {
        m_pParams->adwReflectionsDelay[i] += m_pParams->adwReflectionsDelay[0];
    }
    m_pParams->dwReverbDelay += m_pParams->adwReflectionsDelay[0];

    // measure each pair of modal delays from the second delay in the previous
    // pair. scale both down if the pair exceeds the line length
    DWORD dwPrevious = 0;
    for (i = 0; i < REVERB_MODAL_PAIRS; i++) {
        DWORD dwLast = m_pParams->aadwModalDelayPairs[i][1];
        DWORD dwMax = __max(m_pParams->aadwModalDelayPairs[i][0],
                            m_pParams->aadwModalDelayPairs[i][1]);
        if (dwMax - dwPrevious > m_pParams->aLines[i].dwLength) {
            float flScale = (float)m_pParams->aLines[i].dwLength /
                            (float)(dwMax - dwPrevious);
            m_pParams->aadwModalDelayPairs[i][0] = dsound_float_to_long_local(
                (m_pParams->aadwModalDelayPairs[i][0] - dwPrevious) * flScale);
            m_pParams->aadwModalDelayPairs[i][1] = dsound_float_to_long_local(
                (m_pParams->aadwModalDelayPairs[i][1] - dwPrevious) * flScale);
            for (j = 0; j < 2; j++) {
                m_pParams->aadwModalDelayPairs[i][j] =
                    (m_pParams->aadwModalDelayPairs[i][j] + 1) & ~3;
            }
        } else {
            m_pParams->aadwModalDelayPairs[i][0] -= dwPrevious;
            m_pParams->aadwModalDelayPairs[i][1] -= dwPrevious;
        }
        dwPrevious = dwLast;
    }

    for (i = 0; i < REVERB_TAPS; i++) {
        if (m_pParams->adwReverbTapDelays[i] >
            m_pParams->aLines[REVERB_TAP_LINES + i].dwLength) {
            m_pParams->adwReverbTapDelays[i] =
                m_pParams->aLines[REVERB_TAP_LINES + i].dwLength;
        }
    }
    if (m_pParams->dwModalDelay >
        m_pParams->aLines[REVERB_MODAL_LINE].dwLength) {
        m_pParams->dwModalDelay = m_pParams->aLines[REVERB_MODAL_LINE].dwLength;
    }
    for (i = 0; i < REVERB_DIFFUSION_COEFFICIENTS; i++) {
        if (m_pParams->alDiffusionCoefficients[i] > FIXED_23_MAX) {
            m_pParams->alDiffusionCoefficients[i] = FIXED_23_MAX;
        } else if (m_pParams->alDiffusionCoefficients[i] < -FIXED_23_MAX) {
            m_pParams->alDiffusionCoefficients[i] = -FIXED_23_MAX;
        }
    }

    // turn each delay into bytes
    for (j = 0; j < 1 + REVERB_TAPS; j++) {
        m_pParams->adwReflectionsDelay[j] *= sizeof(DWORD);
    }
    m_pParams->dwReverbDelay *= sizeof(DWORD);
    for (j = 0; j < REVERB_MODAL_PAIRS * 2; j++) {
        m_pParams->adwModalDelays[j] *= sizeof(DWORD);
    }
    for (j = 0; j < REVERB_TAPS; j++) {
        m_pParams->adwReverbTapDelays[j] *= sizeof(DWORD);
    }
    m_pParams->dwModalDelay *= sizeof(DWORD);
}
