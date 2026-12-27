#pragma once
#include "ring.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What a room makes of the sounds in it. The Xbox runs a program for this on
// its signal processor, and the disc only has that encrypted. This is another
// one that follows the same settings. It keeps their levels, delays and decay,
// and its tail has another texture.
namespace ngb::sound
{
// The settings of a listener in I3DL2. Levels are in hundredths of a decibel,
// times in seconds, and diffusion and density in percent.
struct Room {
    int room, room_hf;
    float decay, decay_hf;
    int reflections;
    float reflections_delay;
    int reverb;
    float reverb_delay, diffusion, density, hf_reference;
    bool operator==(const Room &) const = default;
};

class Reverb
{
  public:
    // Another room than the last one starts out silent.
    void set(const Room &next);
    // Go on by one blank. Take what the sounds send, one value a frame, and add
    // what comes back to both sides of the mix.
    void render(std::span<const int64_t> input, Mix &mix);

  private:
    struct Line {
        std::vector<double> samples;
        double bass{}, treble{}, low{};
    };
    Room room{};
    // Factors for the first reflections and for the reverb after them, and how
    // many frames each comes after the sound.
    double early{}, late{};
    size_t early_delay{}, late_delay{};
    double diffusion{}, cutoff{}, treble{}, low{};
    std::vector<double> before;
    std::array<Line, 4> lines;
    size_t frame{};
};
} // namespace ngb::sound
