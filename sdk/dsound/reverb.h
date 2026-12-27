// listener settings control the global processor's I3DL2 reverb effect. each
// source sets its own send levels
#ifndef DSOUND_REVERB_H
#define DSOUND_REVERB_H
#include <windef.h>
#include <winnt.h>

#include "dsound/ds3d.h"

#define REVERB_LINES 14 // delay lines
#define REVERB_TAPS 4
#define REVERB_MODAL_PAIRS 4
#define REVERB_DIFFUSION_COEFFICIENTS 8
#define REVERB_FILTERS 10
// where each kind of line starts in aLines, after the modal pairs' lines
#define REVERB_TAP_LINES 4 // one for each tap
#define REVERB_DECAY_LINES 8 // one for each of the REVERB_DECAY_FILTERS
#define REVERB_MODAL_LINE 12 // delay line for dwModalDelay
// where each kind of filter starts in aFilters, and how many there are. all but
// the room's make the reverb decay, each over a delay
#define REVERB_ROOM_FILTER 0
#define REVERB_QUARTER_FILTERS 1 // over a quarter of dwModalDelay
#define REVERB_QUARTER_COUNT 3
#define REVERB_DECAY_FILTERS 4 // over one of the REVERB_DECAY_LINES each
#define REVERB_DECAY_COUNT 4
#define REVERB_MODAL_FILTERS 8 // over all of dwModalDelay
#define REVERB_MODAL_COUNT 2

struct ReverbDelayLine {
    DWORD unk_0;
    DWORD dwLength; // in bytes. the effect sets it
};

// a one-pole low-pass filter
struct ReverbFilter {
    DWORD unk_0; // the library writes 0
    LONG lCoefficient;
    LONG lGain;
};

// in dwFlags. the library sets it when it writes new parameters
#define REVERB_CHANGED 0x4

// reverb state in global processor memory. the effect owns the line lengths.
// the library writes dwFlags and all fields from adwReflectionsDelay onward.
// delays count bytes at 4 bytes per sample and 24,000 samples per second.
// levels use 16.16 fixed point. gains and coefficients use 1.23
struct ReverbParams {
    DWORD unk_0[4];
    DWORD dwFlags;
    BYTE unk_14[0x94];
    ReverbDelayLine aLines[REVERB_LINES];
    // from the direct sound to the first reflection, and then to each tap's
    DWORD adwReflectionsDelay[1 + REVERB_TAPS];
    DWORD dwReverbDelay; // from the direct sound to the reverb
    // a pair for each of the first REVERB_MODAL_PAIRS lines
    union {
        DWORD adwModalDelays[REVERB_MODAL_PAIRS * 2];
        DWORD aadwModalDelayPairs[REVERB_MODAL_PAIRS][2];
    };
    DWORD adwReverbTapDelays[REVERB_TAPS]; // each within its tap's line
    DWORD dwModalDelay;
    LONG alDiffusionCoefficients[REVERB_DIFFUSION_COEFFICIENTS];
    LONG lUndiffusedGain; // 1 less the diffusion
    LONG lDiffusionGain; // a fifth of the diffusion
    LONG alReflectionsLevel[REVERB_TAPS];
    LONG lReverbLevel;
    LONG unk_1a0; // the same as lReverbLevel
    DWORD unk_1a4; // the library writes 4
    ReverbFilter aFilters[REVERB_FILTERS];
};

// the calculation's steps, which work in samples. at its end Calculate turns
// the delays into bytes, but leaves the lines' lengths in samples
class ReverbCalculator
{
  public:
    ReverbParams *m_pParams; // what the steps write. only Calculate sets it

    // flModalDensity is from 1 to 60
    void SetModalDensity(float flModalDensity);
    void SetReflectionsLevel(float flAmplitude);
    void SetReflectionsDelay(float flSeconds);
    void SetReverbLevel(float flAmplitude);
    void SetReverbDelay(float flSeconds);
    // flDiffusion is from 0 to 1
    void SetDiffusion(float flDiffusion);
    // turn the lines' lengths into samples. this comes first
    void InitializeParams();
    // work out a low-pass filter at flSampleRate. it passes low frequencies at
    // lLevel, and flHFReference at lLevel + lLevelHF. both are in hundredths of
    // a decibel
    void CalculateLowpass(LONG lLevel, LONG lLevelHF, float flHFReference,
                          float flSampleRate, float *pflCoefficient,
                          float *pflGain);
    void SetRoomFilter(LONG lRoomHF, float flHFReference);
    // set *pFilter to the loss per pass through a line of dwDelay samples for a
    // 60 dB decay in flDecayTime seconds. high frequencies fall by 60 dB in
    // flDecayTime * flDecayHFRatio seconds, with the ratio capped at one
    void SetDecayFilter(ReverbFilter *pFilter, DWORD dwDelay, float flDecayTime,
                        float flDecayHFRatio, float flHFReference);
    // set every filter but the room's, after SetModalDensity
    void SetDecayFilters(float flDecayTime, float flDecayHFRatio,
                         float flHFReference);
    // dsound_calculate_reverb, but without saving the floating-point state
    void Calculate(const I3dl2Listener3d *pListener, ReverbParams *pParams);
};

// work out all of *pParams from adwReflectionsDelay on. the lines' lengths in
// it must be the effect's own, and the call overwrites them.
// adwReverbTapDelays and the modal delays are cut to fit their lines.
// adwReflectionsDelay and dwReverbDelay aren't
void dsound_calculate_reverb(const I3dl2Listener3d *pListener,
                             ReverbParams *pParams);
// calculate direct and room levels in hundredths of a decibel and a 16-bit
// low-pass coefficient for each. rolloff = flDistance *
// pSource->flRoomRolloffFactor * flRoomRolloffFactor. a rolloff above one
// increases room volume. the room filter uses pSource->lRoom instead of
// pSource->lRoomHF
void dsound_i3dl2_source_levels(float flDistance, float flRoomRolloffFactor,
                                float flHFReference,
                                const I3dl2Source3d *pSource, LONG *plDirect,
                                LONG *plRoom, LONG *plDirectCoefficient,
                                LONG *plRoomCoefficient);

#endif
