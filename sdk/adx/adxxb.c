// DirectSound buffer operations for ADX playback

#include <cri_adxt.h>
#include <dsound.h>
#include "adx/mwrna.h"
#include "adx/mwsnd.h"
#include "adx/adxxb/values.inc"

// ADXXB's version and build, then after a null the build's compiler and XTL
const char adxxb_build_text[74] = {
#include "adx/adxxb/adxxb_build_text.inc"
};

// XTL build version as a number and a string. both are unused
const int adxxtl_version = ADXXTL_VERSION;
const char adxxtl_build_text[45] = {
#include "adx/adxxb/adxxtl_build_text.inc"
};

void adxxb_get_sound_buffer(ADX_TALK *adxt, void **buffer)
{
    if (adxt != 0 && buffer != 0) {
        *buffer = adxt->rna->mwsnd->buffer;
    }
}

void adxxb_set_mix_bins(ADX_TALK *adxt, void *mixbins)
{
    if (adxt != 0) {
        mwsnd_set_mix_bins(adxt->rna->mwsnd, mixbins);
    }
}

void adxxb_set_mix_bin_volumes(ADX_TALK *adxt, void *mixbins)
{
    if (adxt != 0) {
        IDirectSoundBuffer_SetMixBinVolumes(adxt->rna->mwsnd->buffer, mixbins);
    }
}

const char *adxxb_get_version(void)
{
    return adxxb_build_text;
}
