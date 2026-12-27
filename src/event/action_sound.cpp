// the actions on the music and the sounds

#include "event/actions.h"
#include "game/requests.h"
#include "game/world.h"
#include "map/music.h"
#include "math/vector.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "unit/unit.h"

unsigned char music_up;

unsigned char event_music_held;

bool action_music_fade_up(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (music_up != 1) {
        music_up = 1;
        if (!event_music_held && !music_overriding) {
            music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
    }
    return true;
}

bool action_music_fade_down(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (music_up) {
        music_up = 0;
        if (!event_music_held && !music_overriding) {
            music_fade(0, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
    }
    return true;
}

bool action_music_set_fading_in(unsigned char mode, int sound)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (event_music_held && sound == event_music) {
        return true;
    }
    event_music_held = 1;
    event_music = sound;
    if (music_overriding) {
        return true;
    }
    if (sound != MUSIC_NONE) {
        music_play_fading_in(sound, 100, EVENT_MUSIC_FADE_FRAMES);
    } else {
        music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
    }
    return true;
}

bool action_music_set(int sound, unsigned char mode)
{
    if (mode != ACTION_DONE) {
        if (mode == ACTION_WAIT) {
            return false;
        }
        if (event_music_held && sound == event_music) {
            return true;
        }
        event_music_held = 1;
        event_music = sound;
        if (music_overriding) {
            return true;
        }
        if (sound != MUSIC_NONE) {
            music_play(sound);
        } else {
            music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
    }
    return true;
}

bool action_music_fade_to(unsigned char mode, int percent, int frames)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    music_fade(percent, FADE_FROM_CURRENT, frames);
    return true;
}

bool action_sound_play(unsigned char mode, int sound)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    sound_start_unplaced(sound);
    return true;
}

bool action_sound_play_at(int sound, unsigned char mode, const Vector *position)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    sound_start(sound, SOUND_NO_UNIT, 0, position);
    return true;
}

bool action_sound_play_on_unit(int sound, unsigned char family,
                               unsigned short kind, unsigned char number,
                               unsigned char mode)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Unit *unit = 0;
    int index = unit_find(family, kind, number);
    if (index < UNITS) {
        // @bug memory: unit is never set from index, so the sound's place is
        // positions[0] of a Unit at address 0
        sound_start(sound, index, 0, &unit->positions[0]);
        result = true;
    }
    return result;
}

bool action_sound_play_fading_up(unsigned char mode, int sound, int frames)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    sound_start_unplaced(sound);
    channels_fade(sound, 100, FADE_FROM_CURRENT, frames);
    return true;
}

#define STREAM_FADE_OUT_FRAMES 60
#define CHANNEL_FADE_OUT_FRAMES 5
#define FADE_TO_STOP (-1) // stop when channels_fade finishes

bool action_sound_fade_out(unsigned char mode, int sound)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if ((unsigned int)sound >= SOUND_STREAM) {
        stream_sound_fade(sound, 100, 0, STREAM_FADE_OUT_FRAMES);
        return true;
    }
    channels_fade(sound, FADE_TO_STOP, FADE_FROM_CURRENT,
                  CHANNEL_FADE_OUT_FRAMES);
    return true;
}

void event_music_release(void)
{
    if (event_music_held) {
        event_music_held = 0;
        event_music = MUSIC_NONE;
        if (!music_up) {
            music_fade(0, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
    }
}
