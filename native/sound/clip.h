#pragma once
#include "ring.h"
#include <cstddef>
#include <cstdint>
#include <span>

// A sound of a bank, played from Xbox ADPCM in memory. Like a ring, it only
// does what its values say. A block holds one sample in its header and 63 more
// in 4 bits each, for one channel or for two.
namespace ngb::sound
{
inline constexpr size_t block_frames = 64;
inline constexpr size_t channel_bytes = 36; // of each channel in a block

// Decode one block of one or two channels to block_frames frames, with a sample
// for each channel. A step index past the last one counts as the last.
void decode_block(const std::byte *block, size_t channels, int16_t *samples);
// Are these whole blocks of one or two channels, and has each a step index that
// exists?
bool valid_blocks(std::span<const std::byte> blocks, size_t channels);

// What a sound sends to the mix, in 65536ths.
struct Sends {
    Gains sides;
    int32_t room{}; // of its first channel, to the reverb
};

class Clip
{
  public:
    // One or two channels.
    explicit Clip(size_t channels);
    // The blocks stay the caller's. This goes to the first frame, and the loop
    // becomes the whole sound.
    void set_blocks(std::span<const std::byte> blocks);
    size_t frames() const
    {
        return blocks.size() / (channels * channel_bytes) * block_frames;
    }
    // The frames that repeat while the sound loops.
    void set_loop(size_t first, size_t count);
    void set_pitch(int pitch);
    // The low-pass filter of a sound with one channel. A frequency of 1 and a
    // damping of 1 change nothing, and that is how a sound starts.
    void set_filter(double frequency, double damping);
    // Go to the start of this frame, with nothing left in the filter.
    void seek(size_t frame);
    size_t position() const
    {
        return size_t(place >> 32);
    }
    // Add what plays from here on to the whole mix. A sound that does not loop
    // is silent past its end. This moves nothing but the filter.
    void render(const Sends &sends, bool looping, Mix &mix);
    // Go on by this many frames of the mix.
    void advance(size_t mix_frames, bool looping);

  private:
    int sample(size_t frame, size_t channel);
    int64_t filtered(int64_t value);
    uint64_t wrapped(uint64_t at, bool looping) const;
    std::span<const std::byte> blocks;
    size_t channels;
    size_t loop_first{}, loop_count{};
    // Frames of the sound in 2^32nds.
    uint64_t place{};
    uint64_t step{uint64_t(1) << 32};
    double frequency{1}, damping{1};
    double low{}, band{};
    // The block that was decoded last.
    size_t decoded{SIZE_MAX};
    int16_t samples[2 * block_frames]{};
};
} // namespace ngb::sound
