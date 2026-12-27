#pragma once
#include "sound/reverb.h"
#include <dsound.h>
#include <cstdint>

class CDirectSoundSettings;

// The DirectSound device that the game and its ADX library call. Buffers of
// 16-bit samples go to stream_buffer.h, and those of Xbox ADPCM to
// bank_buffer.h. A call that asks for anything else stops the run.
namespace ngb
{
// The library's settings of the whole device, with its defaults until the game
// sets others: the listener and the headroom of each mix bin.
CDirectSoundSettings &sound_settings();

// What a voice adds to a mix bin at this attenuation, in 65536ths. A bin halves
// all that it gets for each step of its headroom.
int32_t mix_bin_gain(DWORD bin, unsigned attenuation);
// The mix leaves out the bin for low frequencies. Say so in the log the first
// time that a sound sends anything there.
void note_low_frequencies(const DSMIXBINS &bins);

// The room that the listener is in.
sound::Room listener_room();
void set_listener_room(const DSI3DL2LISTENER &room);
void place_listener(float x, float y, float z);
void move_listener(float x, float y, float z);
// Apply what the game has put off, to the sounds that play.
void commit_sounds();
} // namespace ngb
