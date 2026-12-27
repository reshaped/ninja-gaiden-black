// Adapted from Flash Step, preset 1D Snap in flash-step/render.py, which came
// under 0BSD.
#include "cues.h"
#include "numbers.h"
#include "sound/ring.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <numbers>

namespace ngb::flash
{
namespace
{
constexpr double radians = 2 * std::numbers::pi / sound::mix_rate;
constexpr unsigned ms = sound::mix_rate / 1000;
constexpr unsigned intake = 19;

struct Key {
    double time, value;
};
using Curve = std::initializer_list<Key>;

double at(Curve curve, double t)
{
    auto a = curve.begin();
    if (t <= a->time) {
        return a->value;
    }
    for (auto b = a + 1; b != curve.end(); ++b) {
        if (t <= b->time) {
            return a->value +
                   (b->value - a->value) * (t - a->time) / (b->time - a->time);
        }
        a = b;
    }
    return a->value;
}

// Second-order Butterworth for both the moving noise bands and the final EQ.
struct Filter {
    explicit Filter(double cutoff, bool high = false)
    {
        double k = std::tan(cutoff * radians / 2);
        double norm = 1 / (1 + std::numbers::sqrt2 * k + k * k);
        b0 = (high ? 1 : k * k) * norm;
        b1 = (high ? -2 : 2) * b0;
        a1 = 2 * (k * k - 1) * norm;
        a2 = 1 - 2 * std::numbers::sqrt2 * k * norm;
    }

    double operator()(double x)
    {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b0 * x - a2 * y;
        return y;
    }
    double b0, b1, a1, a2, z1{}, z2{};
};

using Samples = std::vector<double>;
using Clip = std::vector<int16_t>;

// Centred short-time power estimate. This happens once, before playback.
Samples levels(const Samples &wave)
{
    constexpr size_t half = 4 * ms;
    Samples power(wave.size() + 1);
    for (size_t i = 0; i < wave.size(); ++i) {
        power[i + 1] = power[i] + wave[i] * wave[i];
    }
    Samples result(wave.size());
    for (size_t i = 0; i < wave.size(); ++i) {
        double sum = power[std::min(wave.size(), i + half)] -
                     power[std::max(i, half) - half];
        result[i] = std::sqrt(sum / (2 * half));
    }
    return result;
}

struct Voice {
    Voice(unsigned duration, uint32_t seed, double lead = 0)
        : dry(duration * ms), seed(seed), lead(lead)
    {
    }

    Samples dry;
    uint32_t seed;
    double lead;
    // Stretch the envelope clock beyond a pivot without shifting pitch.
    double pivot{}, stretch{1};

    double time(size_t i) const
    {
        double t = double(i) / ms - lead;
        return t <= pivot ? t : pivot + (t - pivot) / stretch;
    }

    size_t frames(Curve envelope) const
    {
        double end = std::prev(envelope.end())->time;
        if (end > pivot) {
            end = pivot + (end - pivot) * stretch;
        }
        return std::min(dry.size(), size_t(std::ceil((lead + end) * ms)));
    }

    double random()
    {
        seed = seed * 1664525U + 1013904223U;
        return double(seed) / 2147483648.0 - 1;
    }

    Samples noise(size_t count, double width)
    {
        Filter low(width);
        Samples wave(count);
        double power = 0;
        for (double &x : wave) {
            x = low(random());
            power += x * x;
        }
        double gain = std::sqrt(count / power);
        for (double &x : wave) {
            x *= gain;
        }
        return wave;
    }

    void air(Curve pitch, double width, Curve envelope, double gain = 1,
             double jitter = 0)
    {
        // Modulate independent low-passed noises in quadrature. Bandwidth
        // stays fixed as the centre sweeps through several octaves.
        auto n = frames(envelope);
        auto x = noise(n, width), y = noise(n, width);
        auto drift = jitter ? noise(n, 81) : Samples{};
        double phase = 0;
        for (size_t i = 0; i < n; ++i) {
            double hz = at(pitch, time(i)) + (jitter ? jitter * drift[i] : 0);
            phase += radians * hz;
            x[i] = x[i] * std::cos(phase) + y[i] * std::sin(phase);
        }
        auto power = levels(x);
        for (size_t i = 0; i < n; ++i) {
            dry[i] +=
                gain * at(envelope, time(i)) * x[i] / (.42 + .58 * power[i]);
        }
    }

    void air(double hz, double width, Curve envelope, double gain = 1)
    {
        air({{0, hz}}, width, envelope, gain);
    }

    void tone(Curve pitch, double drift, double rate, Curve envelope,
              double gain = 1)
    {
        double phase = std::numbers::pi * random();
        auto bend = noise(frames(envelope), rate);
        for (size_t i = 0; i < bend.size(); ++i) {
            double t = time(i);
            phase += radians * (at(pitch, t) + drift * bend[i]);
            dry[i] +=
                std::numbers::sqrt2 * gain * std::sin(phase) * at(envelope, t);
        }
    }

    Clip finish(Curve db, double wet, double decay, double color)
    {
        auto power = levels(dry);
        Filter high(142, true), low(12100), room(color);
        Samples reflections(dry.size());
        for (size_t i = 0; i < dry.size(); ++i) {
            double t = time(i);
            double target = std::pow(10, at(db, t) / 20);
            double gain = target / (.32 * target + .68 * power[i] + .0005);
            dry[i] = low(.835 * std::tanh(high(dry[i] * gain) / .835));
            reflections[i] = room(dry[i]);
        }

        // Keep the cue mono for camera-relative positioning. Diffuse the
        // early reflections with a sparse, low-passed tail.
        Samples mix = dry;
        auto echo = [&](const Samples &source, size_t lag, double gain) {
            for (size_t i = lag; i < mix.size(); ++i) {
                mix[i] += wet * gain * source[i - lag];
            }
        };
        for (auto [lag, gain] :
             Curve{{13, .17}, {24, -.23}, {36, .20}, {61, -.15}, {89, .12}}) {
            echo(dry, size_t(lag * ms), gain);
        }
        for (double t = 16; t < decay; t += 4) {
            size_t lag = size_t((t + random() * 2) * ms);
            echo(reflections, lag, random() * .72 * std::exp(-6 * t / decay));
        }

        Clip clip;
        clip.reserve(mix.size());
        for (size_t i = 0; i < mix.size(); ++i) {
            double fade = std::min(
                {1.0, i / (.44 * ms), (mix.size() - 1 - i) / (65.0 * ms)});
            clip.push_back(
                int16_t(28500 * fade * std::clamp(mix[i], -1.0, 1.0)));
        }
        return clip;
    }
};

// In the score below each pair is {milliseconds, Hz or amplitude}.
// The final gain curves use dB.
// clang-format off

// stretch the whistle to fit the step without changing its pitch
Clip vanish(double flight)
{
    constexpr double snap = 56, written = 299;
    const double stretch = (flight - snap) / (written - snap);
    const auto on = [&](double t) { return snap + (t - snap) * stretch; };
    Voice v(790 + intake, 7945, intake);
    // The intake leads the snap. Its short upper edge dives into the body.
    v.air({{-19, 6620}, {-7, 5100}, {16, 3940}}, 1360,
          {{-19, 0}, {-16, .057}, {-10, .05}, {0, .017}, {18, 0}});
    v.air(3200, 850,
          {{-25, 0}, {-16, .034}, {-13, .13}, {-8, .034}, {0, .05}, {14, 0}});
    v.air(370, 236, {{-30, 0}, {-9, .041}, {1, .02}, {15, 0}});
    Curve drop{{0, 4750}, {12, 4220}, {27, 2690}, {43, 879}, {56, 545}};
    v.air(drop, 292,
          {{0, 0}, {5, .069}, {18, .104}, {29, .217}, {39, .151}, {46, .014},
           {61, 0}});
    v.air(drop, 893,
          {{0, 0}, {2, .13}, {11, .1}, {28, .125}, {42, .044}, {54, 0}});
    v.air({{0, 6250}, {10, 5970}, {23, 4810}}, 210,
          {{0, 0}, {4, .087}, {12, .109}, {23, .035}, {28, 0}});
    v.air(2220, 1740, {{0, 0}, {1, .138}, {7, .078}, {14, .041}, {36, 0}});
    v.air(3420, 515,
          {{0, 0}, {6, .1}, {30, .075}, {43, .103}, {59, .048}, {71, .114},
           {121, 0}});
    v.air(4820, 49,
          {{2, 0}, {16, .067}, {30, .069}, {83, .018}, {121, .042}, {165, 0}});
    v.air({{0, 311}, {29, 269}, {55, 193}, {105, 221}}, 81,
          {{-10, 0}, {9, .043}, {53, .079}, {62, .044}, {108, .132}, {136, 0}});
    v.air(690, 361,
          {{0, 0}, {4, .043}, {56, .036}, {66, .097}, {83, .019}, {127, .035},
           {142, .01}, {258, 0}});
    v.air(1220, 600, {{42, 0}, {65, .081}, {75, .06}, {86, .011}, {104, 0}});

    // Three widths share the same irregular ascent. The narrowest streak
    // outlasts the noisy attack, then dissolves into high air.
    v.pivot = snap;
    v.stretch = stretch;
    Curve rise{{56, 822}, {68, 1742}, {74, 2244}, {82, 1938}, {94, 2824},
               {112, 3818}, {133, 4704}, {142, 5363}, {150, 6111}, {161, 5461},
               {176, 6042}, {185, 6180}, {195, 7016}, {215, 6927}, {233, 7193},
               {288, 8285}, {406, 9594}};
    v.air(rise, 206,
          {{56, 0}, {69, .077}, {82, .112}, {91, .301}, {114, .213},
           {130, .131}, {149, .143}, {163, .093}, {181, .128}, {201, .094},
           {233, .056}, {273, .012}, {349, 0}}, 1.06, 105);
    v.air(rise, 714,
          {{57, 0}, {73, .164}, {97, .073}, {146, .123}, {172, .077},
           {210, .053}, {246, .025}, {316, 0}});
    v.air(rise, 67,
          {{100, 0}, {130, .045}, {160, .008}, {197, .062}, {240, .042},
           {307, .02}, {419, 0}});
    v.air(2070, 965,
          {{56, 0}, {62, .095}, {71, .147}, {85, .065}, {96, .027}, {203, .043},
           {246, 0}});
    v.air(3440, 1040,
          {{78, 0}, {139, .088}, {178, .081}, {215, .118}, {256, .12},
           {327, .077}, {432, 0}});
    v.air(5330, 1800,
          {{70, 0}, {90, .036}, {174, .064}, {210, .058}, {278, .036},
           {427, 0}});
    v.air(6820, 1150,
          {{62, 0}, {147, .042}, {186, .035}, {259, .016}, {294, 0}});

    // The falling partial emerges through the air just before the return.
    Curve fall{{165, 3950}, {195, 3110}, {213, 2340}, {227, 1840}, {235, 1720},
               {243, 1584}, {254, 1568}, {274, 1518}, {298, 1466}, {315, 1435},
               {339, 1448}, {363, 1425}};
    v.air(fall, 207,
          {{153, 0}, {194, .044}, {211, .105}, {225, .175}, {235, .126},
           {248, .041}, {272, .009}, {329, 0}});
    v.tone(fall, 8, 91,
           {{206, 0}, {217, .028}, {228, .111}, {235, .179}, {246, .244},
            {279, .303}, {296, .355}, {304, .25}, {313, .134}, {330, .09},
            {347, .034}, {361, 0}}, .81);
    v.air(938, 212,
          {{191, 0}, {230, .028}, {250, .064}, {301, .057}, {322, .063},
           {357, 0}});
    v.air(1441, 535,
          {{117, 0}, {146, .019}, {210, .026}, {289, .069}, {334, .059},
           {398, 0}});
    v.air(2750, 407,
          {{161, 0}, {214, .054}, {285, .027}, {342, .042}, {386, 0}});
    v.air(4830, 46,
          {{245, 0}, {282, .008}, {292, .045}, {318, .024}, {363, .024},
           {422, 0}});
    v.stretch = 1;
    return v.finish({{-19, -21}, {-13, -15.7}, {-7, -21}, {0, -24}, {1, -12},
                     {8, -11.6}, {29, -10.7}, {41, -12.4}, {47, -16.2},
                     {on(58), -19.7}, {on(63), -12.5}, {on(72), -11.6},
                     {on(91), -10.4}, {on(133), -12.4}, {on(174), -14.1},
                     {on(216), -13.5}, {on(232), -11.5}, {on(250), -11},
                     {flight - 5, -8.45}, {flight + 6, -12.7},
                     {flight + 22, -17.9}, {flight + 42, -22},
                     {flight + 91, -28},
                     {flight + 133, -56}}, .093 * .69, 409, 3620);
}

// clang-format on
} // namespace

std::vector<int16_t> make_cue(int hidden_steps)
{
    // A step lasts as long as a blank, which is 1001/60 milliseconds.
    const double flight = hidden_steps * 1001.0 / 60 - intake;
    assert(flight > 0);
    return vanish(flight);
}

double cue_gain(int steps_since_last)
{
    const double recovery =
        std::clamp(double(steps_since_last - leaves_again_at) /
                       (cue_recovery - leaves_again_at),
                   0.0, 1.0);
    return std::pow(10.0, (cue_decibels - repeat_cut * (1 - recovery)) / 20);
}
} // namespace ngb::flash
