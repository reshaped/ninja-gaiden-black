// mix bin routing for one speaker or a stereo pair

#include <cri_adxt.h>
#include <dsound.h>
#include "adx/adxt.h"

// set pairs to speaker's mix bins at 0, full volume. it returns their count
static int adxt_speaker_mix_bins(DSMIXBINVOLUMEPAIR *pairs, int speaker)
{
    int count = 1;
    // @bug uninitialized: an unknown speaker leaves pairs[0] uninitialized but
    // still sends one pair. the only caller, AIXP, uses known speaker values
    switch (speaker) {
    case ADXT_SPEAKER_FL:
        pairs[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_FR:
        pairs[0].dwMixBin = DSMIXBIN_FRONT_RIGHT;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_BL:
        pairs[0].dwMixBin = DSMIXBIN_BACK_LEFT;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_BR:
        pairs[0].dwMixBin = DSMIXBIN_BACK_RIGHT;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_C:
        pairs[0].dwMixBin = DSMIXBIN_FRONT_CENTER;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_LFE:
        pairs[0].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
        pairs[0].lVolume = 0;
        break;
    case ADXT_SPEAKER_FRONT:
        count = 2;
        pairs[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
        pairs[0].lVolume = 0;
        pairs[1].dwMixBin = DSMIXBIN_FRONT_RIGHT;
        pairs[1].lVolume = 0;
        break;
    case ADXT_SPEAKER_BACK:
        count = 2;
        pairs[0].dwMixBin = DSMIXBIN_BACK_LEFT;
        pairs[0].lVolume = 0;
        pairs[1].dwMixBin = DSMIXBIN_BACK_RIGHT;
        pairs[1].lVolume = 0;
        break;
    case ADXT_SPEAKER_C_LFE:
        count = 2;
        pairs[0].dwMixBin = DSMIXBIN_FRONT_CENTER;
        pairs[0].lVolume = 0;
        pairs[1].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
        pairs[1].lVolume = 0;
        break;
    }
    return count;
}

void adxt_set_speakers(ADX_TALK *adxt, int speaker)
{
    DSMIXBINS mixbins;
    DSMIXBINVOLUMEPAIR pairs[DSMIXBIN_ASSIGNMENT_MAX];
    mixbins.dwMixBinCount = adxt_speaker_mix_bins(pairs, speaker);
    mixbins.lpMixBinVolumePairs = pairs;
    adxxb_set_mix_bins(adxt, &mixbins);
}
