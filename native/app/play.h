// Apart from the rest of the session, because the Xbox SDK's headers and those
// of macOS cannot be read together.
#pragma once
#include "metal/quality.h"
#include <stdexcept>
#include <string>

namespace ngb::content
{
class Disc;
}
namespace ngb::mac
{
class Window;
}

// What the person who plays has asked for. By default it is the original game
// in a sharper picture, on a console that is set to widescreen.
struct PlayOptions {
    ngb::RenderQuality quality = ngb::sharp_quality();
    bool widescreen = true;
    bool flash_step = false; // see flash_step/flash_step.h
};

// A refused mount leaves the window free to close before the app explains why.
struct LaunchError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Play in this window until it closes, with the saves in this profile. Call it
// once in a process, on the thread that keeps the game. Only a LaunchError is
// recoverable. After boot the game still uses what unwinding would take down.
// Return why some settings are not in the profile, or nothing.
std::string play_session(const ngb::content::Disc &disc, const char *profile,
                         ngb::mac::Window &window, const PlayOptions &options);
// Whether the game has left for the Xbox Dashboard or for another game. Neither
// is on the Mac, so the session ends there as if the window had been closed.
bool game_left();
