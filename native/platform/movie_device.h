#pragma once
#include <cstdint>
#include <string>

namespace ngb
{
struct MoviePlayback {
    std::string file;
    std::uint64_t duration{}, last_picture_end{};
    unsigned decoded{}, converted{}, released{};
    int channel{}, volume{};
    bool ended{}, stopped{}, destroyed{};
};
const MoviePlayback &movie_playback();
std::string movie_path(const char *name);
} // namespace ngb
