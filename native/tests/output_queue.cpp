#include "sound/output_queue.h"
#include "sound/ring.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <span>
#include <thread>
#include <utility>
#include <vector>

// The queue between the game's mix and a sound device, with a device made of
// arithmetic. The left side is a cosine and the right side its sine, so every
// frame that comes out tells which one it is and how loud it plays.
namespace
{
using ngb::sound::OutputQueue;
constexpr double turn = 2 * std::numbers::pi;
constexpr double tone = turn * 440 / ngb::sound::mix_rate;
constexpr double loudness = .5;

struct Game {
    OutputQueue &queue;
    uint64_t blanks = 0, frames = 0;
    std::vector<int16_t> mix{};

    void blank()
    {
        mix.clear();
        for (unsigned i = ngb::sound::blank_frames(blanks++); i--; ++frames) {
            const double at = tone * double(frames % 1200);
            mix.push_back(int16_t(std::lround(cos(at) * loudness * 32768)));
            mix.push_back(int16_t(std::lround(sin(at) * loudness * 32768)));
        }
        queue.push(mix);
    }
};

class Device
{
    OutputQueue &queue;
    std::vector<float> left, right;
    double phase = 0, gain = 0;

  public:
    uint64_t played = 0;
    unsigned starts = 0, silences = 0;
    // Of the frames found queued at each pull.
    double shortest = 1e9, longest = 0, sum = 0;
    unsigned pulls = 0;

    explicit Device(OutputQueue &queue) : queue(queue)
    {
    }

    void forget()
    {
        shortest = 1e9;
        longest = sum = 0;
        pulls = 0;
    }
    double mean() const
    {
        return sum / pulls;
    }

    void pull(unsigned frames)
    {
        const double found = queue.queued();
        shortest = std::min(shortest, found);
        longest = std::max(longest, found);
        sum += found;
        ++pulls;
        left.assign(frames, NAN);
        right.assign(frames, NAN);
        queue.render(left.data(), right.data(), frames);
        for (unsigned i = 0; i < frames; ++i) {
            check(left[i] / loudness, right[i] / loudness);
        }
        played += frames;
    }

  private:
    void check(double x, double y)
    {
        const double now = std::hypot(x, y);
        // Any start, end or change of the level takes the whole fade.
        assert(std::abs(now - gain) < 1.0 / OutputQueue::fade + 1e-3);
        const double angle = std::atan2(y, x);
        if (now > .05 && gain > .05) {
            // The next frame of the tone, or almost.
            const double step = std::remainder(angle - phase, turn) / tone;
            assert(std::abs(step - 1) <
                   OutputQueue::most_correction + 2e-3 / now);
        }
        starts += now > 0 && gain == 0;
        silences += now == 0 && gain > 0;
        phase = angle;
        gain = now;
    }
};

// Let both go by one clock. A pull is one of these sizes in turn.
struct Run {
    OutputQueue queue;
    Game game{queue};
    Device device{queue};
    double rate;
    std::vector<unsigned> sizes;
    // The blanks that come at once.
    unsigned together = 1;
    // How long after their time they come, in seconds.
    double late = 0;
    double next_blank = 0, time = 0;
    unsigned pulls = 0;

    Run(double rate, std::vector<unsigned> sizes, unsigned together = 1)
        : rate(rate), sizes(std::move(sizes)), together(together)
    {
    }

    void go(double seconds, bool blanks = true, bool pulled = true)
    {
        const double end = time + seconds;
        while (time < end) {
            for (; next_blank + late <= time; next_blank += together / rate) {
                for (unsigned i = 0; blanks && i < together; ++i) {
                    game.blank();
                }
            }
            const unsigned frames = sizes[pulls++ % sizes.size()];
            if (pulled) {
                device.pull(frames);
            }
            time += frames / double(ngb::sound::mix_rate);
        }
    }
    double delay(double frames) const
    {
        return frames * 1000 / ngb::sound::mix_rate;
    }
    // The queue has come to rest near its target.
    void settled()
    {
        device.forget();
        go(20);
        assert(!queue.silent());
        assert(std::abs(device.mean() - queue.target()) < 256);
    }
};

const std::vector<unsigned> even{512}, uneven{512, 371, 512, 64, 441, 512, 1};

void check_drift()
{
    for (const double rate : {59.88, 60000 / 1001.0, 60.0, 60.06}) {
        for (const unsigned together : {1, 2}) {
            const auto &sizes = together == 1 ? even : uneven;
            Run run(rate, sizes, together);
            run.go(10);
            run.device.forget();
            run.go(170);
            const auto &device = run.device;
            std::printf("%.2f blanks a second, %u at once: %.1f ms queued, "
                        "from %.1f to %.1f\n",
                        rate, together, run.delay(device.mean()),
                        run.delay(device.shortest), run.delay(device.longest));
            assert(device.starts == 1 && !device.silences);
            assert(std::abs(device.mean() - run.queue.target()) < 256);
            assert(run.delay(device.mean()) < 50);
            // A blank that is this late is not missed.
            assert(run.delay(device.shortest - sizes[0]) > 8);
        }
    }
}

// Once a second a turn takes longer than the others, and its blanks come late.
// None is lost. A little is not heard, and more leaves a gap.
void check_late_blanks()
{
    struct Case {
        unsigned together;
        double late;
        bool gaps;
    };
    for (const auto [together, late, gaps] : {Case{1, .016, false},
                                              {1, .03, true},
                                              {2, .008, false},
                                              {2, .025, true}}) {
        Run run(60000 / 1001.0, even, together);
        run.go(10);
        for (unsigned i = 0; i < 60; ++i) {
            run.late = late;
            run.go(together / run.rate + late);
            run.late = 0;
            run.go(1);
        }
        std::printf("%u at once, %.0f ms late each second: %u gaps\n", together,
                    late * 1000, run.device.silences);
        assert(gaps == (run.device.silences > 0));
        assert(run.device.starts == 1 + run.device.silences);
    }
}

// No blanks for a while. What is left fades out, and the sound comes back with
// the same delay.
void check_stall()
{
    for (const double seconds : {.1, 3.0}) {
        Run run(60000 / 1001.0, even);
        run.go(10);
        assert(run.device.starts == 1 && !run.device.silences);
        run.go(seconds, false);
        assert(run.queue.silent() && !run.queue.queued());
        assert(run.device.starts == 1 && run.device.silences == 1);
        run.go(.1);
        assert(run.device.starts == 2 && !run.queue.silent());
        run.settled();
        assert(run.device.starts == 2 && run.device.silences == 1);
    }
}

// A device that asks for nothing for a while. A short delay goes away by the
// correction alone, and a long one at once. After the longest the queue is
// full, and blanks have been lost.
void check_late_device()
{
    for (const double seconds : {.03, .15, 5.0}) {
        Run run(60000 / 1001.0, even);
        run.go(10);
        run.go(seconds, true, false);
        run.go(10);
        const unsigned cuts = seconds > .1;
        assert(run.device.silences == cuts && run.device.starts == 1 + cuts);
        run.settled();
        assert(run.device.silences == cuts);
    }
}

// Another device takes over, and asks for nothing at first. Nothing from before
// is heard, and the delay is right from the start.
void check_restart()
{
    Run run(60000 / 1001.0, even);
    run.go(10);
    run.go(5, true, false);
    run.queue.restart();
    assert(run.queue.silent() && !run.queue.queued());
    for (unsigned i = 0; i < 20; ++i) {
        run.game.blank();
    }
    Device next(run.queue);
    for (unsigned i = 0; i < 100; ++i) {
        next.pull(800);
        run.game.blank();
    }
    assert(next.starts == 1 && !next.silences);
    assert(run.queue.queued() < run.queue.target() + 801);
    assert(run.queue.target() == OutputQueue::reserve + 800);

    // The one after that asks for less at once, and has a shorter delay again.
    run.queue.restart();
    Device(run.queue).pull(512);
    assert(run.queue.target() == OutputQueue::reserve + 512);
}

// The first sample must survive priming. The first device gets enough for
// part of a pull. The next has more than its target when it starts.
void check_start()
{
    OutputQueue queue;
    for (unsigned frames = 3500; frames <= OutputQueue::most_at_once;
         ++frames) {
        std::vector<float> left(frames), right(frames);
        for (unsigned available :
             {frames, frames + OutputQueue::reserve + 800}) {
            queue.restart();
            queue.render(left.data(), right.data(), frames);
            std::vector<int16_t> mix(2 * available);
            mix[0] = 16384;
            mix[2 * OutputQueue::fade + 1] = -16384;
            queue.push(mix);
            queue.render(left.data(), right.data(), frames);
            const unsigned first =
                available == frames ? OutputQueue::reserve : 0;
            assert(left[first] == .5F / OutputQueue::fade);
            assert(right[first + OutputQueue::fade] == -.5F);
            assert(std::ranges::count(left, 0.F) == frames - 1);
            assert(std::ranges::count(right, 0.F) == frames - 1);
        }
    }
}

// A device asks once for more than the queue can hold. What it has fades out in
// there, and the pulls after it sound again.
void check_large_pull()
{
    for (const unsigned frames :
         {OutputQueue::capacity - 1000, OutputQueue::capacity,
          3 * OutputQueue::capacity}) {
        Run run(60000 / 1001.0, even);
        run.go(10);
        run.device.pull(frames);
        assert(run.queue.silent() && run.device.silences == 1);
        run.go(1);
        assert(run.device.starts == 2 && !run.queue.silent());
        run.settled();
        assert(run.device.starts == 2 && run.device.silences == 1);
    }
    // Even the largest regular pulls must start only once. Check the first
    // half minute as well as the next, including changes in the requested size.
    for (unsigned phase = 0; phase < 32; ++phase) {
        Run run(60000 / 1001.0, {OutputQueue::most_at_once});
        run.next_blank = phase / (32 * run.rate);
        run.go(30);
        const auto &device = run.device;
        assert(device.starts == 1 && !device.silences);
        run.go(30);
        assert(device.starts == 1 && !device.silences);
    }
    Run variable(60000 / 1001.0, {4096, 3500, 64, 3800, 512}, 2);
    variable.go(30);
    assert(variable.device.starts == 1 && !variable.device.silences);
    std::puts("No gaps in the first minute at 4096 frames per pull");
}

// Two real threads, as fast as they can go, so that the queue runs dry and full
// in every way. The tone still has no click in it.
void check_threads()
{
    OutputQueue queue;
    std::atomic<bool> done{};
    std::thread simulation([&] {
        Game game{queue};
        for (unsigned i = 0; i < 5000; ++i) {
            game.blank();
            while (i % 1000 > 100 && queue.queued() > 4000) {
                std::this_thread::yield();
            }
        }
        done = true;
    });
    Device device(queue);
    for (unsigned i = 0; !done || !queue.silent(); ++i) {
        device.pull(uneven[i % uneven.size()]);
        while (i % 1000 > 100 && queue.queued() < 2100 && !done) {
            std::this_thread::yield();
        }
    }
    simulation.join();
    std::printf("Two threads: %llu frames played, %u starts, %u ends\n",
                static_cast<unsigned long long>(device.played), device.starts,
                device.silences);
    assert(device.starts && device.starts == device.silences);
}
} // namespace

int main()
{
    check_drift();
    check_late_blanks();
    check_stall();
    check_late_device();
    check_restart();
    check_start();
    check_large_pull();
    check_threads();
    return 0;
}
