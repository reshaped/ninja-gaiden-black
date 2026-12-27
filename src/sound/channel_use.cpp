#include <dsound.h>
#include "math/vector.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "sound/table.h"

// @hack link: bank_sound_start repeats the body of bank_sound_start_at instead
// of calling it with a gain of 0 and no position. the copy keeps
// bank_sound_start out of line at its calls
int bank_sound_start(int sound, int unit)
{
    int channel = -1;
    SoundBank *bank = sound_bank_find(sound, unit);
    int terms[SOUND_TERMS];
    int volume = sound_volume(SOUND_KIND_BANK, sound, terms);
    if (bank) {
        sound_filter_select(bank, SOUND_INDEX(sound));
        channel = bank_sound_play(bank, SOUND_INDEX(sound), 0, volume, 0, 0);
        if (channel != -1) {
            channel_uses[channel].paused = 0;
            channel_uses[channel].sound = sound;
            channel_uses[channel].unit = unit;
            channel_uses[channel].terms.level = terms[SOUND_TERM_LEVEL];
            channel_uses[channel].terms.scale = terms[SOUND_TERM_SCALE];
            channel_uses[channel].terms.percent = terms[SOUND_TERM_PERCENT];
            channel_uses[channel].terms.volume = terms[SOUND_TERM_VOLUME];
            channel_uses[channel].bank = bank;
            channel_uses[channel].position = 0;
        }
    }
    return channel;
}

int bank_sound_start_at(int sound, int unit, int gain, const Vector *position)
{
    int channel = -1;
    SoundBank *bank = sound_bank_find(sound, unit);
    int terms[SOUND_TERMS];
    int volume = sound_volume(SOUND_KIND_BANK, sound, terms);
    if (bank) {
        sound_filter_select(bank, SOUND_INDEX(sound));
        channel = bank_sound_play(bank, SOUND_INDEX(sound), gain, volume,
                                  position, 0);
        if (channel != -1) {
            channel_uses[channel].paused = 0;
            channel_uses[channel].sound = sound;
            channel_uses[channel].unit = unit;
            channel_uses[channel].terms.level = terms[SOUND_TERM_LEVEL];
            channel_uses[channel].terms.scale = terms[SOUND_TERM_SCALE];
            channel_uses[channel].terms.percent = terms[SOUND_TERM_PERCENT];
            channel_uses[channel].terms.volume = terms[SOUND_TERM_VOLUME];
            channel_uses[channel].bank = bank;
            channel_uses[channel].position = position;
        }
    }
    return channel;
}

int stream_sound_play(int sound, const Vector *position)
{
    int terms[SOUND_TERMS];
    int stream = -1;
    sound_volume(SOUND_KIND_STREAM, sound, terms);
    if ((unsigned int)sound >= SOUND_STREAM) {
        sound -= SOUND_STREAM;
    }
    if (sound && sound < stream_sound_list()->count) {
        stream = stream_sound_find_waiting(sound);
        if (stream < 0) {
            stream = stream_find_free();
        }
        if (stream >= 0) {
            if (position) {
                stream_sound_start(sound, stream, terms[SOUND_TERM_VOLUME],
                                   STREAM_PLACED, position);
            } else {
                stream_sound_start(sound, stream, terms[SOUND_TERM_VOLUME],
                                   STREAM_UNPLACED, 0);
            }
            stream_uses[stream].sound = sound;
            stream_uses[stream].is_stream_sound = 1;
            stream_uses[stream].terms.level = terms[SOUND_TERM_LEVEL];
            stream_uses[stream].terms.scale = terms[SOUND_TERM_SCALE];
            stream_uses[stream].terms.percent = terms[SOUND_TERM_PERCENT];
            stream_uses[stream].terms.volume = terms[SOUND_TERM_VOLUME];
        }
    }
    return stream;
}

void music_play(int music)
{
    int terms[SOUND_TERMS];
    sound_volume(SOUND_KIND_MUSIC, music, terms);
    if (music_playing == music) {
        return;
    }
    if (music >= music_list()->count || music < 0) {
        return;
    }
    if (!music_name_unchecked(music)) {
        return;
    }
    if (music_playing != MUSIC_NONE) {
        music_stop();
    }
    int stream = stream_find_free();
    track_start(music, stream, terms[SOUND_TERM_VOLUME]);
    // @bug memory: with no stream free, stream is -1. track_start plays
    // nothing, but these stores write before stream_uses
    stream_uses[stream].sound = music;
    stream_uses[stream].is_stream_sound = 0;
    stream_uses[stream].terms.level = terms[SOUND_TERM_LEVEL];
    stream_uses[stream].terms.scale = terms[SOUND_TERM_SCALE];
    stream_uses[stream].terms.percent = terms[SOUND_TERM_PERCENT];
    stream_uses[stream].terms.volume = terms[SOUND_TERM_VOLUME];
}

// @hack link: channels_stop repeats channel_use_clear rather than calling it.
// the copy preserves the code of the functions that inline channels_stop
void channels_stop(int which)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        SoundChannel *channel = &channels[i];
        ChannelUse *use = &channel_uses[i];
        int stop;
        switch (which) {
        case CHANNELS_ALL:
            stop = 1;
            break;
        case CHANNELS_UNKEPT:
            stop = !(use->sound & SOUND_KEPT);
            break;
        case CHANNELS_FADE_KEPT:
            if (use->sound & SOUND_KEPT) {
                channel->fade_frames = CHANNEL_FADE_STOP | KEPT_FADE_FRAMES;
                channel->final_volume = 0;
                channel->volume_step =
                    channel->volume * (1.0F / KEPT_FADE_FRAMES);
                use->paused = 0;
                use->sound = 0;
                use->unit = CHANNEL_FREE_UNIT;
                use->position = 0;
            }
            continue;
        default:
            stop = use->sound == which;
            break;
        }
        if (stop) {
            channel_stop(i);
            // @hack redundant: channel_stop already cleared this entry
            use->paused = 0;
            use->sound = 0;
            use->unit = CHANNEL_FREE_UNIT;
            use->position = 0;
        }
    }
}

void channels_stop_unit(int unit)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (unit == channel_uses[i].unit) {
            channel_stop(i);
            // @hack redundant: channel_stop already cleared this entry
            channel_use_clear(i);
        }
    }
}

void channels_stop_unit_hits(int unit)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (unit == channel_uses[i].unit &&
            (channel_uses[i].sound & SOUND_CUT_BY_HIT)) {
            channel_stop(i);
            // @hack redundant: channel_stop already cleared this entry
            channel_use_clear(i);
        }
    }
}

void channels_stop_sound_at(int sound, const Vector *position)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (channel_uses[i].sound == sound &&
            channel_uses[i].position == position) {
            channel_stop(i);
            // @hack redundant: channel_stop already cleared this entry
            channel_use_clear(i);
        }
    }
}

void stream_sounds_end(int unused)
{
    stream_sounds_release_all(unused);
    stream_sound_fade_end();
}

void channels_pause(int which)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        ChannelUse *use = &channel_uses[i];
        SoundChannel *channel = &channels[i];
        if (which == CHANNELS_ALL || which == use->unit) {
            use->paused = 1;
            if (channel->buffer) {
                IDirectSoundBuffer_GetStatus(channel->buffer, &channel->status);
                // @bug logic: a sound that channels_update has yet to start
                // isn't playing, so it isn't held, and plays through the
                // pause. channels_resume moves it all the same, to the cursor
                // of the channel's last pause
                if (DSBSTATUS_PLAYING ==
                    (channel->status & DSBSTATUS_PLAYING)) {
                    IDirectSoundBuffer_GetCurrentPosition(
                        channel->buffer, &channel->position, 0);
                    channel->paused = 1;
                    IDirectSoundBuffer_StopEx(channel->buffer, 0, 0);
                }
            }
        }
    }
}

void channels_resume(int which)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        ChannelUse *use = &channel_uses[i];
        SoundChannel *channel = &channels[i];
        if ((which == CHANNELS_ALL || which == use->unit) && use->paused == 1) {
            use->paused = 0;
            if (channel->buffer) {
                IDirectSoundBuffer_SetCurrentPosition(channel->buffer,
                                                      channel->position);
                channel->paused = 0;
                IDirectSoundBuffer_Play(channel->buffer, 0, 0,
                                        channel->play_flags);
            }
        }
    }
}

void stream_sound_fade(int sound, int from, int to, int frames)
{
    StreamFade request;
    request.sound = sound;
    if ((unsigned int)request.sound >= SOUND_STREAM) {
        request.sound -= SOUND_STREAM;
    }
    request.from = from;
    request.to = to;
    request.frames = frames;
    stream_sound_fade_start(&request);
}

void music_fade(int percent, int from, int frames)
{
    int terms[SOUND_TERMS];
    sound_volume(SOUND_KIND_MUSIC, music_playing, terms);
    track_fade_set(track_fade_mode, from,
                   terms[SOUND_TERM_LEVEL] * terms[SOUND_TERM_SCALE] *
                       terms[SOUND_TERM_PERCENT] * percent / (100 * 100 * 100),
                   frames);
    track_fade_mode = TRACK_FADE_PLAIN;
}

void music_play_fading_in(int music, int percent, int frames)
{
    if (music_playing == music) {
        return;
    }
    if (music >= music_list()->count || music < 0) {
        return;
    }
    if (!music_name_unchecked(music)) {
        return;
    }
    if (frames <= 0) {
        frames = MUSIC_FADE_IN_DEFAULT_FRAMES;
    }
    int terms[SOUND_TERMS];
    sound_volume(SOUND_KIND_MUSIC, music, terms);
    track_start_fading_in(music, frames, stream_find_free(), percent,
                          terms[SOUND_TERM_VOLUME] * percent / 100);
}

void channel_fade(int channel, int from, int to, int frames)
{
    int start = from;
    if (frames == 0) {
        frames = 1;
    }
    if (!channel_uses[channel].bank) {
        return;
    }
    if (!channel_uses[channel].sound) {
        return;
    }
    short gain_percent = 100;
    // @hack redundant: sound_extra already applies SOUND_INDEX
    SoundExtra *extra = sound_extra(channel_uses[channel].bank,
                                    SOUND_INDEX(channel_uses[channel].sound));
    if (extra) {
        gain_percent = extra->gain + 100;
    }
    int terms[SOUND_TERMS];
    sound_volume(SOUND_KIND_BANK, channel_uses[channel].sound, terms);
    int factor =
        gain_percent * terms[SOUND_TERM_LEVEL] * terms[SOUND_TERM_SCALE];
    int target = factor * to / (100 * 100 * 100);
    if (start != FADE_FROM_CURRENT) {
        start = factor * start / (100 * 100 * 100);
    }
    channel_fade_start(channel, start, frames, target);
}

void channels_fade(int which, int to, int from, int frames)
{
    if (frames == 0) {
        frames = 1;
    }
    int stop = 0;
    if (to < 0) {
        to = 0;
        stop = CHANNEL_FADE_STOP;
    }
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (which == CHANNELS_ALL || which == channel_uses[i].sound) {
            channel_fade(i, from, to, stop | frames);
        }
    }
}
