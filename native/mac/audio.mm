#include "mac/audio.h"
#include "sound/ring.h"

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <utility>

namespace ngb::mac
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Audio::State {
    sound::OutputQueue &queue;
    MakeEngine make;
    Pace pace;
    dispatch_queue_t thread = dispatch_queue_create(
        "ngb.sound", DISPATCH_QUEUE_SERIAL_WITH_AUTORELEASE_POOL);
    dispatch_source_t timer =
        dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, thread);
    AVAudioEngine *engine = nil;
    id observer = nil;
    std::shared_ptr<std::atomic<bool>> changed;
    Clock::time_point retry;
    bool told = false;

    State(sound::OutputQueue &queue, MakeEngine make, Pace pace)
        : queue(queue), make(std::move(make)), pace(pace)
    {
    }

    void close()
    {
        if (observer) {
            [NSNotificationCenter.defaultCenter removeObserver:observer];
            observer = nil;
        }
        // No render block runs after this.
        [engine stop];
        engine = nil;
        queue.restart();
    }

    // Return what went wrong, or nothing.
    std::string start()
    {
        AVAudioEngine *next = make();
        AVAudioFormat *route = [next.outputNode outputFormatForBus:0];
        if (!route.channelCount || !route.sampleRate) {
            return "no output device";
        }
        auto *format = [[AVAudioFormat alloc]
            initStandardFormatWithSampleRate:sound::mix_rate
                                    channels:2];
        // The block runs on the device's thread. It holds nothing but this.
        auto *source = &queue;
        AVAudioSourceNodeRenderBlock render = ^OSStatus(
            BOOL *silence, const AudioTimeStamp *, AVAudioFrameCount frames,
            AudioBufferList *buffers) {
          if (buffers->mNumberBuffers != 2) {
              return kAudio_ParamError;
          }
          for (unsigned i = 0; i < 2; ++i) {
              const auto &side = buffers->mBuffers[i];
              if (!side.mData || side.mDataByteSize / sizeof(float) < frames) {
                  return kAudio_ParamError;
              }
          }
          *silence = NO;
          source->render(static_cast<float *>(buffers->mBuffers[0].mData),
                         static_cast<float *>(buffers->mBuffers[1].mData),
                         frames);
          return noErr;
        };
        auto *node = [[AVAudioSourceNode alloc] initWithFormat:format
                                                   renderBlock:render];
        [next attachNode:node];
        // The call that replaces this one needs macOS 27.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [next connect:node to:next.mainMixerNode format:format];
#pragma clang diagnostic pop
        auto dirty = std::make_shared<std::atomic<bool>>(false);
        changed = dirty;
        engine = next;
        // A late notification can only mark the engine that it is about.
        observer = [NSNotificationCenter.defaultCenter
            addObserverForName:AVAudioEngineConfigurationChangeNotification
                        object:next
                         queue:nil
                    usingBlock:^(NSNotification *) {
                      dirty->store(true, std::memory_order_release);
                    }];
        NSError *failure = nil;
        if ([next startAndReturnError:&failure]) {
            return {};
        }
        return failure.localizedDescription.UTF8String ?: "it did not start";
    }

    void open()
    {
        close();
        std::string error;
        @try {
            error = start();
        } @catch (NSException *exception) {
            error = exception.reason.UTF8String ?: "the audio engine failed";
        }
        if (error.empty()) {
            return;
        }
        close();
        retry = Clock::now() + pace.retry;
        if (!std::exchange(told, true)) {
            std::fprintf(stderr, "No sound: %s. The game goes on without it.\n",
                         error.c_str());
        }
    }

    void look()
    {
        if (engine ? changed->load(std::memory_order_acquire) || !engine.running
                   : Clock::now() >= retry) {
            open();
        }
    }
};

Audio::Audio(sound::OutputQueue &queue)
    : Audio(queue, [] { return [[AVAudioEngine alloc] init]; }, Pace{})
{
}

Audio::Audio(sound::OutputQueue &queue, MakeEngine make, Pace pace)
    : state(std::make_unique<State>(queue, std::move(make), pace))
{
    auto *own = state.get();
    dispatch_source_set_timer(own->timer, DISPATCH_TIME_NOW,
                              std::chrono::nanoseconds(pace.look).count(),
                              NSEC_PER_MSEC);
    // The first look finds no engine, and opens one.
    dispatch_source_set_event_handler(own->timer, ^{
      own->look();
    });
    dispatch_resume(own->timer);
}

Audio::~Audio()
{
    // The queue runs dry and fades out within this time. Then the device plays
    // the last frames it was given.
    const auto end = Clock::now() + 200ms;
    while (!state->queue.silent() && Clock::now() < end) {
        std::this_thread::sleep_for(5ms);
    }
    std::this_thread::sleep_for(20ms);
    auto *own = state.get();
    dispatch_sync(own->thread, ^{
      dispatch_source_cancel(own->timer);
      own->close();
    });
}
} // namespace ngb::mac
