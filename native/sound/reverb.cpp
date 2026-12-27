#include "reverb.h"
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace ngb::sound
{
namespace
{
double level(int hundredths)
{
    return hundredths == -10000 ? 0 : std::pow(10., hundredths / 2000.);
}

size_t frames(float seconds)
{
    return size_t(std::lround(double(seconds) * mix_rate));
}

template <class T> bool within(T value, T least, T most)
{
    return value >= least && value <= most;
}
} // namespace

// This was listener() and Reflections::set in the port's earlier version.
void Reverb::set(const Room &next)
{
    if (next == room) {
        return;
    }
    // The limits are those of DSI3DL2LISTENER.
    if (!within(next.room, -10000, 0) || !within(next.room_hf, -10000, 0) ||
        !within(next.reflections, -10000, 1000) ||
        !within(next.reverb, -10000, 2000) || !within(next.decay, 0.1F, 20.F) ||
        !within(next.decay_hf, 0.1F, 2.F) ||
        !within(next.reflections_delay, 0.F, 0.3F) ||
        !within(next.reverb_delay, 0.F, 0.1F) ||
        !within(next.diffusion, 0.F, 100.F) ||
        !within(next.density, 0.F, 100.F) ||
        !within(next.hf_reference, 20.F, 20000.F)) {
        throw std::runtime_error("invalid settings of a room");
    }
    room = next;
    early = level(room.room) * level(room.reflections);
    late = level(room.room) * level(room.reverb);
    early_delay = frames(room.reflections_delay);
    late_delay = early_delay + frames(room.reverb_delay);
    diffusion = double(room.diffusion) / 100;
    treble = level(room.room_hf);
    cutoff = 1 - std::exp(-2 * std::numbers::pi * double(room.hf_reference) /
                          mix_rate);
    low = 0;
    before.assign(late_delay + 1, 0);
    // Low sounds fall by 60 dB over decay seconds, and high ones over decay
    // times decay_hf. Each line takes its share of that for its length.
    constexpr size_t lengths[] = {1493, 1601, 1747, 1867};
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto length =
            size_t(double(lengths[i]) * (1 - double(room.density) / 200)) | 1;
        const double fall =
            -3 * double(length) / (mix_rate * double(room.decay));
        lines[i] = {std::vector<double>(length), std::pow(10., fall),
                    std::pow(10., fall / double(room.decay_hf)), 0};
    }
    frame = 0;
}

// Reflections::render of the same file. The rings start with silence, so there
// is no need to ask how old a sample is.
void Reverb::render(std::span<const int64_t> input, Mix &mix)
{
    if (!early && !late) {
        return;
    }
    for (size_t i = 0; i < input.size(); ++i, ++frame) {
        const double sample = double(input[i]);
        low += cutoff * (sample - low);
        before[frame % before.size()] = low + treble * (sample - low);
        const auto earlier = [&](size_t age) {
            return before[(frame + before.size() - age) % before.size()];
        };
        const double first = early * earlier(early_delay);
        const double rest = late * earlier(late_delay);

        double taps[4], sum = 0;
        for (size_t n = 0; n < 4; ++n) {
            taps[n] = lines[n].samples[frame % lines[n].samples.size()];
            sum += taps[n];
        }
        // At full diffusion this turns the four over into each other without a
        // loss.
        for (size_t n = 0; n < 4; ++n) {
            auto &line = lines[n];
            const double back = taps[n] - diffusion * sum / 2;
            line.low += cutoff * (back - line.low);
            line.samples[frame % line.samples.size()] =
                rest / 2 + line.low * line.bass +
                (back - line.low) * line.treble;
        }
        constexpr double half_power = 0.70710678118654752;
        const double both = (first + rest) / 2;
        mix.add(i, std::llround(both + taps[0] + taps[2] * half_power),
                std::llround(both + taps[1] + taps[3] * half_power));
    }
}
} // namespace ngb::sound
