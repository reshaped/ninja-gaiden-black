// MWSND plays 16-bit mono or stereo samples through a DirectSound buffer
#ifndef ADX_MWSND_H
#define ADX_MWSND_H

#include <dsound.h>

#include "adx/mwrna.h"

#define MWSND_PORT_MAX 16

typedef struct MwSndPort {
    MwRnaSnd snd;
    int used;
    struct IDirectSoundBuffer *buffer;
    // 1 for a port that takes no pan, balance or position. it is always 0
    int ctrl3d;
    // 1 once mwsnd_set_mix_bins has set the buffer's mix bins. a pan or a
    // position then sets only their volumes
    int mixbins_set;
    WAVEFORMATEX format; // nSamplesPerSec is the next play's rate
    char pad_26[2];
    void *data; // the buffer's memory. nothing reads it
    int nch; // the buffer's channels, 1 or 2
    // the channels MWRNA writes. a stereo port copies a single one to both
    int in_nch;
    int rewind; // 1 to have the next play start from the buffer's start
    int balance; // a pan for the whole port. the buffer is never given it
    int attenuation; // the volume, in hundredths of a decibel
    int pan_set; // 1 once a pan has been set
    int pan[2]; // each channel's. a sound of one channel uses pan[0]
    int attenuation_offset; // added to attenuation. always 0
    int unk_50; // set to 0, and never read
    int unk_54; // set to -127, and never read
} MwSndPort;

#ifdef __cplusplus
extern "C" {
#endif

// add a user to MWSND's count, and take one off. the count changes nothing
void mwsnd_enter(void);
void mwsnd_leave(void);
// return MWSND's calls. its init takes the IDirectSound to play through. its
// open_port crashes when DirectSound can't make a buffer
MwRnaSndInterface *mwsnd_get_interface(void);
// send the port's sound to mixbins alone. a null port is ignored
void mwsnd_set_mix_bins(MwSndPort *port, const DSMIXBINS *mixbins);

#ifdef __cplusplus
}
#endif

#endif
