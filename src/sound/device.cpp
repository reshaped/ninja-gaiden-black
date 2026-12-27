#include <dsound.h>
#include <string.h>
#include "file/root.h"
#include "file/slots.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/disc_error.h"
#include "sound/device/text.inc"

LPDIRECTSOUND dsound;

// playback offset in samples when the header supplies samples_per_block and
// nBlockAlign, otherwise in bytes. always zero
unsigned int sound_start_offset;

int unread_bb4c08;

// the rolloff of a placed sound that is given none
float channel_rolloff;

// what IDirectSound_DownloadEffectsImage gave. nothing reads it
DSEFFECTIMAGEDESC *sound_effects_image;

int unread_bb4c4c[4][2];

int sound_effects_image_load(const char *name);

void sound_device_start(void)
{
    char path[128];
    if (DirectSoundCreate(0, &dsound, 0) < 0) {
        return;
    }
    DirectSoundUseFullHRTF();
    if (IDirectSound_SetCooperativeLevel(dsound, 0, DSSCL_PRIORITY) < 0) {
        return;
    }
    root_path_join(path, EFFECTS_IMAGE_FILE_TEXT);
    if (sound_effects_image_load(path) < 0) {
        disc_error_show();
        return;
    }
    sound_system_start(dsound);
    unread_bb4c08 = -1;
    channels_reset();
    sound_min_distance = SOUND_MIN_DISTANCE_DEFAULT;
    sound_max_distance = SOUND_MAX_DISTANCE_DEFAULT;
    sound_start_offset = 0;
    channel_rolloff = CHANNEL_ROLLOFF_DEFAULT;
    tracks_refresh_volumes(music_level);
    stream_sounds_set_volume(stream_sound_level);
    track_volume = (float)music_level;
    track_fade_frames = 0;
    track_fade_saved = TRACK_FADE_PLAIN;
    track_fade_saved_frames = 0;
    track_fade_saved_volume = 0.0F;
    track_fade_saved_target = 0;
    track_fade_saved_rate = 0.0F;
    track_scale_state = TRACK_SCALE_OFF;
    track_scale_frames = 0;
    track_scale_end = 1.0F;
    track_scale_step = 0.0F;
    track_scale = 1.0F;
    reverb_preset = REVERB_DEFAULT;
    IDirectSound_SetI3DL2Listener(dsound, &reverb_presets[REVERB_DEFAULT],
                                  DS3D_IMMEDIATE);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_FRONT_LEFT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_FRONT_RIGHT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_FRONT_CENTER, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_LOW_FREQUENCY, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_BACK_LEFT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_BACK_RIGHT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_I3DL2, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_XTLK_FRONT_LEFT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_XTLK_FRONT_RIGHT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_XTLK_BACK_LEFT, 0);
    IDirectSound_SetMixBinHeadroom(dsound, DSMIXBIN_XTLK_BACK_RIGHT, 0);
    int i = 0;
    do {
        unread_bb4c4c[i][1] = -1;
    } while (++i < 4);
    stream_sound_fade_state.active = 0;
}

// the effects image's indexes of its reverb and its crosstalk
#define EFFECTS_IMAGE_REVERB 4
#define EFFECTS_IMAGE_CROSSTALK 5

// download the effects image in the file at name to dsound. it returns a
// negative value for a failure, as for a file that won't open or read
int sound_effects_image_load(const char *name)
{
    int file = file_open_read(name);
    if (file == -1) {
        return -1;
    }
    int size = file_size(file);
    char *image = new char[size];
    if (file_read(file, image, size) != 1) {
        // @bug memory: a failed read leaves the file open and image in memory.
        // neither is missed, since the disc error that follows never ends
        return -1;
    }
    DSEFFECTIMAGELOC locations;
    locations.dwI3DL2ReverbIndex = EFFECTS_IMAGE_REVERB;
    locations.dwCrosstalkIndex = EFFECTS_IMAGE_CROSSTALK;
    HRESULT result = IDirectSound_DownloadEffectsImage(
        dsound, image, size, &locations, &sound_effects_image);
    file_close(file);
    delete[] image;
    return result;
}

void channel_play(SoundRequest *request)
{
    SoundChannel *channel = &channels[request->channel];
    channel->age = 0;
    SoundExtra *extra = 0;
    int index = SOUND_INDEX(request->sound);
    SoundBank *bank = request->bank;
    // @hack redundant: the cast of the count to int
    if (index >= (int)bank->count) {
        return;
    }
    unsigned int offset = bank->offsets[index];
    if (!offset) {
        return;
    }
    channel->bank = request->bank;
    SoundHeader *header =
        (SoundHeader *)((char *)request->bank + (offset & ~SOUND_HAS_EXTRA));
    WAVEFORMATEX *format = &header->format;
    if (offset & SOUND_HAS_EXTRA) {
        extra = (SoundExtra *)(header + 1);
    }
    float volume;
    if (request->given) {
        volume =
            ((float)request->gain + 100.0F) * (float)request->volume * 0.01F;
    } else if (extra) {
        volume = ((float)extra->gain + 100.0F) * (float)request->volume * 0.01F;
    } else {
        volume = (float)request->volume;
    }
    sound_buffer_create(format, &channel->buffer);
    channel->format = *format;
    IDirectSoundBuffer_SetBufferData(channel->buffer, 0, 0);
    if (extra) {
        IDirectSoundBuffer_SetBufferData(channel->buffer, extra + 1,
                                         header->size);
    } else {
        IDirectSoundBuffer_SetBufferData(channel->buffer, header + 1,
                                         header->size);
    }
    if (header->samples_per_block && header->format.nBlockAlign) {
        IDirectSoundBuffer_SetCurrentPosition(
            channel->buffer, sound_start_offset / header->samples_per_block *
                                 header->format.nBlockAlign);
    } else {
        IDirectSoundBuffer_SetCurrentPosition(channel->buffer,
                                              sound_start_offset);
    }
    channel->attenuation = channel_attenuation(volume);
    channel->attenuation_dirty = 1;
    IDirectSoundBuffer_SetHeadroom(channel->buffer, 0);
    channel->volume = volume;
    if (request->position) {
        if (request->mix_bins) {
            IDirectSoundBuffer_SetMixBins(channel->buffer, request->mix_bins);
        } else {
            DSMIXBINS bins;
            DSMIXBINVOLUMEPAIR pairs[8];
            bins.dwMixBinCount = sizeof pairs / sizeof pairs[0];
            bins.lpMixBinVolumePairs = pairs;
            pairs[0].dwMixBin = DSMIXBIN_XTLK_FRONT_LEFT;
            pairs[0].lVolume = 0;
            pairs[1].dwMixBin = DSMIXBIN_XTLK_BACK_LEFT;
            pairs[1].lVolume = 0;
            pairs[2].dwMixBin = DSMIXBIN_XTLK_FRONT_RIGHT;
            pairs[2].lVolume = 0;
            pairs[3].dwMixBin = DSMIXBIN_XTLK_BACK_RIGHT;
            pairs[3].lVolume = 0;
            pairs[4].dwMixBin = DSMIXBIN_FRONT_CENTER;
            pairs[4].lVolume = 0;
            pairs[5].dwMixBin = DSMIXBIN_I3DL2;
            pairs[5].lVolume = 0;
            pairs[6].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
            pairs[6].lVolume = 0;
            pairs[7].dwMixBin = DSMIXBIN_FXSEND_15;
            pairs[7].lVolume = DSBVOLUME_MIN;
            IDirectSoundBuffer_SetMixBins(channel->buffer, &bins);
        }
        float min_distance = sound_min_distance;
        float max_distance = sound_max_distance;
        float rolloff = channel_rolloff;
        if (request->given) {
            if (request->min_distance >= 0.0F) {
                min_distance = request->min_distance;
            }
            if (request->max_distance >= 0.0F) {
                max_distance = request->max_distance;
            }
            if (request->rolloff >= 0.0F) {
                rolloff = request->rolloff;
            }
        } else if (extra) {
            if (extra->min_distance >= 0.0F) {
                min_distance = extra->min_distance;
            }
            if (extra->max_distance >= 0.0F) {
                max_distance = extra->max_distance;
            }
            if (extra->rolloff >= 0.0F) {
                rolloff = extra->rolloff;
            }
        }
        IDirectSoundBuffer_SetMinDistance(channel->buffer, min_distance,
                                          DS3D_DEFERRED);
        IDirectSoundBuffer_SetMaxDistance(channel->buffer, max_distance,
                                          DS3D_DEFERRED);
        IDirectSoundBuffer_SetRolloffFactor(channel->buffer, rolloff,
                                            DS3D_DEFERRED);
        channel->placed = 1;
    } else if (request->mix_bins) {
        IDirectSoundBuffer_SetMixBins(channel->buffer, request->mix_bins);
    }
    if (header->loop_start) {
        IDirectSoundBuffer_SetLoopRegion(
            channel->buffer,
            header->loop_start / header->samples_per_block *
                header->format.nBlockAlign,
            (header->loop_end - header->loop_start) /
                header->samples_per_block * header->format.nBlockAlign);
        channel->play = CHANNEL_PLAY_LOOPING;
        channel->paused = 0;
        channel->play_flags = DSBPLAY_LOOPING;
    } else {
        channel->play = CHANNEL_PLAY_ONCE;
        channel->paused = 0;
        channel->play_flags = request->play_flags;
    }
    if (request->position) {
        channel->source = (const SoundVector *)request->position;
        channel->velocity = *channel->source;
    }
    DSFILTERDESC filter;
    if (request->filter) {
        filter = *request->filter;
        if (channel->format.nChannels == 1) {
            if (filter.dwMode == DSFILTER_MODE_BYPASS) {
                filter.dwMode = DSFILTER_MODE_DLS2;
            } else if (filter.dwMode == DSFILTER_MODE_PARAMEQ) {
                filter.dwMode = DSFILTER_MODE_MULTI;
            }
            if (filter.adwCoefficients[2] != 0 ||
                filter.adwCoefficients[3] != 0) {
                filter.adwCoefficients[2] = 0;
                filter.adwCoefficients[3] = 0;
            }
        }
        IDirectSoundBuffer_SetFilter(channel->buffer, &filter);
    } else {
        memset(&filter, 0, sizeof filter);
        if (channel->format.nChannels == 1) {
            filter.dwMode = DSFILTER_MODE_DLS2;
        }
        filter.adwCoefficients[1] = FILTER_GAIN_ONE;
        IDirectSoundBuffer_SetFilter(channel->buffer, &filter);
    }
    channel->sound = request->sound;
    channel->fade_frames = 0;
}
