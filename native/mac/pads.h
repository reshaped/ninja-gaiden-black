// What the player holds, from the keyboard and the Mac's controllers. Nothing
// here needs a window or a device.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace ngb::mac
{
// Physical Xbox sample before the game's own pad mapping and repeat logic.
struct RawPad {
    uint16_t digital{};
    std::array<uint8_t, 8> pressure{};
    int16_t lx{}, ly{}, rx{}, ry{};
};

// The button of Flash Step among the digital ones. The Xbox's pad has none, and
// the game never gets it.
inline constexpr uint16_t flash_step_button = 0x100;

// Where the buttons of a controller go.
enum class Layout {
    original,
    // The right shoulder is the button of Flash Step. The left one does what
    // the right one did, and a click of the left stick what the left one did.
    flash_step,
};
RawPad lay_out(RawPad pad, Layout layout);

// Whether each key is down, by the Mac's code for where it is on the keyboard.
using Keys = std::array<bool, 128>;
// It is the button of Flash Step in its layout, and nothing in the original.
// All other keys are the same in both.
inline constexpr uint8_t left_shift_key = 56;
RawPad keyboard_sample(const Keys &keys, Layout layout = Layout::original);

// One controller, for as long as the Mac has it.
class Controller
{
  public:
    virtual ~Controller() = default;
    // Nothing if it cannot be read.
    virtual std::optional<RawPad> sample() const = 0;
    // Whether this can be a controller that went, come back.
    virtual bool returns(const Controller &gone) const = 0;
    // The speeds of the slow motor and the fast one, up to 65535. They last
    // until the next call. A controller without motors does nothing.
    virtual void rumble(uint16_t left, uint16_t right) = 0;
};
using Attached = std::vector<std::shared_ptr<Controller>>;

// What the game's one port has at a poll.
struct PortSample {
    RawPad pad;
    bool connected = true;
    unsigned losses = 0; // How often a pad has gone from the port so far.
};

// Decides who holds the game's one port. The keyboard always does, so a player
// without a controller has a pad that never goes. The first controller that
// somebody touches joins it, and the others do nothing while that one stays.
// Once it goes the port is empty, until it comes back or somebody presses
// something on another controller or the keyboard. The first press after a loss
// does nothing in the game, whoever makes it.
class PadPort
{
  public:
    // Without the focus nobody is heard, but a controller can still go.
    PortSample poll(const Keys &keys, bool focused, const Attached &attached,
                    Layout layout = Layout::original);
    // AppKit can take the focus and give it back between two polls.
    void lose_focus();
    // What the game asks of its pad's motors after a poll. Only the controller
    // in use hears it, and none does without the focus.
    void rumble(uint16_t left, uint16_t right);

  private:
    using Speeds = std::array<uint16_t, 2>;
    // What was down before it counted. Each is silent until it is let go.
    struct Stale {
        uint16_t digital{};
        std::array<bool, 8> pressure{};
        bool left{}, right{};

        void add(const RawPad &pad);
        RawPad filter(RawPad pad);
    };
    struct Known {
        std::shared_ptr<Controller> controller;
        Stale stale;
        RawPad now;
        bool unheard; // What the next sample has down is stale.
    };
    static bool touched(const RawPad &pad);
    std::vector<Known> known;
    Keys stale_keys{};
    std::shared_ptr<Controller> used, lost;
    bool wary = false; // The next press does nothing.
    unsigned losses = 0;
    bool heard = false; // A focused poll since the last loss of focus.
    Speeds given{}; // To the one in use.
};
} // namespace ngb::mac
