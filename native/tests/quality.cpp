// When a sharp picture gives up pixels for its time, and when it takes them
// back.
#include "metal/quality.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <utility>

using namespace ngb;

// What the app shows unless the player asks for something else.
static_assert(sharp_quality() == RenderQuality{.antialias = true,
                                               .anisotropy = 8,
                                               .samples = 4,
                                               .fine_textures = true,
                                               .sharp = true,
                                               .display = {},
                                               .steady = true});

namespace
{
constexpr double share = 0.72; // of the pixels of the level above
constexpr int second = 60; // in pictures

// Draws at the level that Pace asks for. A picture's time is known only after
// the next one is on its way.
struct Mac {
    Pace pace;
    unsigned under_way = 0; // the level of that one
    unsigned lowest = 99;

    // A picture that takes a part of this time for each pixel that it has, and
    // the rest whatever its size.
    void draw(double pixels, double rest = 0)
    {
        const auto level = std::exchange(under_way, pace.level());
        pace.next(pixels * std::pow(share, level) + rest, level ? share : 1,
                  level == lowest);
    }

    // The first picture after which the level is another one, or most.
    int until_change(int most, double pixels, double rest = 0)
    {
        const auto level = pace.level();
        for (int i = 1; i <= most; ++i) {
            draw(pixels, rest);
            if (pace.level() != level) {
                return i;
            }
        }
        return most;
    }
};

constexpr double fast = 0.008, slow = 0.018, very_slow = 0.027;

void goes_down()
{
    Mac mac;
    // Now and then a picture is late, as when a room loads.
    for (int i = 0; i < 100 * second; ++i) {
        mac.draw(i % 15 ? fast : slow);
        assert(mac.pace.level() == 0);
    }
    // Again and again is another matter.
    assert(mac.until_change(second, very_slow) < second / 4);
    assert(mac.pace.level() == 1);
    // The next step waits until this one has shown what it does.
    const int next = mac.until_change(second, very_slow);
    assert(next > second / 2 && next < second * 3 / 4);
    assert(mac.pace.level() == 2);
    assert(mac.until_change(10 * second, very_slow) == 10 * second);
    // There is nothing below the least.
    mac.lowest = 2;
    assert(mac.until_change(10 * second, 2 * very_slow) == 10 * second);
}

void passes()
{
    // Something else holds up the GPU, so fewer pixels do not help. Once it is
    // over they come back soon.
    for (const int stall : {6, 12, 15, 30}) {
        Mac mac;
        for (int i = 0; i < stall; ++i) {
            mac.draw(0, 0.02);
        }
        assert(mac.pace.level() <= 1);
        int back = 0;
        for (; back < 10 * second; ++back) {
            mac.draw(fast);
            assert(mac.pace.level() <= 1);
            if (back > second / 4 && mac.pace.level() == 0) {
                break;
            }
        }
        assert(back > 2 * second && back < 3 * second);
    }
}

void comes_back()
{
    Mac mac;
    mac.until_change(second, slow);
    // Not while the level above would be late with this.
    assert(mac.until_change(100 * second, 0.016) == 100 * second);
    // And not at once when it would not. The few that were late long before
    // the trouble do not count.
    mac = {};
    for (int i = 0; i < 10 * second; ++i) {
        mac.draw(i % 15 ? fast : slow);
    }
    mac.until_change(second, slow);
    mac.until_change(second, slow);
    int wait = mac.until_change(1000 * second, fast);
    assert(wait >= 9 * second && wait <= 11 * second);
    assert(mac.pace.level() == 0);
    // Each time that this was too early, the next one takes longer. So a
    // picture between two levels does not change each second.
    for (int i = 0; i < 6; ++i) {
        mac.until_change(second, slow);
        assert(mac.pace.level() == 1);
        mac.until_change(second, slow);
        const int now = mac.until_change(1000 * second, fast);
        assert(mac.pace.level() == 0);
        assert(now >= std::min(2 * wait, 300 * second) - 2 * second);
        assert(now <= 301 * second);
        wait = now;
    }
    assert(wait >= 299 * second);
    // After a long good while it starts over.
    mac.until_change(60 * second, fast);
    mac.until_change(second, slow);
    mac.until_change(second, slow);
    assert(mac.until_change(1000 * second, fast) <= 11 * second);
}

void sizes()
{
    using enum frame::Aspect;
    // One for one on the display, and one step less each time that takes the
    // pixels to about 0.72.
    assert((sharp_extent(wide, {3024, 1964}, 0) == Extent{3024, 1701}));
    double before = 3024.0 * 1701;
    for (unsigned level = 1; level < 3; ++level) {
        const auto size = sharp_extent(wide, {3024, 1964}, level);
        const double now = double(size.width) * size.height;
        assert(now / before > 0.7 && now / before < 0.75);
        before = now;
    }
    for (unsigned level : {3U, 4U, 99U}) {
        assert((sharp_extent(wide, {3024, 1964}, level) == Extent{1920, 1080}));
    }
    assert((sharp_extent(standard, {3024, 1964}, 0) == Extent{2619, 1964}));
    assert((sharp_extent(standard, {}, 0) == Extent{1440, 1080}));
}
} // namespace

int main()
{
    goes_down();
    passes();
    comes_back();
    sizes();
    std::puts("The picture follows its time and its display.");
}
