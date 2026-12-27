#include "sound_reference.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
constexpr size_t block_bytes = 18;
constexpr size_t block_samples = 32;

unsigned word(std::span<const uint8_t> bytes, size_t at)
{
    if (at + 2 > bytes.size()) {
        throw std::runtime_error("truncated ADX track");
    }
    return unsigned(bytes[at] << 8 | bytes[at + 1]);
}

uint32_t dword(std::span<const uint8_t> bytes, size_t at)
{
    return uint32_t(word(bytes, at)) << 16 | word(bytes, at + 2);
}
} // namespace

size_t AdxTrack::frame_after(size_t played) const
{
    if (loop_end && played >= loop_end) {
        return loop_first + (played - loop_first) % (loop_end - loop_first);
    }
    return std::min(played, frames());
}

// This decoder comes from the port's earlier version and reads a whole file at
// once.
AdxTrack decode_adx(std::span<const uint8_t> file)
{
    if (word(file, 0) != 0x8000 || word(file, 18) >> 8 < 3 ||
        word(file, 18) >> 8 > 4 || file[4] != 3 || file[5] != block_bytes ||
        file[6] != 4) {
        throw std::runtime_error("unknown kind of ADX track");
    }
    const size_t header = word(file, 2) + 4;
    const size_t extra = file[18] == 4 ? 32 : 20;
    AdxTrack track;
    track.channels = file[7];
    track.rate = dword(file, 8);
    const size_t total = dword(file, 12);
    const unsigned cutoff = word(file, 16);
    if (!track.channels || track.channels > 2 || !track.rate || !total) {
        throw std::runtime_error("invalid ADX track");
    }
    if (header >= extra + 28 && word(file, extra + 2) == 1) {
        track.loop_first = dword(file, extra + 8);
        track.loop_end = dword(file, extra + 16);
        if (track.loop_first >= track.loop_end || track.loop_end > total) {
            throw std::runtime_error("invalid ADX loop");
        }
    }

    const float a =
        float(std::sqrt(2.0)) -
        float(std::cos(double(cutoff * 6.2831855F / float(track.rate))));
    const float b = float(std::sqrt(2.0)) - 1;
    const float c = (a - float(std::sqrt(double((a + b) * (a - b))))) / b;
    const int k0 = int(c * 8192), k1 = int(c * c * -4096);

    const size_t blocks = (total + block_samples - 1) / block_samples;
    track.samples.resize(blocks * block_samples * track.channels);
    for (unsigned channel = 0; channel < track.channels; ++channel) {
        int recent = 0, prior = 0;
        if (file[18] == 4) {
            recent = int16_t(word(file, 24 + 4 * channel));
            prior = int16_t(word(file, 26 + 4 * channel));
        }
        for (size_t block = 0; block < blocks; ++block) {
            const size_t at =
                header + (block * track.channels + channel) * block_bytes;
            if (at + block_bytes > file.size() || file[at] & 0x80) {
                throw std::runtime_error("truncated ADX track");
            }
            const int scale = int(word(file, at) & 0x1fff) + 1;
            for (size_t i = 0; i < block_samples; ++i) {
                const unsigned packed = file[at + 2 + i / 2];
                int delta = int(i % 2 ? packed & 15 : packed >> 4);
                delta -= delta >= 8 ? 16 : 0;
                const int next = std::clamp(((k0 * recent + k1 * prior) >> 12) +
                                                delta * scale,
                                            -32768, 32767);
                prior = std::exchange(recent, next);
                track.samples[(block * block_samples + i) * track.channels +
                              channel] = int16_t(next);
            }
        }
    }
    const auto end = track.samples.begin() + ptrdiff_t(total * track.channels);
    track.rest.assign(end, track.samples.end());
    track.samples.erase(end, track.samples.end());
    return track;
}

ExpectedStream::ExpectedStream(AdxTrack played) : track(std::move(played))
{
    // The chip takes the rate as the nearest 4096th of an octave.
    const double pitch =
        std::nearbyint(4096 * std::log2(double(float(track.rate) / 48000.0F)));
    step = uint64_t(std::llround(std::exp2(pitch / 4096 + 32)));
}

int AdxTrack::side(size_t frame, unsigned side) const
{
    const size_t at = frame * channels + (channels == 2 ? side : 0);
    int sample = 0;
    if (at < samples.size()) {
        sample = samples[at];
    } else if (at - samples.size() < rest.size()) {
        sample = rest[at - samples.size()];
    }
    // One channel goes to both sides, 3 dB down and cut to a whole number.
    return channels == 2 ? sample : int(float(sample) * 0.70710677F);
}

int ExpectedStream::sample(size_t played, unsigned side) const
{
    const size_t frame = track.frame_after(played);
    return frame == track.frames() ? 0 : track.side(frame, side);
}

// Tenths of a decibel become 64ths, cut to a whole number.
static int64_t factor(int volume, int times)
{
    const int units = -volume * 64 / 10;
    return units >= 0xfff
               ? 0
               : times * std::llround(65536 * std::pow(10, units / -1280.0));
}

static int64_t between(int64_t from, int64_t to, uint64_t at)
{
    const int64_t part = int64_t(at >> 16 & 0xffff);
    return from * (65536 - part) + to * part;
}

void ExpectedStream::add(int volume, int times, std::span<int64_t> sums) const
{
    const int64_t loud = factor(volume, times);
    uint64_t at = place;
    for (size_t i = 0; i < sums.size(); at += step) {
        for (unsigned side = 0; side < 2; ++side, ++i) {
            sums[i] += between(sample(size_t(at >> 32), side),
                               sample(size_t(at >> 32) + 1, side), at) *
                       loud;
        }
    }
}

void ExpectedStream::add_frame(int volume, int times, size_t mix_frame,
                               const Instead &instead,
                               std::span<int64_t, 2> sums) const
{
    const uint64_t at = place + step * mix_frame;
    for (unsigned side = 0; side < 2; ++side) {
        const auto one = [&](size_t played) {
            const size_t frame = track.frame_after(played);
            return frame == track.frames() ? 0
                                           : track.side(instead(frame), side);
        };
        sums[side] +=
            between(one(size_t(at >> 32)), one(size_t(at >> 32) + 1), at) *
            factor(volume, times);
    }
}

NearEnd ExpectedStream::near_end(int volume, int times, size_t mix_frame,
                                 std::span<const int64_t, 2> sums,
                                 std::span<const int16_t, 2> mix) const
{
    const size_t frames = track.frames();
    if (track.loop_end || frame_at(mix_frame) >= frames) {
        return NearEnd::nothing;
    }
    // Is this what the mix has with other frames of the track in the place of
    // some?
    const auto fits = [&](const Instead &instead) {
        int64_t own[2]{}, other[2]{};
        add_frame(volume, times, mix_frame, std::identity(), own);
        add_frame(volume, times, mix_frame, instead, other);
        const int64_t changed[]{sums[0] - own[0] + other[0],
                                sums[1] - own[1] + other[1]};
        return std::ranges::equal(rounded(changed), mix);
    };
    // The library leaves out a last write of fewer than 16 samples, and in some
    // tracks the 16 before it as well.
    const size_t whole = frames - frames % 16;
    const auto silent_from = [&](size_t first) {
        return fits(
            [&](size_t one) { return one < first ? one : 2 * frames + 64; });
    };
    // Its own ring has 8192 samples, and the last block can go over 16 in it
    // that nothing has taken out.
    const auto lapped = [&](size_t one) {
        return one + 8176 >= whole && one + 8160 < whole ? one + 8192 : one;
    };
    if (silent_from(whole) || silent_from(whole - 16)) {
        return NearEnd::dropped;
    }
    return fits(lapped) ? NearEnd::overwritten : NearEnd::nothing;
}

void ExpectedStream::go_on(size_t mix_frames)
{
    place += step * mix_frames;
}

std::vector<int16_t> rounded(std::span<const int64_t> sums)
{
    std::vector<int16_t> samples;
    samples.reserve(sums.size());
    for (auto sum : sums) {
        samples.push_back(int16_t(std::clamp<int64_t>(
            (sum + (int64_t(1) << 31)) >> 32, INT16_MIN, INT16_MAX)));
    }
    return samples;
}
