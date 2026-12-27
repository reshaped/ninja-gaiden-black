#pragma once
#include <chrono>
#include <cstddef>

// The utility drive starts empty, so each launch copies the archives of its
// chapter again. A session that somebody plays gives that copy up to this
// much of the host's time in each turn. A test keeps the source's own rate, one
// chunk for each sleep, unless it asks for the played one.
inline constexpr std::chrono::milliseconds played_copy_budget{2};
// The source gives up after a hundred polls in a row that find nothing. A drive
// can take seconds to wake, so while the Mac waits for one, the host's time
// from poll to poll is at least this. The source's rate waits as long.
inline constexpr std::chrono::milliseconds played_slow_poll{100};
void play_copy();
bool played_copy();

// A blank has passed for the game's tick count and for a worker that sleeps.
void pass_utility_blank();
// Let the game's other threads run, whether it is in a task or between two.
void service_utility();

// Whether its worker has ended with every file closed, and how many it holds.
struct UtilityDrive {
    bool idle;
    size_t files;
};
UtilityDrive utility_drive();

// What the worker has written of its archive so far.
size_t copied_bytes();
// How often a worker has run, over all archives.
unsigned worker_turns();
// Synthetic. The drive sends an archive no more once this much is copied.
void silence_drive(size_t copied);
