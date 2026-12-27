// full HRTF processing and audio math helpers

#include <d3d8types.h>
#include <dsound.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include "dsound/section.h"
#include "dsound/arithmetic.h"
#include "dsound/ds3d.h"
#include "dsound/hrtf.h"

// in metres a second
#define SPEED_OF_SOUND 342.0F

// no center output if the absolute azimuth or elevation reaches this many
// degrees
#define CENTER_GAINS 45

// the grid of HRIR pairs, in degrees: azimuths from 0 to 180, and elevations
// from -HRIR_POLE to HRIR_POLE
#define HRIR_AZIMUTHS 61
#define HRIR_AZIMUTH_STEP 3
#define HRIR_ELEVATIONS 31
#define HRIR_ELEVATION_STEP 6
#define HRIR_POLE 90
#define HRIR_ROWS 2222

// below this distance, move the front and rear power split toward 50/50
#define NEAR_METRES 0.5F

// the default listener's right. default_3d_listener holds its front and top
D3DVECTOR default_listener_right = {
#include "dsound/hrtf/default_listener_right.inc"
};

// two tables of amplitudes, by degree. a source's is the product of the entries
// for its azimuth and its elevation. the front pair loses what the first gives,
// and the center plays what the second gives
FLOAT center_front_pair_gains[CENTER_GAINS] = {
#include "dsound/hrtf/center_front_pair_gains.inc"
};

FLOAT center_gains[CENTER_GAINS] = {
#include "dsound/hrtf/center_gains.inc"
};

// the HRIRs. a grid point has two: hrir_row_index's row, and the next
BYTE hrir_rows[HRIR_ROWS][HRIR_BYTES] = {
#include "dsound/hrtf/hrir_rows.inc"
};

// by azimuth, and then by elevation
WORD hrir_row_index[HRIR_AZIMUTHS * HRIR_ELEVATIONS] = {
#include "dsound/hrtf/hrir_row_index.inc"
};

// @asm opcode: cvttss2si
LONG dsound_float_to_long(float value)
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

// the volume of amplitude 1 / (rolloff + 1), or 0 for a negative rolloff
LONG dsound_volume_from_rolloff(float rolloff)
{
    if (rolloff >= 0.0F) {
        return dsound_float_to_long(log10(rolloff + 1.0F) * -TENFOLD_VOLUME);
    }
    return 0;
}

// convert a power ratio to volume. ratios at or below zero give DSBVOLUME_MIN
// and ratios at or above one give zero. power is amplitude squared, so halve
// the logarithmic scale used for amplitude
LONG dsound_volume_from_power(float ratio)
{
    if (ratio <= 0.0F) {
        return DSBVOLUME_MIN;
    }
    if (ratio >= 1.0F) {
        return 0;
    }
    return dsound_float_to_long(log10(ratio) * (TENFOLD_VOLUME / 2));
}

void dsound_cross_product(const D3DVECTOR *a, const D3DVECTOR *b,
                          D3DVECTOR *pResult)
{
    // @hack redundant: each product in parentheses of its own
    pResult->x = (b->y * a->z) - (b->z * a->y);
    pResult->y = (a->x * b->z) - (b->x * a->z);
    pResult->z = (b->x * a->y) - (a->x * b->y);
}

void dsound_hrtf_direction(DWORD dwMode, const D3DVECTOR *pListenerPosition,
                           const D3DVECTOR *pSourcePosition,
                           D3DVECTOR *pRelative, float *pflDistance)
{
    pRelative->x = pSourcePosition->x;
    pRelative->y = pSourcePosition->y;
    pRelative->z = pSourcePosition->z;
    if (dwMode != DS3DMODE_HEADRELATIVE) {
        pRelative->x -= pListenerPosition->x;
        pRelative->y -= pListenerPosition->y;
        pRelative->z -= pListenerPosition->z;
    }
    *pflDistance = dsound_vector_normalize(pRelative);
}

// an angle whose tangent is r is estimated as 45 * r degrees for an r up to 1,
// and as 90 - 45 / r beyond
void dsound_hrtf_angles(DWORD dwMode, const D3DVECTOR *pOrientFront,
                        const D3DVECTOR *pOrientTop,
                        const D3DVECTOR *pOrientRight,
                        const D3DVECTOR *pRelative, float flDistance,
                        float *pflAzimuth, float *pflElevation)
{
    const D3DVECTOR *pFront;
    const D3DVECTOR *pTop;
    const D3DVECTOR *pRight;
    if (dwMode != DS3DMODE_HEADRELATIVE) {
        pFront = pOrientFront;
        pTop = pOrientTop;
        pRight = pOrientRight;
    } else {
        pFront = &default_3d_listener.vOrientFront;
        pTop = &default_3d_listener.vOrientTop;
        pRight = &default_listener_right;
    }
    // @hack redundant: a second name for pRelative
    const D3DVECTOR *pDirection = pRelative;
    D3DVECTOR v;
    v.z = pFront->x * pDirection->x + pFront->y * pDirection->y +
          pFront->z * pDirection->z;
    v.x = pRight->x * pDirection->x + pRight->y * pDirection->y +
          pRight->z * pDirection->z;
    if (flDistance != 0.0F) {
        v.y = pTop->x * pDirection->x + pTop->y * pDirection->y +
              pTop->z * pDirection->z;
        float flVertical = fabs(v.y);
        float flHorizontal = sqrt(v.x * v.x + v.z * v.z);
        if (flVertical < flHorizontal) {
            *pflElevation = flVertical / flHorizontal * 45.0F;
        } else {
            *pflElevation = 90.0F - flHorizontal / flVertical * 45.0F;
        }
        if (v.y < 0.0F) {
            *pflElevation = -*pflElevation;
        }
    } else {
        *pflElevation = 0.0F;
    }
    // @hack redundant: test flDistance again even though the first
    // test is enough
    if (flDistance != 0.0F) {
        if (fabs(v.z) > fabs(v.x)) {
            *pflAzimuth = fabs(v.x) / fabs(v.z) * 45.0F;
        } else if (fabs(v.x) == 0.0F) {
            *pflAzimuth = 0.0F;
        } else {
            *pflAzimuth = 90.0F - fabs(v.z) / fabs(v.x) * 45.0F;
        }
    } else {
        *pflAzimuth = 0.0F;
    }
    if (v.z < 0.0F) {
        *pflAzimuth = 180.0F - *pflAzimuth;
    }
    if (v.x < 0.0F) {
        *pflAzimuth = -*pflAzimuth;
    }
}

// the listener lies along -pRelative from the source. the tangent of half the
// angle between pConeOrientation and that direction is |pConeOrientation +
// pRelative| / |pConeOrientation - pRelative|. estimate the half-angle as in
// dsound_hrtf_angles and multiply by four for the full cone angle
void dsound_hrtf_cone_angle(const D3DVECTOR *pConeOrientation,
                            const D3DVECTOR *pRelative, float *pflAngle)
{
    D3DVECTOR v;
    v.x = pConeOrientation->x - pRelative->x;
    v.y = pConeOrientation->y - pRelative->y;
    v.z = pConeOrientation->z - pRelative->z;
    float flDifference = dsound_vector_length(&v);
    v.x = pConeOrientation->x + pRelative->x;
    v.y = pConeOrientation->y + pRelative->y;
    v.z = pConeOrientation->z + pRelative->z;
    float flSum = dsound_vector_length(&v);
    // @hack redundant: the first estimate in parentheses
    if (flSum < flDifference) {
        *pflAngle = (flSum / flDifference * 45.0F) * 4.0F;
    } else {
        *pflAngle = (90.0F - flDifference / flSum * 45.0F) * 4.0F;
    }
}

void dsound_hrtf_doppler_velocity(DWORD dwMode,
                                  const D3DVECTOR *pListenerVelocity,
                                  const D3DVECTOR *pSourceVelocity,
                                  const D3DVECTOR *pRelative,
                                  float *pflVelocity)
{
    if (dwMode == DS3DMODE_HEADRELATIVE) {
        *pflVelocity = pSourceVelocity->z * pRelative->z +
                       pSourceVelocity->y * pRelative->y +
                       pSourceVelocity->x * pRelative->x;
    } else {
        *pflVelocity =
            (pSourceVelocity->z - pListenerVelocity->z) * pRelative->z +
            (pSourceVelocity->y - pListenerVelocity->y) * pRelative->y +
            (pSourceVelocity->x - pListenerVelocity->x) * pRelative->x;
    }
}

void dsound_hrtf_distance_volume(float flRolloffFactor, float flMinDistance,
                                 float flMaxDistance, const FLOAT *pflCurve,
                                 DWORD dwCurveCount, float flDistance,
                                 BOOL fMuteAtMaxDistance, LONG *plVolume)
{
    if (flDistance > flMinDistance) {
        if (fMuteAtMaxDistance && flDistance >= flMaxDistance) {
            *plVolume = DSBVOLUME_MIN;
            return;
        }
        if (flDistance > flMaxDistance) {
            flDistance = flMaxDistance;
        }
        if (pflCurve && dwCurveCount) {
            // the curve's amplitudes stand flStep apart, the last at the
            // maximum distance. before the first comes an amplitude of 1, at
            // the minimum. aflEnd holds the two on either side of
            // flDistance
            float aflEnd[2];
            float flDelta = flDistance - flMinDistance;
            float flStep = (flMaxDistance - flMinDistance) / dwCurveCount;
            float flScale = 1.0F / flStep;
            DWORD i = (DWORD)(flDelta * flScale);
            if (i >= dwCurveCount) {
                i = dwCurveCount - 1;
            }
            if (i == 0) {
                // @hack type: flDelta passed through a double, to no effect
                double dblDelta = flDelta;
                aflEnd[0] = 1.0F;
                aflEnd[1] = pflCurve[0];
                flDelta = (float)dblDelta;
            } else {
                memcpy(aflEnd, &pflCurve[i - 1], sizeof(float));
                memcpy(aflEnd + 1, &pflCurve[i], sizeof(float));
                flDelta -= i * flStep;
            }
            // @hack type: the ratio carried through a double too
            float flRatio = (double)(flDelta * flScale);
            *plVolume = dsound_volume_from_amplitude(
                flRatio * (aflEnd[1] - aflEnd[0]) + aflEnd[0]);
        } else {
            *plVolume = dsound_volume_from_rolloff(
                (flDistance / flMinDistance - 1.0F) * flRolloffFactor);
        }
    } else {
        *plVolume = 0;
    }
}

void dsound_hrtf_cone_volume(DWORD dwInsideConeAngle, DWORD dwOutsideConeAngle,
                             LONG lConeOutsideVolume, float flAngle,
                             LONG *plVolume)
{
    if (flAngle <= dwInsideConeAngle) {
        *plVolume = 0;
    }
    // @bug logic: equal cone angles skip this branch. each degree beyond the
    // common angle then adds lConeOutsideVolume. all sources keep the default
    // angles of 360 degrees, so this case never occurs
    else if (dwInsideConeAngle < dwOutsideConeAngle &&
             dwOutsideConeAngle <= flAngle) {
        *plVolume = lConeOutsideVolume;
    } else {
        *plVolume = dsound_float_to_long(
            (flAngle - dwInsideConeAngle) * lConeOutsideVolume /
            __max(1, dwOutsideConeAngle - dwInsideConeAngle));
    }
}

void dsound_hrtf_front_back_volume(float flDistanceFactor, float flDistance,
                                   float flAzimuth, float flElevation,
                                   BOOL fRear, LONG *plFrontVolume,
                                   LONG *plBackVolume)
{
    if (fRear) {
        float flMetres = flDistanceFactor * flDistance;
        // the rear's share of the power
        float flShare = ((fabs(flAzimuth) / 90.0F - 1.0F) *
                             (1.0F - fabs(flElevation) / 90.0F) +
                         1.0F) *
                        0.5F;
        flShare = flShare * 2.0F - 0.5F;
        if (flShare > 1.0F) {
            flShare = 1.0F;
        } else if (flShare < 0.0F) {
            flShare = 0.0F;
        }
        // the rear power share starts at 0.5 at the listener. just below
        // NEAR_METRES it has moved only a quarter of the way to the angular
        // share, so the transition at that distance is abrupt
        if (flMetres < NEAR_METRES) {
            flShare = ((flShare - 0.5F) * flMetres + 1.0F) * 0.5F;
        }
        *plFrontVolume = dsound_volume_from_power(1.0F - flShare);
        *plBackVolume = dsound_volume_from_power(flShare);
    } else {
        *plFrontVolume = 0;
        *plBackVolume = DSBVOLUME_MIN;
    }
}

void dsound_hrtf_center_volume(float flAzimuth, float flElevation,
                               LONG *plFrontPairVolume, LONG *plCenterVolume)
{
    LONG lAzimuth =
        dsound_float_to_long(flAzimuth >= 0.0F ? flAzimuth : -flAzimuth);
    LONG lElevation =
        dsound_float_to_long(flElevation >= 0.0F ? flElevation : -flElevation);
    if (lAzimuth < CENTER_GAINS && lElevation < CENTER_GAINS) {
        *plCenterVolume = dsound_volume_from_amplitude(
            center_gains[lAzimuth] * center_gains[lElevation]);
        *plFrontPairVolume = dsound_volume_from_amplitude(
            1.0F - center_front_pair_gains[lAzimuth] *
                       center_front_pair_gains[lElevation]);
    } else {
        *plFrontPairVolume = 0;
        *plCenterVolume = DSBVOLUME_MIN;
    }
}

void dsound_hrtf_doppler_pitch(float flDistanceFactor, float flDopplerFactor,
                               float flVelocity, LONG *plPitch)
{
    float flSpeed = flDistanceFactor * flDopplerFactor * flVelocity;
    if (flSpeed == 0.0F) {
        *plPitch = 0;
    } else if (flSpeed >= SPEED_OF_SOUND) {
        *plPitch = PITCH_MIN;
    } else if (flSpeed <= -SPEED_OF_SOUND) {
        *plPitch = OCTAVE_PITCH;
    } else {
        *plPitch = dsound_ratio_to_pitch(1.0F - flSpeed / SPEED_OF_SOUND);
    }
}

void dsound_hrtf_hrir_pair(float flAzimuth, float flElevation, BOOL fFold,
                           const BYTE **ppbHrirs)
{
    LONG lElevation;
    LONG lAzimuth;
    // each angle is rounded to the nearest point of the grid. toward the poles
    // the azimuths in use are further apart
    if (flElevation >= 0.0F) {
        lElevation =
            dsound_float_to_long(flElevation + HRIR_ELEVATION_STEP / 2.0F) /
            HRIR_ELEVATION_STEP * HRIR_ELEVATION_STEP;
    } else {
        lElevation =
            dsound_float_to_long(flElevation - HRIR_ELEVATION_STEP / 2.0F) /
            HRIR_ELEVATION_STEP * HRIR_ELEVATION_STEP;
    }
    float flAbsAzimuth = fabs(flAzimuth);
    if (abs(lElevation) == HRIR_POLE) {
        lAzimuth = 0;
    } else if (abs(lElevation) > 60) {
        lAzimuth = dsound_float_to_long(flAbsAzimuth + 6.0F) / 12 * 12;
    } else if (abs(lElevation) > 30) {
        lAzimuth = dsound_float_to_long(flAbsAzimuth + 3.0F) / 6 * 6;
    } else {
        lAzimuth =
            dsound_float_to_long(flAbsAzimuth + HRIR_AZIMUTH_STEP / 2.0F) /
            HRIR_AZIMUTH_STEP * HRIR_AZIMUTH_STEP;
    }
    if (fFold && lAzimuth > 90) {
        lAzimuth = 180 - lAzimuth;
    }
    DWORD i = lAzimuth / HRIR_AZIMUTH_STEP;
    DWORD j = (lElevation + HRIR_POLE) / HRIR_ELEVATION_STEP;
    if (i >= HRIR_AZIMUTHS) {
        i = 0;
    }
    if (j >= HRIR_ELEVATIONS) {
        j = 0;
    }
    DWORD n = hrir_row_index[i * HRIR_ELEVATIONS + j];
    // the grid has only the right side. the left is its mirror image
    if (flAzimuth >= 0.0F) {
        ppbHrirs[0] = hrir_rows[n];
        ppbHrirs[1] = hrir_rows[n + 1];
    } else {
        ppbHrirs[1] = hrir_rows[n];
        ppbHrirs[0] = hrir_rows[n + 1];
    }
}

void dsound_use_full_hrtf_functions(void)
{
    hrtf_functions.pfnDirection = dsound_hrtf_direction;
    hrtf_functions.pfnAngles = dsound_hrtf_angles;
    hrtf_functions.pfnConeAngle = dsound_hrtf_cone_angle;
    hrtf_functions.pfnDopplerVelocity = dsound_hrtf_doppler_velocity;
    hrtf_functions.pfnDistanceVolume = dsound_hrtf_distance_volume;
    hrtf_functions.pfnConeVolume = dsound_hrtf_cone_volume;
    hrtf_functions.pfnFrontBackVolume = dsound_hrtf_front_back_volume;
    hrtf_functions.pfnCenterVolume = dsound_hrtf_center_volume;
    hrtf_functions.pfnDopplerPitch = dsound_hrtf_doppler_pitch;
    hrtf_functions.pfnHrirPair = dsound_hrtf_hrir_pair;
    hrtf_functions.unk_28 = 3;
}
