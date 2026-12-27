// sound_reset installs the callbacks for channels and streams
#ifndef SOUND_HOOKS_H
#define SOUND_HOOKS_H

#include <dsound.h>

// the kinds of sound, for sound_volume, sound_mix_bins and the hooks
#define SOUND_KIND_MUSIC 0
#define SOUND_KIND_STREAM 1
#define SOUND_KIND_BANK 2

// the terms that sound_volume fills in, by index
#define SOUND_TERM_LEVEL 0
#define SOUND_TERM_SCALE 1 // always 100
#define SOUND_TERM_PERCENT 2
#define SOUND_TERM_VOLUME 3 // level * percent / 100
#define SOUND_TERMS 4

// return the name of a sound's file, or null
typedef const char *(*SoundNameHook)(int sound);
// return a sound's volume, as sound_volume (sound/play.h) does
typedef int (*SoundVolumeHook)(int kind, int sound, int *terms);
// return the partition and file index. strip SOUND_STREAM before passing a
// stream sound
typedef void (*SoundPlaceHook)(int sound, int *partition, int *file);
typedef DSMIXBINS *(*SoundMixBinsHook)(int kind, int sound);
typedef int (*SoundCountHook)(void);
// told of each channel that stops or is freed, some of them more than once
typedef void (*ChannelFreedHook)(int channel);

// the sets of mix bins. SoundHeader.mix_bins (sound/bank.h) picks one for a
// placed bank sound, and SoundMix.mix_bins (sound/table.h) for a music or a
// stream sound. an unplaced bank sound takes none
#define SOUND_MIX_BIN_SETS 5
// default mix when a track or stream has SoundMix.mix_bins set to zero
#define SOUND_MIX_BINS_MUSIC 2
#define SOUND_MIX_BINS_STREAM 3
extern DSMIXBINS sound_mix_bin_sets[SOUND_MIX_BIN_SETS];

extern SoundNameHook music_name_hook;
extern SoundVolumeHook sound_volume_hook;
extern SoundPlaceHook music_places_hook;
extern SoundPlaceHook stream_places_hook;
extern ChannelFreedHook channel_freed_hook;
extern SoundMixBinsHook sound_mix_bins_hook;
extern SoundCountHook music_count_hook;
extern SoundCountHook stream_sound_count_hook;

// the mix bins that a music or a stream sound plays through. sound must be in
// the sound table's list. a stream sound may have SOUND_STREAM
DSMIXBINS *sound_mix_bins(int kind, int sound);
// make the current matrix a view of camera.target (camera/view.h) for the
// listener. nothing calls it
void sound_listener_matrix_set(void);

#endif
