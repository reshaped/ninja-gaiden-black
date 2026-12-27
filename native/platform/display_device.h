#pragma once
#include <ratio>

namespace ngb
{
// The time from one blank to the next, in seconds. An NTSC picture has 59.94
// fields a second. The movie, sound and calendar clocks count blanks at it.
using BlankPeriod = std::ratio<1001, 60000>;

// What the program around the game does as the display goes on. The device
// calls each on the simulation thread. A null swapped or blank does nothing.
// The device cannot do without commands.
struct DisplayEvents {
    // The chip has all of a picture's commands and should run them. Give the
    // game an empty push buffer to go on with.
    void (*commands)();
    // The game has ended a picture and queued its flip. It calls this from a
    // frame of frame_loop, or of a loop inside a task that shows its own
    // pictures. The game goes on when this returns.
    void (*swapped)();
    // A vertical blank has passed, and the game's own callback has seen it.
    void (*blank)();
};
extern DisplayEvents display_events;

// Pass one vertical blank. It shows the flip that is due and tells the game.
void vertical_blank();

// Set the console's default states, as creating the device does.
void display_defaults();

// End the device that Direct3D_CreateDevice made.
void release_display();
} // namespace ngb
