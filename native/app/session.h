// The program around the game, from the disc to the window. The game itself
// starts at xbox_main and decides everything else.
#pragma once
#include "play.h"
#include <chrono>
#include <functional>
#include <xinput.h>

namespace ngb::sound
{
class OutputQueue;
}
namespace ngb::mac
{
struct PortSample;
}

// The parts of play_session, in their order.
void connect_display();
// Boot the game as far as its first picture. device_step goes on from there.
void boot_game();
// Play on until the window closes. What the game shows and plays is up to the
// caller here, and goes to the window in play_in.
void run_session(ngb::mac::Window &window);
void play_in(ngb::mac::Window &window);
// Take down what the game keeps until the console is switched off.
void release_game();

// A blank for the players: what plays goes on, and then the library's threads
// fill the rings and read on.
void service_audio();
// Drive one original game frame with a physical controller sample. The pad
// stays on its port.
void device_step(const XINPUT_GAMEPAD &);
// The same with a port that can lose its pad. A game at 30 frames a second
// polls twice in one, and each poll asks for what the port has by then. After a
// poll the pad on the port gets the speeds of its motors, up to 65535.
struct PortDevice {
    std::function<ngb::mac::PortSample()> poll;
    std::function<void(uint16_t left, uint16_t right)> rumble;
};
void port_step(const PortDevice &);

// The Mac's clock, or a test's stand-in for it.
struct RealTime {
    using Point = std::chrono::steady_clock::time_point;
    Point (*now)();
    void (*sleep_until)(Point);
};
extern const RealTime mac_clock;
// From here on each device_step lasts as long as its blanks do on a display.
void pace_blanks(const RealTime &time);

// Let the window's speaker hear the session for as long as this lives.
class Heard
{
  public:
    explicit Heard(ngb::sound::OutputQueue *speaker);
    ~Heard();
    Heard(const Heard &) = delete;
    Heard &operator=(const Heard &) = delete;

  private:
    const bool listens_;
};

// How often the game has polled the pads, found none on the port, sent a pad's
// rumble and committed its sounds, and how many pictures waited for their blank
// at the last poll.
struct DeviceCalls {
    unsigned polls, empty_ports, feedbacks, commits, pictures_waiting;
};
const DeviceCalls &device_calls();
