#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace ngb
{
// Bring bytes of a file on the disc, or throw. It runs on any thread.
using DiscRead =
    std::function<std::vector<std::byte>(uint64_t at, size_t bytes)>;

// A file on the game's utility drive, which holds what the game has read from a
// file on the disc. Each write is compared with the disc's file at the same
// place, on a thread of its own. Where the two are equal the bytes leave memory
// and a later read brings them from the disc. Where they differ, or the disc
// cannot be read, they stay in memory.
class CopiedFile
{
  public:
    explicit CopiedFile(DiscRead disc);
    // Add to the end. This never waits for the disc.
    void write(const void *data, size_t bytes);
    uint64_t size() const;
    // Any thread may read. This throws for bytes past the end, and as the
    // disc's own read does. The first write always stays in memory, so that a
    // read within it waits for no drive.
    std::vector<std::byte> read(uint64_t at, size_t bytes) const;
    // How many bytes are in memory now.
    size_t held() const;

  private:
    struct Parts;
    std::shared_ptr<Parts> parts;
};
} // namespace ngb
