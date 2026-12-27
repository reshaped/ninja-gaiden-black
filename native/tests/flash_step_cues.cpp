// The two sounds of Flash Step as numbers. Nobody listens here.
#include "flash_step/cues.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <span>

namespace
{
using Samples = std::span<const int16_t>;
constexpr size_t ms = 48;

// Each 10 milliseconds: the level, and the sample in the middle.
struct Pin {
    int level, middle;
};
constexpr size_t pinned = 10 * ms;
constexpr Pin vanish_pins[] = {
    {3233, 3619},  {1982, 1290},  {6214, -3137}, {6467, 5843},  {7138, -4337},
    {6474, -3897}, {4335, 2577},  {3503, -823},  {6810, -6443}, {7654, 812},
    {6983, 5844},  {6215, -4269}, {5821, 6473},  {5464, 1824},  {5275, -3618},
    {5187, -4649}, {7202, 7817},  {7253, -4498}, {7912, 7978},  {8630, 1131},
    {6134, 578},   {4821, -2858}, {3132, -2727}, {2270, -1939}, {1682, 774},
    {1174, -779},  {539, -273},   {223, 24},     {157, -62},    {221, -364},
    {113, -73},    {135, 18},     {70, -105},    {79, 54},      {91, 60},
    {48, 83},      {37, -73},     {36, 38},      {41, 0},       {38, -24},
    {40, -31},     {24, 13},      {21, -21},     {17, -16},     {13, 2},
    {14, -5},      {10, -6},      {10, 7},       {9, -3},       {8, 2},
    {6, 6},        {7, 6},        {3, 0},        {2, 2},        {2, -1},
    {2, 0},        {2, 1},        {1, 0},        {1, 1},        {1, 0},
    {1, 0},        {0, 0},        {0, 0},        {0, 0},        {0, 0},
    {0, 0},        {0, 0},        {0, 0},        {0, 0},        {0, 0},
    {0, 0},        {0, 0},        {0, 0},        {0, 0},        {0, 0},
    {0, 0},        {0, 0},        {0, 0},        {0, 0},        {0, 0},
};
Pin pin(Samples part)
{
    double power = 0;
    for (const double sample : part) {
        power += sample * sample;
    }
    return {int(std::lround(std::sqrt(power / double(part.size())))),
            part[part.size() / 2]};
}

// If no sample is off by more than 1, neither is a pin. The library's sines and
// powers may differ in their last bits on another macOS, and more than that is
// another sound.
void check_pins(const char *name, Samples samples, std::span<const Pin> pins)
{
    size_t wrong = samples.size() / pinned != pins.size();
    for (size_t i = 0; !wrong && i < pins.size(); ++i) {
        const auto [level, middle] = pin(samples.subspan(i * pinned, pinned));
        wrong += std::abs(level - pins[i].level) > 1 ||
                 std::abs(middle - pins[i].middle) > 1;
    }
    if (wrong) {
        // To keep a change that was meant, put this in the place of the list.
        std::printf("The %s is another sound:\n", name);
        for (size_t i = 0; i + pinned <= samples.size(); i += pinned) {
            const auto [level, middle] = pin(samples.subspan(i, pinned));
            std::printf("{%d, %d},\n", level, middle);
        }
        std::exit(1);
    }
}

int peak(Samples samples)
{
    int most = 0;
    for (const int sample : samples) {
        most = (std::max)(most, std::abs(sample));
    }
    return most;
}

// Neither end may click, nothing may be cut off, and no level may be left in
// the middle.
void check_shape(Samples samples)
{
    assert(!samples.front() && !samples.back());
    assert(std::abs(samples[1]) < 8 && std::abs(samples[2]) < 16);
    assert(peak(samples.last(65 * ms)) <= 2);
    assert(peak(samples) > 12000 && peak(samples) < 24000);
    double sum = 0;
    for (const int sample : samples) {
        sum += sample;
    }
    assert(std::fabs(sum / double(samples.size())) < 4);
}

// How much of one tone there is in 10 milliseconds.
double tone(Samples samples, double from, double hz)
{
    const auto part = samples.subspan(size_t(from * ms), 10 * ms);
    double x = 0, y = 0;
    for (size_t i = 0; i < part.size(); ++i) {
        const double phase = 2 * std::numbers::pi * hz * double(i) / 48000;
        x += part[i] * std::cos(phase);
        y += part[i] * std::sin(phase);
    }
    return 2 * std::hypot(x, y) / double(part.size());
}

// The whistle is loudest just before he is seen, however long he is away.
void check_whistle(int steps)
{
    const auto cue = ngb::flash::make_cue(steps);
    const double seen = steps * 1001.0 / 60;
    assert(tone(cue, seen - 15, 1500) > 7000);
    assert(tone(cue, seen - 80, 1500) < 3000);
    assert(tone(cue, seen + 40, 1500) < 3000);
}
} // namespace

int main()
{
    // The lengths that a build can compare, and a long one.
    for (const int steps : {10, 12, 14, 18}) {
        const auto cue = ngb::flash::make_cue(steps);
        check_shape(cue);
        check_whistle(steps);
    }
    check_whistle(24);
    // The lists are for 12 steps away, whatever shown_at is now.
    const auto cue = ngb::flash::make_cue(12);
    check_pins("vanish", cue, vanish_pins);
    std::printf("Snap and whistle unchanged over %zu ms\n", cue.size() / ms);
}
