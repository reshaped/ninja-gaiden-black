#pragma once
#include <string>

namespace ngb
{
// The exit status of a run that stopped and reported it.
inline constexpr int stop_status = 70;

// Give each stop of this process one report on stderr and end it there with
// stop_status. An uncaught exception, a failed assertion, a trapped device call
// and every other call of abort print their cause first. For a memory fault or
// a trap the report names the signal and the address. It adds where the game
// was and which functions led there. A stop on another thread holds the game's
// thread first. Call it before the game starts.
void report_stops();

// Call this at the end of a report, on the thread that stopped. The process
// ends when it returns. Null calls nothing.
void after_report(void (*then)());

// Say what the game last asked of the disc, a movie or the profile.
void note_operation(const std::string &what);
} // namespace ngb
