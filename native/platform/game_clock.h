#pragma once
#include <cstdint>

namespace ngb
{
// The game reads the Mac's calendar unless a test supplies one before the
// simulation starts. A supplied calendar begins at this many seconds since
// 1970, in UTC, and advances with the game's vertical blanks.
void supply_game_clock(int64_t seconds);
} // namespace ngb
