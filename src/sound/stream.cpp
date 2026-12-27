#include <cri_adxf.h>
#include <cri_adxt.h>
#include <dsound.h>

#include <string.h>
#include <winbase.h>
#include "adx/mwrna.h"
#include "camera/view.h"
#include "file/partition.h"
#include "file/root.h"
#include "math/float_quotient.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/stream.h"

#define STEREO_CHANNELS 2
#define MONO_CHANNELS 1

// each fade phase lasts this many frames per requested frame
#define TRACK_FADE_IN_STRETCH 3

DSMIXBINS stream_mix_bins_front; // nothing plays through it

int unread_9c2870;

DSMIXBINS movie_mix_bins;

char adx_root_path[0x80]; // the game's root, as partitions_reset makes it

// the fade in. the new track rises by track_in_step a frame to track_in_target.
// the old one then falls by track_out_step a frame from track_out_from
int track_in_target;

// track_in_target as a percent of the music's volume
int track_in_percent;

int track_in_frames; // the frames asked for

// the frames since the fade in began, with those before the new player plays
int track_in_elapsed;

float track_in_step;

float track_in_volume; // nothing reads it

float track_out_step;

float track_out_from;

int track_retry_waiting;

int track_retry_frames;

int track_retry_stream;

int track_retry_sound;

float track_retry_volume;

// the milliseconds that the last start of a stream sound took, or the creation
// of its player. nothing reads it
unsigned long stream_create_ticks;

DSMIXBINVOLUMEPAIR movie_mix_bin_pairs[6];

DSMIXBINVOLUMEPAIR stream_mix_bin_pairs_front[2];

// the attenuation of the volume last given to stream_sounds_set_volume, in
// tenths of a decibel. nothing reads it
int stream_sounds_attenuation;

WxFicCache *file_cache_unmade_1;

const char *stream_root;

LPDIRECTSOUND adx_dsound;

SoundStream streams[SOUND_STREAMS];

WxFicCache *file_cache_unmade_2;

int unread_ad9ebc;

// stream_root joined to the last track's name. nothing reads it
char stream_path[0x100];

float track_fade_rate;

float track_scale_step;

float track_fade_saved_volume;

int track_fade_saved;

float track_scale_end;

int track_fade_target;

int track_fade_frames;

float track_scale;

float track_volume;

int track_fade_saved_frames;

float track_fade_saved_rate;

StreamFade stream_sound_fade_state;

int track_scale_state;

int track_fade_saved_target;

int track_scale_frames;

void stream_sound_create(int stream, int placement, int sound,
                         const Vector *position);
int tracks_cut_fade(void);
void stream_3d_defaults_set(int stream);
void stream_place(int stream);

// stop and destroy stream's player, and free the stream
static inline void stream_release(SoundStream *stream)
{
    ADXT_Stop(stream->player);
    ADXT_Destroy(stream->player);
    stream->sound = 0;
    stream->player = 0;
    stream->paused = 0;
}

// stop and destroy stream's player. the stream keeps its sound
static inline void stream_player_release(SoundStream *stream)
{
    ADXT_Stop(stream->player);
    stream->paused = 0;
    ADXT_Destroy(stream->player);
    stream->player = 0;
}

void partitions_reset(void)
{
    partitions.flags[0] = 0;
    partitions.flags[1] = 0;
    partitions.flags[2] = 0;
    partitions.flags[3] = 0;
    partitions.flags[4] = 0;
    partitions.flags[5] = 0;
    partitions.flags[6] = 0;
    partitions.flags[7] = 0;
    partitions.unk_8 = 0;
    partitions.uncached = 0;
    partitions.unk_10[0] = 0;
    partitions.unk_10[1] = 0;
    memset(partitions.partitions, 0, sizeof partitions.partitions);
    root_path_join(adx_root_path, "");
    partitions.root = adx_root_path;
}

// in hundredths of a decibel
#define LOW_FREQUENCY_ATTENUATION (-1200)

void stream_mix_bins_set(void)
{
    movie_mix_bins.dwMixBinCount =
        sizeof movie_mix_bin_pairs / sizeof movie_mix_bin_pairs[0];
    movie_mix_bins.lpMixBinVolumePairs = movie_mix_bin_pairs;
    movie_mix_bin_pairs[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
    movie_mix_bin_pairs[1].dwMixBin = DSMIXBIN_FRONT_RIGHT;
    movie_mix_bin_pairs[2].dwMixBin = DSMIXBIN_FRONT_LEFT;
    movie_mix_bin_pairs[3].dwMixBin = DSMIXBIN_FRONT_RIGHT;
    movie_mix_bin_pairs[4].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
    movie_mix_bin_pairs[5].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
    movie_mix_bin_pairs[0].lVolume = 0;
    movie_mix_bin_pairs[1].lVolume = 0;
    movie_mix_bin_pairs[2].lVolume = 0;
    movie_mix_bin_pairs[3].lVolume = 0;
    movie_mix_bin_pairs[4].lVolume = LOW_FREQUENCY_ATTENUATION;
    movie_mix_bin_pairs[5].lVolume = LOW_FREQUENCY_ATTENUATION;
    stream_mix_bins_front.dwMixBinCount = sizeof stream_mix_bin_pairs_front /
                                          sizeof stream_mix_bin_pairs_front[0];
    stream_mix_bins_front.lpMixBinVolumePairs = stream_mix_bin_pairs_front;
    stream_mix_bin_pairs_front[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
    stream_mix_bin_pairs_front[1].dwMixBin = DSMIXBIN_FRONT_RIGHT;
    stream_mix_bin_pairs_front[0].lVolume = 0;
    stream_mix_bin_pairs_front[1].lVolume = 0;
}

void tracks_refresh_volumes(int unused)
{
#ifdef NGB_ARM64
    int volume = 1; // what the xbox reads when nothing assigned it
#else
    int volume;
#endif
    int fading_in = 0;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player &&
            streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
            fading_in = 1;
        }
    }
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_TRACK) {
            int music = streams[i].sound;
            volume = sound_volume_hook(SOUND_KIND_MUSIC, music, 0);
            if (!fading_in) {
                streams[i].volume = (float)volume;
                streams[i].volume_changed = 1;
            } else {
                track_out_step =
                    track_out_from /
                    (float)(track_in_frames * TRACK_FADE_IN_STRETCH);
                // @bug logic: recalculate the old track's fade as if both
                // phases started together. with scaling off and volume_changed
                // clear, the player picks up the lower volume only when the
                // fade out begins
                streams[i].volume =
                    track_out_from - (float)track_in_elapsed * track_out_step;
            }
        } else if (streams[i].player &&
                   streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
            // @bug uninitialized: volume is assigned only if the old track has
            // a lower stream index. otherwise the value here is 1. callers
            // request 100%, so playback peaks at volume 1 (-40 dB)
            //
            // @bug logic: volume comes from the old track while
            // music_play_fading_in applies the percentage to the new track
            track_in_target = track_in_percent * volume / 100;
            track_in_step = (float)track_in_target /
                            (float)(track_in_frames * TRACK_FADE_IN_STRETCH);
            // @bug logic: the rise waits for the new player to play, but
            // track_in_elapsed doesn't. the track jumps ahead by the frames
            // that its player took to start
            streams[i].volume = (float)track_in_elapsed * track_in_step;
            streams[i].volume_changed = 1;
        }
    }
}

void stream_sounds_set_volume(int volume)
{
    int attenuation;
    if (volume == 0) {
        attenuation = STREAM_ATTENUATION_MIN;
    } else {
        if (volume > 100) {
            volume = 100;
        }
        // from hundredths of a decibel to tenths
        attenuation = volume_attenuations[volume - 1] / 10;
    }
    stream_sounds_attenuation = attenuation;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_SOUND) {
            streams[i].volume = (float)sound_volume_hook(SOUND_KIND_STREAM,
                                                         streams[i].sound, 0);
            streams[i].volume_changed = 1;
        }
    }
}

void stream_sound_set_volume(int stream, float volume)
{
    if (streams[stream].player && streams[stream].kind == STREAM_KIND_SOUND) {
        streams[stream].volume = volume;
        streams[stream].volume_changed = 1;
    }
}

void tracks_set_volume(float volume)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *track = &streams[i];
        if (track->player && track->kind == STREAM_KIND_TRACK) {
            // @hack redundant: the volume multiplied by 100 and divided back
            float scaled = volume * 100.0F;
            track->volume = FLOAT_QUOTIENT(scaled, 100.0F);
            track->volume_changed = 1;
        }
    }
}

void stream_sounds_in_use(int *in_use)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_SOUND) {
            in_use[i] = 1;
        } else {
            in_use[i] = 0;
        }
    }
}

void track_play(int music, int stream, int volume)
{
    if (streams[stream].player) {
        ADXT_Stop(streams[stream].player);
        streams[stream].paused = 0;
        ADXT_Destroy(streams[stream].player);
        streams[stream].player = 0;
    }
    streams[stream].player = ADXT_Create(STEREO_CHANNELS, streams[stream].work,
                                         sizeof streams[stream].work);
    streams[stream].kind = STREAM_KIND_TRACK;
    streams[stream].volume = (float)volume;
    ADXT_SetOutVol(streams[stream].player,
                   stream_attenuation(streams[stream].volume));
    streams[stream].volume_changed = 0;
    streams[stream].placement = STREAM_UNPLACED;
    streams[stream].request = STREAM_REQUEST_NONE;
    streams[stream].sound = music;
    strcpy(stream_path, stream_root);
    strcat(stream_path, music_name_hook(music));
    AfsPlace place;
    music_places_hook(streams[stream].sound, &place.partition, &place.file);
    ADXT_StartAfs(streams[stream].player, place.partition, place.file);
    int track_music = streams[stream].sound;
    adxxb_set_mix_bins(streams[stream].player,
                       sound_mix_bins_hook(SOUND_KIND_MUSIC, track_music));
    streams[stream].paused = 0;
    unread_9c2870 = 0;
    unread_ad9ebc = 0;
}

void tracks_release(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *track = &streams[i];
        if (track->player && track->kind != STREAM_KIND_SOUND) {
            stream_release(track);
        }
    }
    unread_9c2870 = 0;
    unread_ad9ebc = 0;
    track_retry_waiting = 0;
    track_retry_frames = 0;
}

void tracks_pause(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind != STREAM_KIND_SOUND &&
            streams[i].paused != 1) {
            ADXT_Pause(streams[i].player, 1);
            streams[i].paused = 1;
        }
    }
}

void tracks_resume(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind != STREAM_KIND_SOUND &&
            streams[i].paused == 1) {
            ADXT_Pause(streams[i].player, 0);
            streams[i].paused = 0;
        }
    }
}

void stream_sound_start(int sound, int stream, int volume, int placement,
                        const Vector *position)
{
    stream_create_ticks = GetTickCount();
    streams[stream].volume = (float)volume;
    if (streams[stream].sound == sound &&
        streams[stream].request == STREAM_REQUEST_WAITING &&
        streams[stream].status != ADXT_STAT_STOP) {
        streams[stream].request = STREAM_REQUEST_PLAY;
        if (streams[stream].placement == STREAM_PLACED) {
            stream_3d_defaults_set(stream);
        }
        stream_create_ticks = GetTickCount() - stream_create_ticks;
        return;
    }
    if (streams[stream].player) {
        ADXT_Stop(streams[stream].player);
        ADXT_Destroy(streams[stream].player);
        streams[stream].sound = 0;
        streams[stream].player = 0;
        streams[stream].paused = 0;
    }
    stream_create_ticks = GetTickCount() - stream_create_ticks;
    stream_sound_create(stream, placement, sound, position);
}

// give stream, which must be free, a player that streams_step starts
void stream_sound_create(int stream, int placement, int sound,
                         const Vector *position)
{
    stream_create_ticks = GetTickCount();
    if (placement == STREAM_UNPLACED) {
        streams[stream].player = ADXT_Create(
            STEREO_CHANNELS, streams[stream].work, sizeof streams[stream].work);
    } else {
        streams[stream].player = ADXT_Create(
            MONO_CHANNELS, streams[stream].work, sizeof streams[stream].work);
    }
    streams[stream].sound = sound;
    streams[stream].kind = STREAM_KIND_SOUND;
    streams[stream].placement = placement;
    streams[stream].position = position;
    if (placement == STREAM_PLACED) {
        stream_3d_defaults_set(stream);
    }
    streams[stream].request = STREAM_REQUEST_START;
    streams[stream].volume_changed = 0;
    stream_create_ticks = GetTickCount() - stream_create_ticks;
}

int stream_sound_find_waiting(int sound)
{
    int found = -1;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].sound == sound &&
            streams[i].request == STREAM_REQUEST_WAITING &&
            streams[i].status != ADXT_STAT_STOP) {
            found = i;
            break;
        }
    }
    return found;
}

void stream_sounds_release_all(int unused)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *stream = &streams[i];
        if (stream->player && stream->kind == STREAM_KIND_SOUND) {
            stream->status = ADXT_GetStat(stream->player);
            if (stream->status != ADXT_STAT_STOP) {
                stream_release(stream);
            }
        }
    }
}

void stream_sounds_release(int sound)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *stream = &streams[i];
        if (stream->player && stream->kind == STREAM_KIND_SOUND) {
            stream->status = ADXT_GetStat(stream->player);
            if (stream->status != ADXT_STAT_STOP && sound == stream->sound) {
                stream_release(stream);
            }
        }
    }
}

void stream_sounds_pause(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_SOUND &&
            streams[i].paused != 1) {
            ADXT_Pause(streams[i].player, 1);
            streams[i].paused = 1;
        }
    }
}

void stream_sounds_resume(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_SOUND &&
            streams[i].paused == 1) {
            ADXT_Pause(streams[i].player, 0);
            streams[i].paused = 0;
        }
    }
}

void track_play_fading_in(int volume, int frames, int music, int stream,
                          int percent)
{
    int out = tracks_cut_fade();
    if (!frames) {
        frames = 1;
    }
    // unreachable. callers always pass a stream that was free
    if (stream == SOUND_STREAMS && out == -1) {
        return;
    }
    track_in_target = volume;
    track_in_percent = percent;
    track_in_frames = frames;
    track_in_elapsed = 0;
    track_in_step = (float)volume / (float)(frames * TRACK_FADE_IN_STRETCH);
    // @bug memory: with no old track, out is -1. both volume reads use
    // streams[-1], but no track fades out to use either value
#ifdef NGB_ARM64
    if (out != -1)
#endif
    {
        track_out_step =
            streams[out].volume / (float)(frames * TRACK_FADE_IN_STRETCH);
    }
    track_in_volume = 0.0F;
#ifdef NGB_ARM64
    if (out != -1)
#endif
    {
        track_out_from = streams[out].volume;
    }
    streams[stream].player = ADXT_Create(STEREO_CHANNELS, streams[stream].work,
                                         sizeof streams[stream].work);
    ADXT_SetOutVol(streams[stream].player, stream_attenuation(0.0F));
    streams[stream].kind = STREAM_KIND_TRACK_FADING_IN;
    streams[stream].volume = 0.0F;
    strcpy(stream_path, stream_root);
    strcat(stream_path, music_name_hook(music));
    AfsPlace place;
    music_places_hook(music, &place.partition, &place.file);
    ADXT_StartAfs(streams[stream].player, place.partition, place.file);
    streams[stream].paused = 0;
    streams[stream].sound = music;
}

// finish the fade in and stop the old track. return the surviving stream index
// or -1
int tracks_cut_fade(void)
{
    int out = -1;
    int in = -1;
    int i = 0;
    do {
        if (streams[i].player) {
            if (streams[i].kind == STREAM_KIND_TRACK) {
                out = i;
            } else if (streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
                in = i;
            }
        }
        i++;
    } while (i < SOUND_STREAMS);
    if (in != -1) {
        streams[in].kind = STREAM_KIND_TRACK;
        if (out != -1) {
            ADXT_Stop(streams[out].player);
            streams[out].paused = 0;
            ADXT_Destroy(streams[out].player);
            streams[out].player = 0;
        }
        out = in;
    }
    return out;
}

// the frames that a music whose player failed waits to start again
#define TRACK_RETRY_DELAY 240

void streams_step(void)
{
    int out = -1;
    int in = -1;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        ADX_TALK *player = streams[i].player;
        if (player && streams[i].kind == STREAM_KIND_SOUND) {
            SoundStream *stream = &streams[i];
            stream->status = ADXT_GetStat(player);
            int request = stream->request;
            if (request == STREAM_REQUEST_START) {
                stream->request = STREAM_REQUEST_NONE;
                if (stream->placement == STREAM_PLACED) {
                    stream_place(i);
                }
                int sound = stream->sound;
                adxxb_set_mix_bins(
                    stream->player,
                    sound_mix_bins_hook(SOUND_KIND_STREAM, sound));
                ADXT_SetOutVol(stream->player,
                               stream_attenuation(stream->volume));
                AfsPlace place;
                stream_places_hook(stream->sound, &place.partition,
                                   &place.file);
                ADXT_StartAfs(stream->player, place.partition, place.file);
            } else if (request == STREAM_REQUEST_PLAY) {
                stream->request = STREAM_REQUEST_NONE;
                int sound = stream->sound;
                adxxb_set_mix_bins(
                    stream->player,
                    sound_mix_bins_hook(SOUND_KIND_STREAM, sound));
                ADXT_SetOutVol(stream->player,
                               stream_attenuation(stream->volume));
                ADXT_SetWaitPlayStart(stream->player, 0);
                if (stream->placement == STREAM_PLACED) {
                    stream_place(i);
                }
            } else if (stream->status == ADXT_STAT_PLAYEND) {
                stream_release(stream);
            }
            if (stream->status == ADXT_STAT_ERROR) {
                ADXT_Stop(stream->player);
                ADXT_ClearErrCode(stream->player);
                ADXT_Destroy(stream->player);
                int sound = stream->sound;
                stream->player = 0;
                stream->paused = 0;
                // @hack redundant: the sound tested. both arms clear it
                if (stream_sound_count_hook() > sound && sound >= 0) {
                    stream->sound = 0;
                } else {
                    stream->sound = 0;
                }
            } else {
                // @bug uninitialized: a stream sound released above, at its
                // end, comes here with no player. ADXT_SetOutVol refuses a null
                // player, but stream_place gets no buffer for it, and sets the
                // place through a pointer that nothing set
                if (stream->volume_changed) {
                    stream->volume_changed = 0;
                    ADXT_SetOutVol(stream->player,
                                   stream_attenuation(stream->volume));
                }
#ifdef NGB_ARM64
                if (stream->player && stream->placement == STREAM_PLACED &&
                    stream->position) {
#else
                if (stream->placement == STREAM_PLACED && stream->position) {
#endif
                    stream_place(i);
                }
            }
        } else if (streams[i].player && streams[i].kind == STREAM_KIND_TRACK) {
            out = i;
            streams[i].status = ADXT_GetStat(streams[i].player);
        } else if (streams[i].player &&
                   streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
            in = i;
            streams[i].status = ADXT_GetStat(streams[i].player);
        }
    }
    if (in != -1) {
        streams[in].volume_changed = 1;
        track_in_elapsed++;
        if (streams[in].status == ADXT_STAT_PLAYING) {
            if ((float)track_in_target > streams[in].volume) {
                streams[in].volume += track_in_step;
            } else if (out != -1 && streams[out].volume > track_out_step) {
                streams[out].volume_changed = 1;
                streams[out].volume -= track_out_step;
            } else {
                if (out != -1) {
                    stream_player_release(&streams[out]);
                }
                streams[in].kind = STREAM_KIND_TRACK;
                streams[in].volume = (float)track_in_target;
            }
        }
    }
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (!streams[i].player) {
            continue;
        }
        if (streams[i].kind != STREAM_KIND_TRACK &&
            streams[i].kind != STREAM_KIND_TRACK_FADING_IN) {
            continue;
        }
        if (track_scale_state != TRACK_SCALE_OFF) {
            if (track_scale_frames > 0) {
                track_scale -= track_scale_step;
                track_scale_frames--;
            }
            if (track_scale_frames == 0) {
                track_scale = track_scale_end;
                if (track_scale_state == TRACK_SCALE_FINISH) {
                    track_scale_state = TRACK_SCALE_OFF;
                    track_scale_frames = 0;
                    track_scale_end = 1.0F;
                    track_scale_step = 0.0F;
                    track_scale = 1.0F;
                }
            }
            float scale = track_scale;
            const float &factor = scale;
            streams[i].volume_changed = 0;
            ADXT_SetOutVol(streams[i].player,
                           stream_attenuation(streams[i].volume * factor));
        } else if (streams[i].volume_changed) {
            streams[i].volume_changed = 0;
            ADXT_SetOutVol(streams[i].player,
                           stream_attenuation(streams[i].volume));
        }
        if (streams[i].status == ADXT_STAT_ERROR) {
            ADXT_Stop(streams[i].player);
            ADXT_ClearErrCode(streams[i].player);
            streams[i].paused = 0;
            ADXT_Destroy(streams[i].player);
            int music = streams[i].sound;
            streams[i].player = 0;
            if (music_count_hook() > music && music >= 0) {
                if (in != -1) {
                    if (streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
                        track_retry_sound = music;
                        streams[i].kind = STREAM_KIND_TRACK;
                        streams[i].volume = (float)track_in_target;
                        track_retry_waiting = 1;
                        track_retry_frames = TRACK_RETRY_DELAY;
                        track_retry_stream = i;
                        track_retry_volume = (float)track_in_target;
                        // @bug memory: if there is no old track, out is -1.
                        // this stops and destroys streams[-1].player
#ifdef NGB_ARM64
                        if (out != -1)
#endif
                        {
                            ADXT_Stop(streams[out].player);
                            streams[out].paused = 0;
                            ADXT_Destroy(streams[out].player);
                            streams[out].player = 0;
                        }
                    }
                } else {
                    track_retry_waiting = 1;
                    track_retry_frames = TRACK_RETRY_DELAY;
                    track_retry_sound = music;
                    track_retry_stream = i;
                    if (track_fade_frames) {
                        track_retry_volume = (float)track_fade_target;
                        track_fade_frames = 0;
                    } else {
                        track_retry_volume = streams[i].volume;
                    }
                }
            }
        }
    }
    track_retry_step();
    partitions_load_step();
}

#define TRACK_TIME_PER_SECOND 60.0F

int track_time_played(void)
{
    int played = 0;
    for (unsigned int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_TRACK) {
            int count;
            int rate;
            ADXT_GetTime(streams[i].player, &count, &rate);
            if (rate == 0) {
                rate = 1;
            }
            float seconds = (double)count / rate;
            played = (int)(seconds * TRACK_TIME_PER_SECOND);
            break;
        }
    }
    return played;
}

int stream_sound_is_playing(int sound)
{
    int playing = 0;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *stream = &streams[i];
        if (stream->player && stream->kind == STREAM_KIND_SOUND &&
            stream->sound == sound) {
            playing = 1;
        }
    }
    return playing;
}

int stream_sound_find(int sound)
{
    int found = -1;
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player && streams[i].kind == STREAM_KIND_SOUND &&
            streams[i].sound == sound) {
            found = i;
            break;
        }
    }
    return found;
}

void stream_3d_defaults_set(int stream)
{
    IDirectSoundBuffer *buffer;
    adxxb_get_sound_buffer(streams[stream].player, (void **)&buffer);
    IDirectSoundBuffer_SetRolloffFactor(buffer, 1.0F, DS3D_DEFERRED);
    IDirectSoundBuffer_SetDistanceFactor(buffer, 1.0F, DS3D_DEFERRED);
    IDirectSoundBuffer_SetMinDistance(buffer, streams[stream].min_distance,
                                      DS3D_DEFERRED);
    IDirectSoundBuffer_SetMaxDistance(buffer, streams[stream].max_distance,
                                      DS3D_DEFERRED);
    IDirectSoundBuffer_SetHeadroom(buffer, 0);
}

void stream_place(int stream)
{
    IDirectSoundBuffer *buffer;
    adxxb_get_sound_buffer(streams[stream].player, (void **)&buffer);
    matrix_push_or_base(&camera_matrices.view);
    Vector place = *streams[stream].position;
    matrix_current_transform_point_in_place(&place.x);
    IDirectSoundBuffer_SetPosition(buffer, place.x, place.y, place.z,
                                   DS3D_DEFERRED);
    matrix_pop(1);
}

void sound_system_stop(void)
{
    ADXM_ShutdownThrd();
    mwrna_finish_hook();
    adx_fic_destroy(root_file_cache);
    adx_fic_destroy(file_cache_unmade_2);
    adx_fic_destroy(file_cache_unmade_1);
    adx_shutdown_file_system();
    if (adx_dsound) {
        IDirectSound_Release(adx_dsound);
        adx_dsound = 0;
    }
}
