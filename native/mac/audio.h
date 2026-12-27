#pragma once
#include "sound/output_queue.h"
#import <AVFAudio/AVFAudio.h>
#include <chrono>
#include <functional>
#include <memory>

namespace ngb::mac
{
// Plays a queue on the Mac's current output for as long as this lives, and
// follows the output when it changes. It opens devices and tries again on a
// queue of its own, so neither the window nor the game waits for one while this
// lives. Without a device it says so once and goes on trying.
class Audio
{
  public:
    // Makes the engine for each try. It may throw an NSException.
    using MakeEngine = std::function<AVAudioEngine *()>;
    // How often to look for a change, and for a device while there is none.
    struct Pace {
        std::chrono::milliseconds look{250}, retry{2000};
    };

    // The queue must outlive this. Nothing else may render it.
    explicit Audio(sound::OutputQueue &queue);
    Audio(sound::OutputQueue &queue, MakeEngine make, Pace pace);
    // Nobody may push any more. This waits up to 200 ms for what plays to fade
    // out, and then for the queue to close the device. Frames that are still
    // queued are lost.
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace ngb::mac
