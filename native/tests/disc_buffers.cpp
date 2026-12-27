#include "bank_buffer.h"
#include "sound/channel.h"
#include <cassert>
#include <cstdio>

// At the end of a route every sound of a bank has ended or been stopped, and
// the game has given back each buffer.
void check_buffers()
{
    const auto &counts = ngb::bank_counts();
    std::fprintf(stderr,
                 "Bank device created %u played %u ended %u loops %u wraps %u "
                 "releases %u\n",
                 counts.created, counts.played, counts.ended, counts.looping,
                 counts.wrapped, counts.released);
    assert(counts.played && counts.ended && counts.created == counts.released);
    for (const auto &channel : channels) {
        assert(!channel.buffer);
    }
}
