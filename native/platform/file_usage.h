#pragma once
#include <stdexcept>
#include <string>

namespace ngb
{
// A session can count capacity at the point a request takes its slot. A
// sample at the next swap can miss a whole batch of reads.
struct FileUsage {
    unsigned most_reads{}, most_blocks{}, refused{};
    unsigned short last_file{};
};
inline FileUsage *file_usage;

[[noreturn]] inline void refuse_load(unsigned short file, const char *reason)
{
    if (file_usage) {
        file_usage->last_file = file;
        ++file_usage->refused;
    }
    throw std::runtime_error("file " + std::to_string(file) + ": " + reason);
}
} // namespace ngb
