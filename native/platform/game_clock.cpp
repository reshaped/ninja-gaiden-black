#include "game_clock.h"
#include <xtl.h>
#include "system/main.h"
#include <ctime>
#include <optional>

namespace
{
std::optional<int64_t> supplied;
}

void ngb::supply_game_clock(int64_t seconds)
{
    supplied = seconds;
}

// arm_clock.h directs time() in the recovered callers here. This file is
// built without that header, so time() below is the system's.
extern "C" time_t ngb_game_time(time_t *seconds)
{
    time_t now;
    if (supplied) {
        // The movie and audio test devices use the same 59.94 Hz.
        now = *supplied + int64_t(system_state.vertical_blanks) * 1001 / 60000;
    } else {
        now = std::time(nullptr);
    }
    if (seconds) {
        *seconds = now;
    }
    return now;
}

// The game takes the cycles that a frame needed for its load, and leaves out
// particles, shadows and sounds over a full one. A chip and a processor that
// need no time of their own make every load the blanks that the game waited for
// inside the frame. The Mac's own cycles would let its speed, or a picture that
// only a preview builds, change what happens next.
extern "C" __int64 ngb_game_cycles()
{
    constexpr __int64 a_second = 733333333, a_blank = a_second * 1001 / 60000;
    return system_state.vertical_blanks * a_blank;
}

// The game compares the time of day in some events and shows it on clocks. A
// supplied calendar has no time zone, or a run would depend on the Mac's.
void GetLocalTime(SYSTEMTIME *time)
{
    const time_t now = ngb_game_time(nullptr);
    struct tm at{};
    if (supplied) {
        gmtime_r(&now, &at);
    } else {
        localtime_r(&now, &at);
    }
    *time = {};
    time->wYear = at.tm_year + 1900;
    time->wMonth = at.tm_mon + 1;
    time->wDayOfWeek = at.tm_wday;
    time->wDay = at.tm_mday;
    time->wHour = at.tm_hour;
    time->wMinute = at.tm_min;
    time->wSecond = at.tm_sec;
}
