// DirectSoundUseFullHRTF installs callbacks that compute source direction and
// loudness. trailing pointers receive the results. angles are in degrees,
// volumes in hundredths of a decibel and pitches in 4096ths of an octave
#ifndef DSOUND_HRTF_H
#define DSOUND_HRTF_H
#include <d3d8types.h>
#include <windef.h>
#include <winnt.h>

// DS3DMODE_HEADRELATIVE uses source position and velocity relative to the
// listener. flDistanceFactor is metres per distance unit.
//
// return the distance and the unit vector pRelative from listener to source. at
// zero distance the vector is zero
typedef void (*HrtfDirectionFunction)(DWORD dwMode,
                                      const D3DVECTOR *pListenerPosition,
                                      const D3DVECTOR *pSourcePosition,
                                      D3DVECTOR *pRelative, float *pflDistance);
// the azimuth, 0 ahead, positive to the right and 180 behind, and the
// elevation, positive up. both are estimates, exact at multiples of 45 degrees,
// and 0 at a distance of 0. a head-relative source is measured from the default
// listener's axes
typedef void (*HrtfAnglesFunction)(DWORD dwMode, const D3DVECTOR *pOrientFront,
                                   const D3DVECTOR *pOrientTop,
                                   const D3DVECTOR *pOrientRight,
                                   const D3DVECTOR *pRelative, float flDistance,
                                   float *pflAzimuth, float *pflElevation);
// the full angle, up to 360, of the narrowest cone about pConeOrientation that
// holds the listener. it is an estimate, exact at multiples of 180 degrees
typedef void (*HrtfConeAngleFunction)(const D3DVECTOR *pConeOrientation,
                                      const D3DVECTOR *pRelative,
                                      float *pflAngle);
// the speed of the source away from the listener. toward it is negative
typedef void (*HrtfDopplerVelocityFunction)(DWORD dwMode,
                                            const D3DVECTOR *pListenerVelocity,
                                            const D3DVECTOR *pSourceVelocity,
                                            const D3DVECTOR *pRelative,
                                            float *pflVelocity);
// the volume at flDistance. up to flMinDistance it is 0. past that it follows
// the dwCurveCount amplitudes of pflCurve, spaced evenly up to flMaxDistance.
// for a null pflCurve, which is all the library gives, it follows
// flRolloffFactor. from flMaxDistance on it stays the same, or with
// fMuteAtMaxDistance it is DSBVOLUME_MIN
typedef void (*HrtfDistanceVolumeFunction)(
    float flRolloffFactor, float flMinDistance, float flMaxDistance,
    const FLOAT *pflCurve, DWORD dwCurveCount, float flDistance,
    BOOL fMuteAtMaxDistance, LONG *plVolume);
// volume at flAngle varies linearly from zero inside the inner cone to
// lConeOutsideVolume outside the outer cone. if both angles are equal, multiply
// lConeOutsideVolume by the number of degrees beyond that angle
typedef void (*HrtfConeVolumeFunction)(DWORD dwInsideConeAngle,
                                       DWORD dwOutsideConeAngle,
                                       LONG lConeOutsideVolume, float flAngle,
                                       LONG *plVolume);
// split source power between front and rear speakers according to azimuth and
// elevation. a source at the listener splits power evenly. without fRear, mute
// the rear speakers
typedef void (*HrtfFrontBackVolumeFunction)(float flDistanceFactor,
                                            float flDistance, float flAzimuth,
                                            float flElevation, BOOL fRear,
                                            LONG *plFrontVolume,
                                            LONG *plBackVolume);
// the center speaker's volume, and what the front pair loses to it. the center
// is silent unless the source is under 45 degrees from ahead in both azimuth
// and elevation
typedef void (*HrtfCenterVolumeFunction)(float flAzimuth, float flElevation,
                                         LONG *plFrontPairVolume,
                                         LONG *plCenterVolume);
// the change of pitch for a source moving away at flVelocity units a second.
// flDopplerFactor scales the effect
typedef void (*HrtfDopplerPitchFunction)(float flDistanceFactor,
                                         float flDopplerFactor,
                                         float flVelocity, LONG *plPitch);
// the bytes of an HRIR, a head-related impulse response: 31 taps and a delay
#define HRIR_BYTES 32
// the pair of HRIRs nearest an azimuth and an elevation, of HRIR_BYTES each.
// with fFold, a source behind gets the HRIRs of its mirror image ahead
typedef void (*HrtfHrirPairFunction)(float flAzimuth, float flElevation,
                                     BOOL fFold, const BYTE **ppbHrirs);

// the table. all of it is null until DirectSoundUseFullHRTF
struct HrtfFunctions {
    HrtfDirectionFunction pfnDirection;
    HrtfAnglesFunction pfnAngles;
    HrtfConeAngleFunction pfnConeAngle;
    HrtfDopplerVelocityFunction pfnDopplerVelocity;
    HrtfDistanceVolumeFunction pfnDistanceVolume;
    HrtfConeVolumeFunction pfnConeVolume;
    HrtfFrontBackVolumeFunction pfnFrontBackVolume;
    HrtfCenterVolumeFunction pfnCenterVolume;
    HrtfDopplerPitchFunction pfnDopplerPitch;
    HrtfHrirPairFunction pfnHrirPair;
    DWORD unk_28; // set to 3, and never read
};

extern HrtfFunctions hrtf_functions;

// fill hrtf_functions
void dsound_use_full_hrtf_functions(void);

#endif
