// ADX streams music and longer sounds from archives. sound numbers here omit
// the SOUND_STREAM flag. volume is a percentage
#ifndef SOUND_STREAM_H
#define SOUND_STREAM_H

#include <dsound.h>

#include "math/vector.h"

struct ADX_TALK;
struct WxFicCache;

#define SOUND_STREAMS 4

// SoundStream.kind skips 1
#define STREAM_KIND_SOUND 0
#define STREAM_KIND_TRACK_FADING_IN 2
#define STREAM_KIND_TRACK 3

// streams_step handles these sound requests
#define STREAM_REQUEST_NONE 0
// ADX ready, waiting for STREAM_REQUEST_PLAY. never set
#define STREAM_REQUEST_WAITING 1
#define STREAM_REQUEST_START 2
#define STREAM_REQUEST_PLAY 3

// SoundStream.placement
#define STREAM_PLACED 0 // at a place, in mono
#define STREAM_UNPLACED 1 // in stereo

// only TRACK_FADE_PLAIN is used
#define TRACK_FADE_PLAIN 0
#define TRACK_FADE_KEEP 1 // keep the fade under way for TRACK_FADE_BACK
// fade back to the saved volume and resume the suspended fade
#define TRACK_FADE_BACK 2

// track volume multiplier
#define TRACK_SCALE_OFF 0
#define TRACK_SCALE_HOLD 1 // go to track_scale_end, and stay
// reach track_scale_end, then restore a scale of 1 and TRACK_SCALE_OFF
#define TRACK_SCALE_FINISH 2

struct SoundStream {
    ADX_TALK *player; // null for a free stream
    int paused; // 1 while stream_sounds_pause or tracks_pause holds it
    int kind; // a STREAM_KIND_
    float volume;
    int volume_changed; // nonzero until the player has taken volume
    int request; // a STREAM_REQUEST_
    char work[0x459e4]; // the player's work memory
    int sound; // the music or the stream sound it plays
    int status; // the player's ADXT_STAT_, as last read
    int placement; // a STREAM_PLACED or STREAM_UNPLACED
    const Vector *position; // where a placed sound plays, read each frame
    float min_distance;
    float max_distance;
};

// from, to, step and percent are percentages of base
struct StreamFade {
    int active; // nonzero while it runs
    int sound;
    int stream;
    float from;
    float to;
    float step; // what each frame adds to percent
    float percent;
    float base; // the stream's volume as the fade began
    int frames; // the frames left
};

extern SoundStream streams[SOUND_STREAMS];
extern StreamFade stream_sound_fade_state; // the one fade there can be
extern LPDIRECTSOUND adx_dsound; // sound_system_start's, or null
// track_play builds an unused path from partitions.root and the track name
extern const char *stream_root;

// track awaiting retry after a player failure
extern int track_retry_waiting; // nonzero while there is one
extern int track_retry_frames; // the frames left to wait
extern int track_retry_stream; // nothing reads it
extern int track_retry_sound;
extern float track_retry_volume;

// these two are always 0
extern int unread_9c2870;
extern int unread_ad9ebc;
// sound_system_stop destroys both caches even though they stay null
extern WxFicCache *file_cache_unmade_1;
extern WxFicCache *file_cache_unmade_2;
// front left and right, plus low frequencies at -12 dB
extern DSMIXBINS movie_mix_bins;

// subtract track_fade_rate each frame. snap to track_fade_target on the last
extern float track_volume;
extern int track_fade_target;
extern int track_fade_frames; // the frames left, or 0 for no fade
extern float track_fade_rate;
// track_fade_saved is TRACK_FADE_KEEP while held, TRACK_FADE_BACK while
// returning to the saved fade, and TRACK_FADE_PLAIN otherwise
extern int track_fade_saved;
extern float track_fade_saved_volume;
extern int track_fade_saved_target;
extern int track_fade_saved_frames;
extern float track_fade_saved_rate;

// map suspension scales the music volume. track_scale_frames stays zero so the
// change takes effect immediately
extern int track_scale_state; // a TRACK_SCALE_
extern int track_scale_frames; // the frames left to track_scale_end
extern float track_scale;
extern float track_scale_step; // what each frame takes off track_scale
extern float track_scale_end;

// the first free stream, or -1
int stream_find_free(void);
// fill SOUND_STREAMS entries with 1 for a stream sound and 0 otherwise
void stream_sounds_in_use(int *in_use);
// first stream playing a sound effect, or -1
int stream_sound_find(int sound);
// always -1 because no caller sets STREAM_REQUEST_WAITING
int stream_sound_find_waiting(int sound);
int stream_sound_is_playing(int sound);

void stream_mix_bins_set(void);
// refresh all stream sound volumes. volume must be nonnegative but its
// magnitude is ignored
void stream_sounds_set_volume(int volume);
// update the stream only if it plays a sound effect
void stream_sound_set_volume(int stream, float volume);
// replace playback on the next streams_step. for STREAM_PLACED the position
// pointer must stay valid throughout playback
void stream_sound_start(int sound, int stream, int volume, int placement,
                        const Vector *position);
// release all stream sounds or only those matching sound. queued sounds can
// still start on the next streams_step
void stream_sounds_release_all(int unused);
void stream_sounds_release(int sound);
void stream_sounds_pause(void);
void stream_sounds_resume(void);

// replace the stream with a music track. the track must have a file
void track_play(int music, int stream, int volume);
// fade in over three times the requested frames, then fade out the old track
// over the same interval. zero counts as one. finish any incoming fade first
// and treat its track as the old one
//
// percent scales the track volume. SoundMix.mix_bins is ignored. on xbox, if
// startup fails without a previous track, streams_step stops and destroys
// streams[-1].player
void track_play_fading_in(int volume, int frames, int music, int stream,
                          int percent);
// refresh after music_level changes. during a fade-in both tracks jump ahead
// and the new track can peak at volume 1
void tracks_refresh_volumes(int unused);
// leave the incoming track's volume unchanged
void tracks_set_volume(float volume);
// release music streams and cancel pending retries
void tracks_release(void);
void tracks_pause(void);
void tracks_resume(void);
// elapsed playback in 60ths of a second, or zero with no track
int track_time_played(void);

// set music_playing and track_volume, cancel the fade and release any movie
// hold before starting playback. a negative stream skips playback
void track_start(int music, int stream, int volume);
void track_start_fading_in(int music, int frames, int stream, int percent,
                           int volume);
// stop playback, fades and scaling. reset music_playing to MUSIC_NONE and
// track_volume to music_level. clear any movie hold
void music_stop(void);

// fade between absolute volumes. a start outside 0-99 means the current volume.
// zero frames counts as one
void track_fade_set(int mode, int from, int to, int frames);
// advance once per frame unless a movie holds the tracks
void track_fade_step(void);
// replace the active fade for a playing sound. only sound, from, to and frames
// matter. clamp volumes to at least zero and duration to at least one frame.
// fading to zero stops playback
void stream_sound_fade_start(StreamFade *request);
// the fade follows the stream slot, even when a new sound takes it over
void stream_sound_fade_step(void);
// start pending sounds, update positions, fades and volumes, then release
// finished or failed players. on xbox a finished positional sound gets one last
// update through an uninitialized buffer pointer
//
// a failed track retries, and so does one that fails as it fades in. the old
// track that fails under it does not. this also advances the partition loads
// that partition_open_wait waits for
void streams_step(void);
// retry when the delay expires, a stream is free and no movie holds playback.
// abandon the retry if another track plays
void track_retry_step(void);

// in tenths of a decibel
#define STREAM_ATTENUATION_MIN (-999)
// tenths of a decibel. zero maps to STREAM_ATTENUATION_MIN. clamp volume at 100
int stream_attenuation(float volume);

// stop the fading sound and clear its fade
inline void stream_sound_fade_end(void)
{
    if (stream_sound_fade_state.active) {
        int in_use[SOUND_STREAMS];
        stream_sound_fade_state.active = 0;
        stream_sounds_in_use(in_use);
        if (in_use[stream_sound_fade_state.stream]) {
            stream_sounds_release(stream_sound_fade_state.sound);
        }
    }
}

// initialize the archive hooks first. otherwise this only stores dsound. starts
// ADX, frees the streams and waits for all disc partitions to load
void sound_system_start(LPDIRECTSOUND dsound);
// shut down ADX and release adx_dsound before launching another title
void sound_system_stop(void);

#endif
