#include "mac/audio.h"
#include "sound/ring.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

// The Mac's output without a device. Every engine here renders into memory by
// hand, so nothing can be heard.
namespace
{
using namespace std::chrono_literals;
using ngb::sound::OutputQueue;
constexpr double turn = 2 * std::numbers::pi;
constexpr double tone = turn * 440 / ngb::sound::mix_rate;

AVAudioEngine *offline_engine()
{
    auto *engine = [[AVAudioEngine alloc] init];
    auto *format = [[AVAudioFormat alloc]
        initStandardFormatWithSampleRate:ngb::sound::mix_rate
                                channels:2];
    NSError *error = nil;
    const bool offline = [engine
        enableManualRenderingMode:AVAudioEngineManualRenderingModeOffline
                           format:format
                maximumFrameCount:512
                            error:&error];
    // An engine that missed this would open the Mac's own device.
    if (!offline || !engine.isInManualRenderingMode) {
        std::abort();
    }
    return engine;
}

// The engines that an Audio asked for. The first tries can fail.
struct Engines {
    std::mutex lock;
    std::vector<AVAudioEngine *> made;
    unsigned tries = 0, failures = 0;

    AVAudioEngine *make()
    {
        std::lock_guard guard(lock);
        if (tries++ < failures) {
            if (tries == 1) {
                return nil;
            }
            [NSException raise:@"NoDevice" format:@"synthetic failure"];
        }
        made.push_back(offline_engine());
        return made.back();
    }
    // Wait until this many were made and the last one runs.
    AVAudioEngine *running(size_t count)
    {
        for (unsigned i = 0; i < 2000; ++i) {
            {
                std::lock_guard guard(lock);
                if (made.size() == count && made.back().running) {
                    return made.back();
                }
            }
            std::this_thread::sleep_for(5ms);
        }
        assert(!"no engine came up");
        std::abort();
    }
};

struct Tone {
    uint64_t blanks = 0, frames = 0;

    void blank(OutputQueue &queue)
    {
        std::vector<int16_t> mix;
        for (unsigned i = ngb::sound::blank_frames(blanks++); i--; ++frames) {
            const double at = tone * double(frames % 1200);
            mix.push_back(int16_t(std::lround(cos(at) * 16384)));
            mix.push_back(int16_t(std::lround(sin(at) * 16384)));
        }
        queue.push(mix);
    }
};

// What the engine's output was for one pull after another. The left side leads
// the right one by a quarter of a turn.
struct Heard {
    AVAudioPCMBuffer *buffer = nil;
    double phase = 0, gain = 0;
    unsigned loud = 0, starts = 0, ends = 0;

    bool pull(AVAudioEngine *engine)
    {
        if (!buffer) {
            buffer = [[AVAudioPCMBuffer alloc]
                initWithPCMFormat:engine.manualRenderingFormat
                    frameCapacity:512];
        }
        NSError *error = nil;
        if ([engine renderOffline:512 toBuffer:buffer error:&error] !=
            AVAudioEngineManualRenderingStatusSuccess) {
            return false;
        }
        assert(buffer.frameLength == 512);
        for (unsigned i = 0; i < 512; ++i) {
            check(buffer.floatChannelData[0][i] * 2,
                  buffer.floatChannelData[1][i] * 2);
        }
        return true;
    }

  private:
    void check(double x, double y)
    {
        const double now = std::hypot(x, y);
        assert(std::abs(now - gain) < 1.0 / OutputQueue::fade + 1e-3);
        const double angle = std::atan2(y, x);
        if (now > .1 && gain > .1) {
            const double step = std::remainder(angle - phase, turn) / tone;
            assert(std::abs(step - 1) < .03);
        }
        loud += now > .99 && now < 1.01;
        starts += now > 0 && gain == 0;
        ends += now == 0 && gain > 0;
        phase = angle;
        gain = now;
    }
};

// Let a second pass, by the engine's clock.
void play(AVAudioEngine *engine, OutputQueue &queue, Tone &tone, Heard &heard)
{
    double due = 0;
    for (unsigned i = 0; i < 48000 / 512; ++i) {
        for (; due <= i * 512; due += 800.8) {
            tone.blank(queue);
        }
        assert(heard.pull(engine));
    }
}

const ngb::mac::Audio::Pace quick{5ms, 20ms};

// The tone comes out on its own side, once for each engine that takes over.
void check_changes()
{
    OutputQueue queue;
    Engines engines;
    Tone tone;
    {
        ngb::mac::Audio audio(queue, [&] { return engines.make(); }, quick);
        auto *first = engines.running(1);
        Heard one;
        play(first, queue, tone, one);
        assert(one.loud > 40000 && one.starts == 1 && !one.ends);

        // Headphones go in.
        [NSNotificationCenter.defaultCenter
            postNotificationName:AVAudioEngineConfigurationChangeNotification
                          object:first];
        auto *second = engines.running(2);
        assert(second != first && !first.running && queue.silent());
        Heard two;
        play(second, queue, tone, two);
        assert(two.loud > 40000 && two.starts == 1 && !two.ends);

        // A device can also go away without a word.
        [second stop];
        auto *third = engines.running(3);
        Heard three;
        play(third, queue, tone, three);
        assert(three.loud > 40000 && three.starts == 1 && !three.ends);
        // Nothing changed since, so nothing is opened again.
        std::this_thread::sleep_for(100ms);
        assert(engines.running(3) == third);
    }
    assert(!engines.made.back().running && queue.silent() && !queue.queued());
}

// The output closes while a device still plays. The tone ends in silence.
void check_close()
{
    OutputQueue queue;
    Engines engines;
    Tone tone;
    Heard heard;
    auto audio = std::make_unique<ngb::mac::Audio>(
        queue, [&] { return engines.make(); }, quick);
    auto *engine = engines.running(1);
    play(engine, queue, tone, heard);
    assert(!heard.ends);
    // Enough for longer than the output waits for the device alone.
    tone.blank(queue);
    tone.blank(queue);
    // A device keeps to its own clock. If it wakes late, as on a busy machine,
    // it asks for what it missed at once.
    std::thread device([&] {
        auto due = std::chrono::steady_clock::now();
        while (heard.pull(engine)) {
            due += std::chrono::microseconds(512 * 1000000LL /
                                             ngb::sound::mix_rate);
            std::this_thread::sleep_until(due);
        }
    });
    audio.reset();
    device.join();
    assert(!engine.running);
    assert(heard.ends == 1);
    assert(heard.gain == 0);
}

// No device for the first tries. The game's side goes on, one line says why,
// and the sound starts once there is a device.
void check_no_device()
{
    std::fflush(stderr);
    const int kept = dup(STDERR_FILENO);
    std::FILE *log = std::tmpfile();
    assert(kept >= 0 && log && dup2(fileno(log), STDERR_FILENO) >= 0);
    {
        OutputQueue queue;
        Engines engines;
        engines.failures = 3;
        Tone tone;
        ngb::mac::Audio audio(queue, [&] { return engines.make(); }, quick);
        for (unsigned i = 0; i < 1000; ++i) {
            tone.blank(queue);
        }
        auto *engine = engines.running(1);
        assert(engines.tries == 4);
        Heard heard;
        play(engine, queue, tone, heard);
        assert(heard.loud > 40000 && heard.starts == 1);
    }
    std::fflush(stderr);
    dup2(kept, STDERR_FILENO);
    close(kept);
    std::rewind(log);
    char line[256];
    unsigned lines = 0;
    while (std::fgets(line, sizeof(line), log)) {
        lines += std::string(line).starts_with("No sound: ");
        std::fputs(line, stdout);
    }
    std::fclose(log);
    assert(lines == 1);
}
} // namespace

int main()
{
    @autoreleasepool {
        check_changes();
        check_close();
        check_no_device();
    }
    std::puts("The output follows its device and fades out as it closes");
    return 0;
}
