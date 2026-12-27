#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Voices that play 16-bit stereo rings into a stereo mix. They interpolate and
// add up in fixed-point integers. Nothing here knows the game. Its calls set
// each value, and the caller says how far time goes on.
namespace ngb::sound
{
inline constexpr unsigned mix_rate = 48000;

// One blank lasts 1001/60000 of a second, or 800.8 frames of the mix. Return
// the whole frames that the blank after this many earlier ones yields.
constexpr unsigned blank_frames(uint64_t blanks)
{
    return unsigned((blanks + 1) * 8008 / 10 - blanks * 8008 / 10);
}

// The chip takes an attenuation in 64ths of a decibel, in 12 bits. All of them
// set is silence.
inline constexpr unsigned silent = 0xfff;
// Convert a volume in hundredths of a decibel as the SDK does. A volume above 0
// becomes silence there, because the attenuation wraps.
unsigned attenuation(int volume);
// An attenuation as a factor in 65536ths.
int32_t gain(unsigned attenuation);

// The chip takes a rate as a pitch, in 4096ths of an octave from mix_rate.
int pitch(unsigned rate);
// The frames of a sound for each frame of the mix, in 2^32nds.
uint64_t pitch_step(int pitch);

// A sample on the line from one to the next, in 65536ths. The place between
// them is the lower half of at.
constexpr int64_t between(int from, int to, uint64_t at)
{
    return int64_t(from) * 65536 +
           int64_t(to - from) * int64_t(at >> 16 & 0xffff);
}

// What a voice's two channels add to each side of the mix, in 65536ths.
struct Gains {
    int32_t left[2]{};
    int32_t right[2]{};
};

// The sums of one blank, before they are rounded and held to 16 bits.
class Mix
{
  public:
    // Start again with this many silent frames.
    void clear(size_t frames);
    // Add all of another mix, which has as many frames.
    void add(const Mix &other);
    size_t frames() const
    {
        return sums.size() / 2;
    }
    // Add to a frame, in 2^32nds of a step of a 16-bit sample.
    void add(size_t frame, int64_t left, int64_t right)
    {
        sums[frame * 2] += left;
        sums[frame * 2 + 1] += right;
    }
    // Add to what a frame gives the reverb, in the same steps.
    void add_room(size_t frame, int64_t value)
    {
        room[frame] += value;
    }
    // Two sums a frame, left first, and what the reverb gets of each frame.
    std::span<const int64_t> sides() const
    {
        return sums;
    }
    std::span<const int64_t> room_sums() const
    {
        return room;
    }
    // Two samples a frame, left first.
    std::span<const int16_t> samples();

  private:
    std::vector<int64_t> sums, room;
    std::vector<int16_t> rounded;
};

class Ring
{
  public:
    // At least one frame.
    explicit Ring(size_t frames);
    // Two samples a frame, left first. The owner may write them at any time.
    std::span<int16_t> data()
    {
        return samples;
    }
    size_t frames() const
    {
        return samples.size() / 2;
    }
    void set_pitch(int pitch);
    // Go to the start of this frame.
    void seek(size_t frame);
    // The frame that plays now.
    size_t position() const
    {
        return size_t(place >> 32);
    }
    // Add what plays from here on to the whole mix. This moves nothing.
    void render(const Gains &gains, Mix &mix) const;
    // Go on by this many frames of the mix, round the ring.
    void advance(size_t mix_frames);

  private:
    std::vector<int16_t> samples;
    // Frames of the ring in 2^32nds, so that they add up without an error.
    uint64_t place{};
    uint64_t step{uint64_t(1) << 32};
};
} // namespace ngb::sound
