#include <dsound.h>
#include <math.h>
#include <string.h>
#include "camera/view.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "movie/movie.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/stream.h"
#include "sound/mix/values.inc"

// last nonzero channel_attenuation input. never read
float channel_volume_cached = CHANNEL_VOLUME_CACHED_INITIAL;

// last nonzero stream_attenuation input, at most 100
float stream_volume_cached = STREAM_VOLUME_CACHED_INITIAL;

// nothing reads it
char *unread_common_bank = common_bank;

short volume_attenuations[100] = {
#include "sound/mix/volume_attenuations.inc"
};

int unread_44d9f0 = UNREAD_NUMBER;

// what channel_attenuation last returned. nothing else reads it
int channel_attenuation_cached = 0;

// stream_attenuation's result for stream_volume_cached
int stream_attenuation_cached = 0;

// replace from with the direction from that point to next
static inline void sound_vector_to(SoundVector *from, const SoundVector *next)
{
    from->x = next->x - from->x;
    from->y = next->y - from->y;
    from->z = next->z - from->z;
}

int stream_find_free(void)
{
    int i;
    for (i = 0; i < SOUND_STREAMS; i++) {
        if (!streams[i].player) {
            break;
        }
    }
    if (i >= SOUND_STREAMS) {
        return -1;
    }
    return i;
}

void sound_buffer_create(WAVEFORMATEX *format, LPDIRECTSOUNDBUFFER *buffer)
{
    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof desc);
    desc.dwSize = sizeof desc;
    desc.dwFlags = format->nChannels == 1 ? DSBCAPS_LOCDEFER | DSBCAPS_CTRL3D
                                          : DSBCAPS_LOCDEFER;
    // @hack redundant: dwBufferBytes cleared again after the memset
    desc.dwBufferBytes = 0;
    desc.lpwfxFormat = format;
    IDirectSound_CreateSoundBuffer(dsound, &desc, buffer, 0);
}

int channel_attenuation(float volume)
{
    if (volume == 0.0F) {
        channel_attenuation_cached = DSBVOLUME_MIN;
        return DSBVOLUME_MIN;
    }
    if (volume > 100.0F) {
        volume = 100.0F;
    }
    channel_volume_cached = volume;
    float decibels = log10(volume * 0.01F) * 20.0F;
    channel_attenuation_cached = (int)(decibels * 100.0F);
    if (channel_attenuation_cached < DSBVOLUME_MIN) {
        channel_attenuation_cached = DSBVOLUME_MIN;
    }
    return channel_attenuation_cached;
}

int stream_attenuation(float volume)
{
    if (volume == 0.0F) {
        return STREAM_ATTENUATION_MIN;
    }
    if (volume > 100.0F) {
        volume = 100.0F;
    }
    if (stream_volume_cached == volume) {
        return stream_attenuation_cached;
    }
    stream_volume_cached = volume;
    float decibels = log10(volume * 0.01F) * 20.0F;
    stream_attenuation_cached = (int)(decibels * 10.0F);
    return stream_attenuation_cached;
}

void channels_reset(void)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        channels[i].buffer = 0;
        channels[i].placed = 0;
        channels[i].source = 0;
        channels[i].play = 0;
        channels[i].volume = 0.0F;
        channels[i].volume_step = 0.0F;
        channels[i].final_volume = 0;
        channels[i].fade_frames = 0;
    }
}

void channels_update(void)
{
    // the sounds are in the camera's space, with the listener at the origin
    matrix_stack_push();
    matrix_copy_inline(&matrix_current, &camera_matrices.view);
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        SoundChannel *channel = &channels[i];
        if (!channel->buffer) {
            continue;
        }
        if (channel->fade_frames) {
            channel->attenuation_dirty = 1;
            channel->attenuation = channel_attenuation(channel->volume);
            channel->fade_frames--;
            if (channel->fade_frames == 0) {
                // @bug logic: the buffer reaches final_volume but
                // channel->volume stays one step behind. FADE_FROM_CURRENT
                // starts the next fade at that stale volume
                int final_volume = channel->final_volume;
                long attenuation;
                if (final_volume == 0) {
                    attenuation = DSBVOLUME_MIN;
                } else {
                    if (final_volume > 100) {
                        final_volume = 100;
                    }
                    attenuation = volume_attenuations[final_volume - 1];
                }
                channel->attenuation = attenuation;
            } else if (channel->fade_frames == CHANNEL_FADE_STOP) {
                IDirectSoundBuffer_StopEx(channel->buffer, 0, 0);
                channel->attenuation_dirty = 0;
                channel->fade_frames = 0;
            } else {
                channel->volume -= channel->volume_step;
            }
        }
        if (channel->attenuation_dirty) {
            IDirectSoundBuffer_SetVolume(channel->buffer, channel->attenuation);
            channel->attenuation_dirty = 0;
        }
        if (channel->play) {
            if (channel->play == CHANNEL_PLAY_ONCE) {
                IDirectSoundBuffer_Play(channel->buffer, 0, 0, 0);
            } else {
                IDirectSoundBuffer_Play(channel->buffer, 0, 0, DSBPLAY_LOOPING);
            }
        }
        IDirectSoundBuffer_GetStatus(channel->buffer, &channel->status);
        if (DSBSTATUS_PLAYING == (channel->status & DSBSTATUS_PLAYING) ||
            channel->play) {
            // @hack redundant: the test of play before its clear
            if (channel->play) {
                channel->play = 0;
            }
            if (channel->placed == 1 && channel->format.nChannels == 1) {
                channel->place = *channel->source;
                sound_vector_to(&channel->velocity, &channel->place);
                matrix_current_transform_point_in_place(&channel->place.x);
                matrix_current_transform_direction_in_place(
                    &channel->velocity.x);
                IDirectSoundBuffer_SetPosition(
                    channel->buffer, channel->place.x, channel->place.y,
                    channel->place.z, DS3D_DEFERRED);
                IDirectSoundBuffer_SetVelocity(
                    channel->buffer, channel->velocity.x, channel->velocity.y,
                    channel->velocity.z, DS3D_DEFERRED);
                channel->velocity = *channel->source;
            }
        } else if (!channel->paused) {
            IDirectSoundBuffer_Release(channel->buffer);
            channel->buffer = 0;
            channel_freed_hook(i);
            // @hack redundant: paused and play set to 0, as tested above
            channel->paused = 0;
            channel->placed = 0;
            channel->source = 0;
            channel->play = 0;
            channel->age = 0;
            // @hack redundant: a second channel_freed_hook, to no effect
            channel_freed_hook(i);
        }
        if (channel->buffer) {
            channel->age++;
        }
    }
    matrix_stack_pop();
    IDirectSound_SetPosition(dsound, 0.0F, 0.0F, 0.0F, DS3D_DEFERRED);
    IDirectSound_SetVelocity(dsound, 0.0F, 0.0F, 0.0F, DS3D_DEFERRED);
    IDirectSound_CommitDeferredSettings(dsound);
}

void track_fade_step(void)
{
    if (!track_fade_frames || tracks_paused_for_movie) {
        return;
    }
    track_volume -= track_fade_rate;
    tracks_set_volume(track_volume);
    if (--track_fade_frames == 0) {
        if (track_fade_saved == TRACK_FADE_BACK) {
            track_volume = track_fade_saved_volume;
            track_fade_frames = track_fade_saved_frames;
            track_fade_target = track_fade_saved_target;
            track_fade_rate = track_fade_saved_rate;
            track_fade_saved = TRACK_FADE_PLAIN;
        } else {
            float target = (float)track_fade_target;
            tracks_set_volume(target);
            track_volume = target;
        }
    }
}

void stream_sound_fade_start(StreamFade *request)
{
    StreamFade *fade = &stream_sound_fade_state;
    int stream = stream_sound_find(request->sound);
    if (stream == -1) {
        return;
    }
    fade->stream = stream;
    fade->active = 1;
    fade->sound = request->sound;
    fade->from = request->from < 0.0F ? 0.0F : request->from;
    fade->to = request->to < 0.0F ? 0.0F : request->to;
    int frames = request->frames;
    if (frames <= 0) {
        frames = 1;
    }
    fade->frames = frames;
    fade->step = (fade->to - fade->from) / (float)frames;
    fade->percent = fade->from;
    // @hack redundant: stream_sound_find already tested this condition. the two
    // statements after return are unreachable
    if (streams[stream].player && streams[stream].kind == STREAM_KIND_SOUND) {
        fade->base = streams[stream].volume;
        return;
    }
    fade->active = 0;
    stream_sounds_release(request->sound);
}

void stream_sound_fade_step(void)
{
    StreamFade *fade = &stream_sound_fade_state;
    if (!fade->active) {
        return;
    }
    int in_use[SOUND_STREAMS];
    stream_sounds_in_use(in_use);
    // @bug logic: the fade follows the slot, so a replacement sound inherits
    // percentages of the old volume. fading to zero leaves the replacement
    // playing at the last fade volume
    if (in_use[fade->stream]) {
        float percent;
        if (fade->frames > 0 && --fade->frames != 0) {
            percent = fade->percent + fade->step;
            if (fade->step < 0.0F) {
                if (fade->percent < fade->to) {
                    percent = fade->to;
                    fade->active = 0;
                }
            } else {
                if (fade->percent > fade->to) {
                    percent = fade->to;
                    fade->active = 0;
                }
            }
        } else {
            percent = fade->to;
            fade->active = 0;
        }
        fade->percent = percent;
        if (percent <= 0.0F) {
            fade->active = 0;
            stream_sounds_release(fade->sound);
        } else {
            stream_sound_set_volume(fade->stream, fade->base * percent * 0.01F);
        }
    } else {
        fade->active = 0;
    }
}
