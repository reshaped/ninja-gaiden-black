#include <dsound.h>
#include <string.h>
#include "movie/movie.h"
#include "save/system_save.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/stream.h"

SoundChannel channels[SOUND_CHANNELS];

void channel_fade_start(int channel, int from, int frames, int volume)
{
    SoundChannel *fading = &channels[channel];
    if (frames == 0) {
        frames = 1;
    } else if (frames == CHANNEL_FADE_STOP) {
        frames = CHANNEL_FADE_STOP | 1;
    }
    fading->fade_frames = frames;
    frames &= ~CHANNEL_FADE_STOP;
    if (from != FADE_FROM_CURRENT) {
        if (from < 0 || from >= 100) {
            fading->volume = (float)common_bank_level;
        } else {
            fading->volume = (float)from;
        }
    }
    fading->final_volume = volume;
    fading->volume_step = (fading->volume - (float)volume) / (float)frames;
}

void track_start(int music, int stream, int volume)
{
    music_playing = music;
    if (tracks_paused_for_movie) {
        tracks_resume();
        tracks_paused_for_movie = 0;
    }
    track_fade_frames = 0;
    track_volume = (float)volume;
    track_fade_saved = TRACK_FADE_PLAIN;
    if (stream >= 0) {
        track_play(music, stream, volume);
    }
}

void track_start_fading_in(int music, int frames, int stream, int percent,
                           int volume)
{
    music_playing = music;
    if (tracks_paused_for_movie) {
        tracks_resume();
        tracks_paused_for_movie = 0;
    }
    track_fade_frames = 0;
    track_volume = (float)volume;
    track_fade_saved = TRACK_FADE_PLAIN;
    if (stream >= 0) {
        track_play_fading_in(volume, frames, music, stream, percent);
    }
}

void channel_stop(int channel)
{
    if (channels[channel].buffer) {
        IDirectSoundBuffer_GetStatus(channels[channel].buffer,
                                     &channels[channel].status);
        if (DSBSTATUS_PLAYING ==
            (channels[channel].status & DSBSTATUS_PLAYING)) {
            IDirectSoundBuffer_StopEx(channels[channel].buffer, 0, 0);
        }
        channels[channel].paused = 0;
        if (channels[channel].play) {
            // @bug logic: placed and source stay set, and channel_play sets
            // them only for a placed sound. an unplaced mono sound that next
            // takes the channel plays at this source
            channels[channel].play = 0;
            IDirectSoundBuffer_Release(channels[channel].buffer);
            channels[channel].buffer = 0;
        }
    }
    channels[channel].age = 0;
    channel_freed_hook(channel);
}

void music_stop(void)
{
    track_fade_frames = 0;
    track_volume = (float)music_level;
    track_fade_saved = TRACK_FADE_PLAIN;
    if (music_playing != MUSIC_NONE) {
        tracks_release();
    }
    music_playing = MUSIC_NONE;
    tracks_paused_for_movie = 0;
    track_scale_state = TRACK_SCALE_OFF;
    track_scale_frames = 0;
    track_scale_end = 1.0F;
    track_scale_step = 0.0F;
    track_scale = 1.0F;
}

void track_fade_set(int mode, int from, int to, int frames)
{
    if (frames == 0) {
        frames = 1;
    }
    switch (mode) {
    case TRACK_FADE_KEEP:
        if (track_fade_frames) {
            track_fade_saved_frames = track_fade_frames;
            track_fade_saved = TRACK_FADE_KEEP;
            track_fade_saved_volume = track_volume;
            track_fade_saved_target = track_fade_target;
            track_fade_saved_rate = track_fade_rate;
        }
        break;
    case TRACK_FADE_BACK:
        if (track_fade_saved == TRACK_FADE_KEEP) {
            to = (int)track_fade_saved_volume;
            track_fade_saved = TRACK_FADE_BACK;
        }
        break;
    }
    // @hack redundant: the test of FADE_FROM_CURRENT, which is below 0, so
    // from >= 0 refuses it too
    if (from != FADE_FROM_CURRENT && from >= 0 && from < 100) {
        track_volume = (float)from;
    }
    track_fade_target = to;
    track_fade_frames = frames;
    track_fade_rate = (track_volume - (float)to) / (float)frames;
}

int channels_stop_in_bank(SoundBank *bank)
{
    int playing = 0;
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (channels[i].buffer && bank == channels[i].bank) {
            IDirectSoundBuffer_GetStatus(channels[i].buffer,
                                         &channels[i].status);
            if (DSBSTATUS_PLAYING == (channels[i].status & DSBSTATUS_PLAYING)) {
                IDirectSoundBuffer_StopEx(channels[i].buffer, 0, 0);
                playing = 1;
            }
            do {
                IDirectSoundBuffer_GetStatus(channels[i].buffer,
                                             &channels[i].status);
            } while (DSBSTATUS_PLAYING ==
                     (channels[i].status & DSBSTATUS_PLAYING));
            channels[i].paused = 0;
            channels[i].placed = 0;
            channels[i].source = 0;
            channels[i].play = 0;
            IDirectSoundBuffer_Release(channels[i].buffer);
            channels[i].buffer = 0;
            channels[i].age = 0;
            channel_freed_hook(i);
        }
    }
    return playing;
}

void channel_filter_set(const DSFILTERDESC *filter, int channel)
{
    DSFILTERDESC copy = *filter;
    if (channels[channel].format.nChannels == 1) {
        if (copy.dwMode == DSFILTER_MODE_BYPASS) {
            copy.dwMode = DSFILTER_MODE_DLS2;
        } else if (copy.dwMode == DSFILTER_MODE_PARAMEQ) {
            copy.dwMode = DSFILTER_MODE_MULTI;
        }
        // @hack redundant: the coefficients tested before they are cleared
        if (copy.adwCoefficients[2] != 0 || copy.adwCoefficients[3] != 0) {
            copy.adwCoefficients[2] = 0;
            copy.adwCoefficients[3] = 0;
        }
    }
    IDirectSoundBuffer_SetFilter(channels[channel].buffer, &copy);
}

void channel_filter_default(int channel, DSFILTERDESC *filter)
{
    memset(filter, 0, sizeof *filter);
    if (channels[channel].format.nChannels == 1) {
        filter->dwMode = DSFILTER_MODE_DLS2;
    }
    filter->adwCoefficients[1] = FILTER_GAIN_ONE;
}
