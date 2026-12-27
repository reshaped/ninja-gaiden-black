#pragma once
#include "sound/ring.h"
#include <cstdint>
#include <functional>
#include <span>

namespace ngb
{
// One blank's share of the mix, 800 or 801 frames of 48 kHz with the left
// sample first.
struct BlankSound {
    std::span<const int16_t> mix;
    // The parts that add up to it, in 2^32nds of a step of a sample. An output
    // has no use for them. A test can tell by them what is wrong.
    std::span<const int64_t> streams, sounds, reverb;
    // The last part is not the game's. See add_sound.
    std::span<const int64_t> added;
};

// Hear each blank as it passes. Null ends it. Return who listened before. No
// sound device is opened here, and the game cannot tell whether anybody
// listens.
using Listener = std::function<void(const BlankSound &)>;
Listener listen(Listener listener);

// A sound that the port adds to the game's own. It is a part by itself. No
// buffer, voice or room of the game has it, and the game cannot tell that it is
// there. Each blank calls it with a silent mix, whether or not anybody listens.
// It adds what it plays there and goes on by as many frames. Null ends it.
using AddedSound = void (*)(sound::Mix &mix);
void add_sound(AddedSound sound);

// A blank has passed. Render its frames for a listener and let every buffer
// that plays go on by them.
void pass_sound_blank();
} // namespace ngb
