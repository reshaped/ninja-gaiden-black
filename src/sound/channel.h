// channels play sounds from memory, optionally at a point in the world. volume
// is a percentage. attenuation is in hundredths of a decibel, from
// DSBVOLUME_MIN for silence to 0 for full volume
#ifndef SOUND_CHANNEL_H
#define SOUND_CHANNEL_H

#include <dsound.h>

#include "math/vector.h"
#include "sound/bank.h"

#define SOUND_CHANNELS 40
// the channels that can be busy before channel_find_free_and_stop_oldest stops
// old sounds
#define SOUND_CHANNELS_BUSY 36

#define CHANNEL_ROLLOFF_DEFAULT 0.3F

// a point or a velocity, without Vector's alignment
struct SoundVector {
    float x;
    float y;
    float z;
    float w;
};

// SoundChannel.play: how channels_update is to start the sound
#define CHANNEL_PLAY_ONCE 1
#define CHANNEL_PLAY_LOOPING 2

// set in a fade's frames, for a fade that ends by stopping the sound
#define CHANNEL_FADE_STOP 0x80000000
// start at the current volume. a completed channel fade starts one volume_step
// short of final_volume
#define FADE_FROM_CURRENT (-2)

// a DSFILTERDESC's adwCoefficients[1] for a gain of 1, which changes nothing
#define FILTER_GAIN_ONE 0x8000

struct SoundChannel {
    IDirectSoundBuffer *buffer; // null for a free channel
    WAVEFORMATEX format;
    char pad_16[2];
    int placed; // 1 for a sound at a place, else 0
    const SoundVector *source; // that place, read again each frame
    // source position at the previous channels_update. displacement since then
    // becomes the buffer velocity
    SoundVector velocity;
    SoundVector place; // source in the camera's space
    unsigned long status; // DSBSTATUS_ bits, as last read
    int sound; // copy of SoundRequest.sound. unused
    long attenuation;
    unsigned long play_flags; // DSBPLAY_LOOPING for a sound that loops
    unsigned long position; // the play cursor channels_pause kept
    // 1 while channels_pause holds the buffer. the channel isn't freed
    int paused;
    int play; // a CHANNEL_PLAY_ for channels_update to start, or 0
    SoundBank *bank;
    int attenuation_dirty; // nonzero until the buffer has taken attenuation
    float volume;
    float volume_step; // what each frame of a fade takes off volume
    int final_volume;
    // the frames a fade has left, or 0. CHANNEL_FADE_STOP can be set in it
    unsigned int fade_frames;
    int age; // the frames since the sound started, or since channel_stop
    char unk_78[8];
};

// a sound for channel_play
struct SoundRequest {
    int channel;
    SoundBank *bank;
    int sound; // SOUND_INDEX gives its index in bank
    int gain; // as SoundExtra.gain, if given is set
    int volume;
    const Vector *position; // null for an unplaced sound
    // resume flags for a non-looping sound. initial playback uses no flags
    unsigned long play_flags;
    DSFILTERDESC *filter; // null for none
    const DSMIXBINS *mix_bins; // null for the default
    float rolloff;
    float max_distance;
    float min_distance;
    // nonzero if the gain, the rolloff and the distances here replace those of
    // the sound's SoundExtra. it is always 0
    int given;
};

extern SoundChannel channels[SOUND_CHANNELS];
extern LPDIRECTSOUND dsound;
// the attenuation of each volume from 1 to 100, at volume - 1
extern short volume_attenuations[100];

// after archive_hooks_init, create the DirectSound device and start ADX,
// streams, channels and reverb. DirectSound startup failure skips the rest.
// failure to load the effects image stops the game on the disc error
void sound_device_start(void);

// return the first free channel, or -1. for each channel busy past
// SOUND_CHANNELS_BUSY it also stops a sound that doesn't loop, the oldest
// first. those channels aren't free until channels_update
int channel_find_free_and_stop_oldest(void);
// give request's sound to its channel, which must be free. channels_update
// starts it. a sound that loops plays until it is stopped. for a sound that the
// bank lacks, the channel stays free
void channel_play(SoundRequest *request);
// stop playback and notify channel_freed_hook. channels_update frees the
// channel when it detects the stop. cancelling a sound before playback releases
// the buffer immediately but leaves its position behind. the next mono sound
// without a position can play there
void channel_stop(int channel);
// stop every channel that plays from bank. it waits until each buffer is still,
// and frees the channel. it returns 1 if any was playing, else 0
int channels_stop_in_bank(SoundBank *bank);
// fade channel to volume, 0 or more, over frames, which can have
// CHANNEL_FADE_STOP. 0 frames count as 1. from is a volume from 0 to 99, or
// FADE_FROM_CURRENT. any other from starts at common_bank_level
// (save/system_save.h)
void channel_fade_start(int channel, int from, int frames, int volume);
// filter channel's sound. a mono sound takes only the first two coefficients
void channel_filter_set(const DSFILTERDESC *filter, int channel);
// initialize a pass-through filter for this channel
void channel_filter_default(int channel, DSFILTERDESC *filter);
// free every channel. it doesn't release their buffers
void channels_reset(void);
// run after streams_step each frame to apply stream movement. advance fades,
// start pending sounds and update positions. release finished channels and
// notify channel_freed_hook
void channels_update(void);

// create an empty sound buffer in the requested format. mono buffers support 3D
// positioning. failure leaves *buffer unchanged
void sound_buffer_create(WAVEFORMATEX *format, LPDIRECTSOUNDBUFFER *buffer);
// the attenuation of volume. a volume past 100 counts as 100
int channel_attenuation(float volume);

#endif
