#include "clip.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace ngb::sound
{
namespace
{
constexpr int last_step = 88;
constexpr int steps[last_step + 1] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,
    19,    21,    23,    25,    28,    31,    34,    37,    41,    45,
    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,
    337,   371,   408,   449,   494,   544,   598,   658,   724,   796,
    876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,
    5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int changes[] = {-1, -1, -1, -1, 2, 4, 6, 8};

int octet(const std::byte *bytes, size_t at)
{
    return std::to_integer<int>(bytes[at]);
}

// The sample in the header of one channel's part of a block.
int first_sample(const std::byte *block, size_t channel)
{
    return int16_t(octet(block, channel * 4) | octet(block, channel * 4 + 1)
                                                   << 8);
}
} // namespace

// This decoder comes from the port's earlier version.
void decode_block(const std::byte *block, size_t channels, int16_t *samples)
{
    for (size_t c = 0; c < channels; ++c) {
        int value = first_sample(block, c);
        int index = std::min(octet(block, c * 4 + 2), last_step);
        samples[c] = int16_t(value);
        // The last 4 bits of a block play no part.
        for (size_t i = 0; i + 1 < block_frames; ++i) {
            // Each channel has 8 samples in turn, in 4 bytes.
            const size_t group = (i / 8 + 1) * channels + c;
            const int pair = octet(block, group * 4 + i % 8 / 2);
            const int code = i % 2 ? pair >> 4 : pair & 15;
            const int step = steps[index];
            int change = step / 8;
            change += code & 1 ? step / 4 : 0;
            change += code & 2 ? step / 2 : 0;
            change += code & 4 ? step : 0;
            value = std::clamp(value + (code & 8 ? -change : change), -32768,
                               32767);
            index = std::clamp(index + changes[code & 7], 0, last_step);
            samples[(i + 1) * channels + c] = int16_t(value);
        }
    }
}

bool valid_blocks(std::span<const std::byte> blocks, size_t channels)
{
    const size_t bytes = channels * channel_bytes;
    if (!channels || channels > 2 || blocks.size() % bytes) {
        return false;
    }
    for (size_t at = 0; at < blocks.size(); at += bytes) {
        for (size_t c = 0; c < channels; ++c) {
            if (octet(&blocks[at], c * 4 + 2) > last_step) {
                return false;
            }
        }
    }
    return true;
}

Clip::Clip(size_t channels) : channels(channels)
{
    if (!channels || channels > 2) {
        throw std::runtime_error("a sound of " + std::to_string(channels) +
                                 " channels");
    }
}

void Clip::set_blocks(std::span<const std::byte> next)
{
    if (next.size() % (channels * channel_bytes)) {
        throw std::runtime_error("part of a block of Xbox ADPCM");
    }
    blocks = next;
    decoded = SIZE_MAX;
    seek(0);
    loop_first = 0;
    loop_count = frames();
}

void Clip::set_loop(size_t first, size_t count)
{
    if (!count || first >= frames() || count > frames() - first) {
        throw std::runtime_error("sound loop past the end of its data");
    }
    loop_first = first;
    loop_count = count;
}

void Clip::set_pitch(int pitch)
{
    step = pitch_step(pitch);
}

void Clip::set_filter(double next_frequency, double next_damping)
{
    if (channels != 1 || !(next_frequency > 0 && next_frequency <= 1) ||
        !(next_damping > 0 && next_damping <= 1)) {
        throw std::runtime_error("invalid filter of a sound");
    }
    frequency = next_frequency;
    damping = next_damping;
}

// One step of the filter. In the port's earlier version it came a frame later.
// With both values at 1 the arithmetic gives the same number back, with no
// rounding.
int64_t Clip::filtered(int64_t value)
{
    band += frequency * (double(value) - low - damping * band);
    low += frequency * band;
    return std::llround(low);
}

void Clip::seek(size_t frame)
{
    if (frame > frames()) {
        throw std::runtime_error("sound position past the end of its data");
    }
    place = uint64_t(frame) << 32;
    low = band = 0;
}

int Clip::sample(size_t frame, size_t channel)
{
    const size_t block = frame / block_frames;
    const auto *data = &blocks[block * channels * channel_bytes];
    // The first frame of a block needs no decoding. This keeps the block before
    // it decoded while a sample lies between the two.
    if (frame % block_frames == 0) {
        return first_sample(data, channel);
    }
    if (block != decoded) {
        decode_block(data, channels, samples);
        decoded = block;
    }
    return samples[frame % block_frames * channels + channel];
}

uint64_t Clip::wrapped(uint64_t at, bool looping) const
{
    const uint64_t first = uint64_t(loop_first) << 32;
    const uint64_t count = uint64_t(loop_count) << 32;
    if (looping && count) {
        return at >= first + count ? first + (at - first) % count : at;
    }
    return std::min(at, uint64_t(frames()) << 32);
}

void Clip::render(const Sends &sends, bool looping, Mix &mix)
{
    const auto &gains = sends.sides;
    const size_t end = looping ? loop_first + loop_count : frames();
    uint64_t at = place;
    for (size_t i = 0; i < mix.frames(); ++i) {
        const size_t frame = size_t(at >> 32);
        if (frame >= frames()) {
            break;
        }
        int64_t channel[2]{};
        for (size_t c = 0; c < channels; ++c) {
            const int from = sample(frame, c);
            // The last sample leads back to the loop, or to silence.
            const int to = frame + 1 < end ? sample(frame + 1, c)
                           : looping       ? sample(loop_first, c)
                                           : 0;
            channel[c] = between(from, to, at);
        }
        if (channels == 1) {
            channel[0] = filtered(channel[0]);
        }
        mix.add(i, channel[0] * gains.left[0] + channel[1] * gains.left[1],
                channel[0] * gains.right[0] + channel[1] * gains.right[1]);
        mix.add_room(i, channel[0] * sends.room);
        at = wrapped(at + step, looping);
    }
}

void Clip::advance(size_t mix_frames, bool looping)
{
    place = wrapped(place + step * mix_frames, looping);
}
} // namespace ngb::sound
