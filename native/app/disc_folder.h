// Mount the player's extracted disc, and say in plain words what is wrong with a
// folder that cannot be played.
#pragma once
#include "content/disc.h"
#include <filesystem>
#include <stdexcept>

namespace ngb::app
{
class DiscComplaint : public std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Mount the disc in this folder, or throw a DiscComplaint.
content::Disc open_disc(const std::filesystem::path &folder);
} // namespace ngb::app
