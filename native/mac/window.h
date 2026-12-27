#pragma once
#include "frame/frame.h"
#include "mac/pads.h"
#include "metal/quality.h"
#include <functional>
#include <stdexcept>

namespace ngb::sound
{
class OutputQueue;
}

namespace ngb::mac
{
// The queue and the renderer must retire a picture by this many turns later.
inline constexpr unsigned picture_delay = 5;

struct PresentationError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Window
{
  public:
    bool closing() const;
    // Ask the session to end, as closing the window does.
    void close();
    // Who holds the game's port, and what is down on it now. This waits for the
    // main thread.
    PortSample poll_pad(Layout layout);
    // Speeds for the motors of whoever holds the port. This does not wait.
    void rumble(uint16_t left, uint16_t right);
    // Whether the game goes on, and is not paused by the player. The display
    // stays on for it while the window can be seen. This does not wait.
    void playing(bool now);
    // Whether all settings of the session are stored. The title says so while
    // they are not. This does not wait.
    void settings_saved(bool now);
    void submit(std::shared_ptr<const frame::Frame> picture, uint64_t tick);
    void wait_for_display(uint64_t tick);
    // Where the mix goes to be heard. Null unless somebody plays in the window.
    // Push only from the session's thread, and not after the session.
    sound::OutputQueue *speaker();
    // A session without a window, for a test. It lasts as long as the process.
    static Window &unshown(const char *shaders);
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

  private:
    struct State;
    State &state_;
    explicit Window(State &state) : state_(state)
    {
    }
    // Wait for the pictures submitted so far.
    void finish();
    friend int run_window(const char *, bool, RenderQuality,
                          const std::function<int(Window &)> &);
    friend int run_unshown(const char *, const std::function<int(Window &)> &);
};

// Make the app's object, before anything else does. It lets every request to
// quit wait for the session.
void start_appkit();

// AppKit stays on the main thread. The callback and every original game
// task it starts stay on one dedicated thread until the session ends.
int run_window(const char *shaders, bool interactive, RenderQuality quality,
               const std::function<int(Window &)> &play);
// The same threads and queues around a window that is never shown, for a test.
int run_unshown(const char *shaders, const std::function<int(Window &)> &play);
} // namespace ngb::mac
