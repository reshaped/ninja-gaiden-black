#include <dsound.h>
#include <string.h>
#include "character/move.h"
#include "math/vector.h"
#include "save/system_save.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "sound/table.h"
#include "unit/unit.h"
#include "sound/play/values.inc"

typedef void (*ViewMatrixHook)(void);

int effects_level = EFFECTS_LEVEL_INITIAL;

int music_playing = MUSIC_PLAYING_INITIAL;

DSI3DL2LISTENER reverb_presets[REVERB_PRESETS] = {
#include "sound/play/reverb_presets.inc"
};

int channels_filtered;

int track_fade_mode;

ChannelUse channel_uses[SOUND_CHANNELS];

int grid_picks_recent[GRID_PICKS_RECENT];

int grid_latest_pick;

StreamUse stream_uses[SOUND_STREAMS];

DSFILTERDESC *sound_filter_next;

SoundGridPick grid_picks[UNITS];

UnitHitSound unit_hit_sounds[UNITS];

int reverb_preset;

// nothing calls through either of these hooks
SoundNameHook stream_sound_name_hook = 0;
ViewMatrixHook listener_matrix_hook = 0;

unsigned char unread_d7d2a0;

void sound_reset(void)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        channel_uses[i].paused = 0;
        channel_uses[i].sound = 0;
        channel_uses[i].unit = CHANNEL_FREE_UNIT;
        channel_uses[i].position = 0;
    }
    for (int i = 0; i < SOUND_STREAMS; i++) {
        stream_uses[i].unk_0 = 0;
        stream_uses[i].sound = 0;
        stream_uses[i].is_stream_sound = 0;
        stream_uses[i].unk_a = 0;
    }
    for (int i = 0; i < UNITS; i++) {
        grid_picks[i].row = GRID_PLACE_NONE;
        grid_picks[i].column = GRID_PLACE_NONE;
        grid_picks[i].sound = GRID_SOUND_NONE;
        unit_hit_sounds[i].family = UNIT_NO_FAMILY;
        unit_hit_sounds[i].owner_family = UNIT_NO_FAMILY;
        unit_hit_sounds[i].striker_family = UNIT_NO_FAMILY;
        unit_hit_sounds[i].owner = SOUND_NO_UNIT;
        unit_hit_sounds[i].kind = SOUND_NO_KIND;
        unit_hit_sounds[i].owner_kind = SOUND_NO_KIND;
        unit_hit_sounds[i].striker_kind = SOUND_NO_KIND;
        unit_hit_sounds[i].striker_move = MOVE_NONE;
    }
    int recent = 0;
    do {
        grid_picks_recent[recent] = GRID_SOUND_NONE;
        recent++;
    } while (recent < GRID_PICKS_RECENT);
    grid_latest_pick = 0;
    unread_d7d2a0 = 0;
    music_name_hook = music_name;
    stream_sound_name_hook = stream_sound_name;
    sound_volume_hook = sound_volume;
    music_places_hook = music_places;
    stream_places_hook = stream_places;
    channel_freed_hook = channel_use_clear;
    sound_mix_bins_hook = sound_mix_bins;
    music_count_hook = music_count;
    stream_sound_count_hook = stream_sound_count;
    listener_matrix_hook = sound_listener_matrix_set;
    track_fade_mode = TRACK_FADE_PLAIN;
    sound_filter_next = 0;
    channels_filtered = 0;
    track_scale_state = TRACK_SCALE_OFF;
    track_scale_frames = 0;
    track_scale_end = 1.0F;
    track_scale_step = 0.0F;
    track_scale = 1.0F;
}

void sound_stop_all(void)
{
    channels_stop(CHANNELS_ALL);
    stream_sounds_end(0);
    music_stop();
    channels_filtered = 0;
    sound_reverb_set(REVERB_DEFAULT);
    track_scale_state = TRACK_SCALE_OFF;
    track_scale_frames = 0;
    track_scale_end = 1.0F;
    track_scale_step = 0.0F;
    track_scale = 1.0F;
    // @hack redundant: stream_sounds_end already ended the fade
    stream_sound_fade_end();
}

void sound_reverb_set(int preset)
{
    if (preset < 0) {
        reverb_preset = REVERB_DEFAULT;
        IDirectSound_SetI3DL2Listener(dsound, &reverb_presets[REVERB_DEFAULT],
                                      DS3D_IMMEDIATE);
    } else if (preset < REVERB_PRESETS) {
        reverb_preset = preset;
        IDirectSound_SetI3DL2Listener(dsound, &reverb_presets[preset],
                                      DS3D_IMMEDIATE);
    }
    if (preset == REVERB_DEFAULT && channels_filtered) {
        channels_filtered = 0;
        channels_filter_set(0);
    }
}

void music_level_set(int level)
{
    music_level = level;
    tracks_refresh_volumes(level);
    track_volume = music_level;
}

int sound_start_unplaced(int sound)
{
    if (sound == SOUND_NONE) {
        return -1;
    }
    if ((unsigned int)sound >= SOUND_STREAM) {
        return stream_sound_play(sound - SOUND_STREAM, 0);
    }
    return bank_sound_start(sound, SOUND_NO_UNIT);
}

int sound_start(int sound, int unit, int gain, const Vector *position)
{
    if (sound == SOUND_NONE) {
        return -1;
    }
    // @hack redundant: an else after the return
    if (unit < UNITS && units[unit].sounds_and_effects_off) {
        return -1;
    } else {
        if ((unsigned int)sound >= SOUND_STREAM) {
            return stream_sound_play(sound - SOUND_STREAM, position);
        }
        return bank_sound_start_at(sound, unit, gain, position);
    }
}

int sound_start_once(int sound, int gain, int unit, const Vector *position)
{
    int result;
    memset(&result, -1, sizeof result);
    if (sound == SOUND_NONE) {
        return -1;
    }
    // @hack redundant: an else after the return
    if (unit < UNITS && units[unit].sounds_and_effects_off) {
        return -1;
    } else {
        if (!sound_is_playing(sound, unit)) {
            return (unsigned int)sound >= SOUND_STREAM
                       ? stream_sound_play(sound - SOUND_STREAM, position)
                       : bank_sound_start_at(sound, unit, gain, position);
        }
        return result;
    }
}
