// The calendar the game reads during a test. The source seeds its random
// numbers from it at boot and in scenes that ask for a new sequence.
#pragma once
#include "game_clock.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>

// 00:00 UTC on 20 September 2005. Any fixed second would do. CTest uses this
// one unless NGB_TEST_CLOCK names another in decimal seconds since 1970.
constexpr int64_t default_test_clock = 1127174400;
// 00:00 UTC on 1 January 2038. The original time_t has 32 bits and runs out
// 18 days later, so a run that starts by here cannot pass its end.
constexpr int64_t latest_test_clock = 2145916800;

inline int64_t start_test_clock()
{
    int64_t seconds = default_test_clock;
    if (const char *text = std::getenv("NGB_TEST_CLOCK")) {
        seconds = 0;
        const char *at = text;
        for (; *at >= '0' && *at <= '9' && seconds <= latest_test_clock; ++at) {
            seconds = seconds * 10 + (*at - '0');
        }
        if (at == text || *at || seconds > latest_test_clock) {
            std::fprintf(stderr,
                         "NGB_TEST_CLOCK=%s is not a decimal number of "
                         "seconds from 0 to %lld\n",
                         text, (long long)latest_test_clock);
            std::exit(2);
        }
    }
    // An assertion loses buffered output. This line has to survive one.
    std::fprintf(stderr, "Test clock NGB_TEST_CLOCK=%lld\n",
                 (long long)seconds);
    ngb::supply_game_clock(seconds);
    return seconds;
}
