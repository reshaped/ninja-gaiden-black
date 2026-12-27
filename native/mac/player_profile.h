#pragma once
#include <string>

namespace ngb::mac
{
// Where a session that someone plays keeps its saves: NGB/profile.sqlite in the
// user's Application Support. Make the folder if it is missing, and leave the
// file to Profile. Throw if the folder cannot be made. A test must not call
// this without a home folder of its own.
std::string player_profile();
} // namespace ngb::mac
