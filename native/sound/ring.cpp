#include "ring.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ngb::sound
{
unsigned attenuation(int volume)
{
    if (volume > 0) {
        return silent;
    }
    return unsigned(
        std::min(int64_t(-int64_t(volume)) * 64 / 100, int64_t(silent)));
}

int32_t gain(unsigned attenuation)
{
    if (attenuation >= silent) {
        return 0;
    }
    return int32_t(std::lround(65536 * std::pow(10, attenuation / -1280.0)));
}

int pitch(unsigned rate)
{
    const float ratio = float(rate) / float(mix_rate);
    // This is all that the chip's 16 bits hold.
    return int(std::clamp(std::lrint(4096 * std::log2(double(ratio))), -32767L,
                          0x1fffL));
}

uint64_t pitch_step(int pitch)
{
    return uint64_t(std::llround(std::exp2(pitch / 4096.0 + 32)));
}

void Mix::clear(size_t frames)
{
    sums.assign(frames * 2, 0);
    room.assign(frames, 0);
}

void Mix::add(const Mix &other)
{
    if (other.sums.size() != sums.size()) {
        throw std::runtime_error("two mixes of different lengths");
    }
    for (size_t i = 0; i < sums.size(); ++i) {
        sums[i] += other.sums[i];
    }
    for (size_t i = 0; i < room.size(); ++i) {
        room[i] += other.room[i];
    }
}

std::span<const int16_t> Mix::samples()
{
    rounded.resize(sums.size());
    for (size_t i = 0; i < sums.size(); ++i) {
        const int64_t half = int64_t(1) << 31;
        rounded[i] = int16_t(std::clamp(
            (sums[i] + half) >> 32, int64_t(INT16_MIN), int64_t(INT16_MAX)));
    }
    return rounded;
}

Ring::Ring(size_t frames) : samples(frames * 2)
{
    if (!frames) {
        throw std::runtime_error("a sound's ring without a frame");
    }
}

void Ring::set_pitch(int pitch)
{
    step = pitch_step(pitch);
}

void Ring::seek(size_t frame)
{
    if (frame >= frames()) {
        throw std::runtime_error("sound position past the end of its ring");
    }
    place = uint64_t(frame) << 32;
}

void Ring::render(const Gains &gains, Mix &mix) const
{
    if (!gains.left[0] && !gains.left[1] && !gains.right[0] &&
        !gains.right[1]) {
        return;
    }
    const uint64_t end = uint64_t(frames()) << 32;
    uint64_t at = place;
    for (size_t i = 0; i < mix.frames(); ++i) {
        const size_t frame = size_t(at >> 32);
        const size_t next = frame + 1 == frames() ? 0 : frame + 1;
        int64_t channel[2];
        for (size_t c = 0; c < 2; ++c) {
            channel[c] =
                between(samples[frame * 2 + c], samples[next * 2 + c], at);
        }
        mix.add(i, channel[0] * gains.left[0] + channel[1] * gains.left[1],
                channel[0] * gains.right[0] + channel[1] * gains.right[1]);
        at += step;
        while (at >= end) {
            at -= end;
        }
    }
}

void Ring::advance(size_t mix_frames)
{
    const uint64_t end = uint64_t(frames()) << 32;
    place = (place + step * mix_frames) % end;
}
} // namespace ngb::sound
