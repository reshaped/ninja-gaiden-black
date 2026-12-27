#include "output_queue.h"
#include <algorithm>
#include <utility>

namespace ngb::sound
{
namespace
{
// The frames over which the queue's length is averaged, half a second. A blank
// comes at once and goes bit by bit, so the length itself says little.
constexpr double averaged = 24000;
// The distance from the target that takes the whole correction.
constexpr double far = 512;
// Beyond this distance the delay is cut at once.
constexpr double too_far = 2048;
// Enough to fade out with, at the highest speed.
constexpr unsigned last_frames = OutputQueue::fade + 16;

// A curve through b and c that keeps the direction of their neighbours. A
// straight line would dull the high notes, by more or less as the place moves.
float between(float a, float b, float c, float d, float at)
{
    return b +
           at / 2 *
               (c - a +
                at * (2 * a - 5 * b + 4 * c - d + at * (3 * (b - c) + d - a)));
}
} // namespace

unsigned OutputQueue::queued() const
{
    // In this order the difference never falls below zero.
    const auto from = taken.load(std::memory_order_acquire);
    return unsigned(written.load(std::memory_order_acquire) - from);
}

void OutputQueue::push(std::span<const int16_t> mix)
{
    const size_t frames = mix.size() / 2;
    if (queued() + frames > capacity) {
        return;
    }
    const auto at = written.load(std::memory_order_relaxed);
    for (size_t i = 0; i < frames; ++i) {
        ring[(at + i) % capacity] = {mix[i * 2], mix[i * 2 + 1]};
    }
    written.store(at + frames, std::memory_order_release);
}

void OutputQueue::restart()
{
    forget();
    fresh = true;
    largest = 0;
}

void OutputQueue::forget()
{
    taken.store(written.load(std::memory_order_acquire),
                std::memory_order_release);
    playing.store(false, std::memory_order_release);
}

void OutputQueue::take()
{
    const auto at = taken.load(std::memory_order_relaxed);
    std::copy(row.begin() + 1, row.end(), row.begin());
    row.back() = ring[at % capacity];
    taken.store(at + 1, std::memory_order_release);
}

void OutputQueue::begin()
{
    // Start on the first sample. The interpolator has no earlier neighbour.
    for (size_t i = 1; i < row.size(); ++i) {
        take();
    }
    row[0] = row[1];
    place = 0;
    average = target();
    gain = 1;
    ending = false;
    playing.store(true, std::memory_order_release);
}

void OutputQueue::render(float *left, float *right, unsigned frames)
{
    if (std::exchange(fresh, false)) {
        forget();
    }
    largest = std::max(largest, std::min(frames, most_at_once));
    double distance = 0;
    if (!silent()) {
        average += (queued() - average) * std::min(1.0, frames / averaged);
        distance = average - target();
    }
    const double step =
        1 + most_correction * std::clamp(distance / far, -1.0, 1.0);
    for (unsigned i = 0; i < frames; ++i) {
        if (silent()) {
            // The silent prefix has already paid part of this pull. Waiting
            // for a whole new pull can overshoot by enough to trip the
            // backlog cutoff. Always leave the reserve for the next blank.
            if (queued() < target() - std::min(i, largest)) {
                left[i] = right[i] = 0;
                continue;
            }
            begin();
        }
        const auto side = [&](size_t n) {
            return between(row[0][n], row[1][n], row[2][n], row[3][n],
                           float(place)) *
                   float(gain) / (32768.0F * fade);
        };
        left[i] = side(0);
        right[i] = side(1);
        for (place += step; place >= 1; --place) {
            take();
        }
        ending |= distance > too_far || queued() < last_frames;
        gain = std::clamp(gain + (ending ? -1 : 1), 0, int(fade));
        if (!gain) {
            forget();
        }
    }
}
} // namespace ngb::sound
