#pragma once
#include "copied_file.h"
#include <chrono>
#include <memory>
#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

struct FileDirectory;

namespace ngb
{
namespace content
{
class Disc;
}

// Named media and archive reads share the same checked mount.
const content::Disc &mounted_disc();

// Storage belongs to the same verified executable as the source tables.
int *watched_salts();

// Keep Xbox directory bytes separate from the published pointer arrays.
inline constexpr size_t directory_capacity = 0xe800;
void *directory_buffer();
FileDirectory *bind_directory(const void *source, size_t bytes);

using ArchiveCopy = std::shared_ptr<const CopiedFile>;
// Provide a closed copy from this mount's utility drive, or null if missing.
ArchiveCopy utility_file(const char *path);
// How long the mounted disc's reads stay busy.
struct ReadPace;
std::optional<ReadPace> mounted_pace();
// Service single-producer reads into stream joints on the simulation thread. A
// paced mount waits for the worker instead of giving up after most. Return
// whether a read has yet to end.
bool service_stream_reads(std::chrono::nanoseconds most);
// Synthetic. The next read of a stream takes this much longer.
void delay_stream_read(std::chrono::milliseconds time);

// Fix how long each read stays busy, so that a run can be repeated. Without a
// seed that is `polls` status polls. A seed starts a fixed sequence that gives
// each read its own number of polls, from none to `polls`.
struct ReadPace {
    unsigned polls{};
    std::optional<unsigned> seed;
};

// A test can take the drive's part in each read of an archive's member. The
// game gives the file and the archive that it reads, on D: or Z:. A read that
// fails does so when it would have ended. A late one brings its data after
// late_read.
enum class DriveAnswer { data, error, late };
inline constexpr std::chrono::seconds late_read{12};
using DriveTest = std::function<DriveAnswer(int file, const char *archive)>;
void test_drive(DriveTest answer);

// Mount an already indexed disc under the recovered file calls. The game reads
// the directory and opens its archives through them, and so does a test that
// needs them without a game.
// Construct, poll and destroy on the simulation thread. A read completes on the
// first poll after its worker finishes. With a pace it answers busy that
// many times and completes on the next, waiting for the worker if necessary, so
// that a repeated test spends the same turns loading.
class ArchiveDevice
{
  public:
    explicit ArchiveDevice(const content::Disc &disc,
                           std::optional<ReadPace> pace = {});
    ~ArchiveDevice();
    ArchiveDevice(const ArchiveDevice &) = delete;
    ArchiveDevice &operator=(const ArchiveDevice &) = delete;

  private:
    struct Mount;
    std::unique_ptr<Mount> mount;
};
} // namespace ngb
