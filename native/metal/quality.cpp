#include "metal/quality.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ngb
{

Extent sharp_extent(frame::Aspect aspect, Extent display, unsigned level)
{
    constexpr uint32_t least = 1080, most = 2160;
    constexpr std::array shares{1.0, 0.85, 0.72, 0.61, 0.5};
    const auto shown =
        frame::destination(aspect, display.width, display.height);
    const double whole = std::min(shown.height, most);
    const auto lines = std::max(
        least,
        uint32_t(std::lround(
            whole * shares[std::min<size_t>(level, shares.size() - 1)])));
    if (lines == shown.height) {
        return {shown.width, shown.height};
    }
    // Both shapes are less than twice as wide as high.
    return {frame::destination(aspect, 2 * lines, lines).width, lines};
}

void Pace::change(unsigned level)
{
    rose_ = level < level_;
    level_ = level;
    seen_ = late_ = tight_ = calm_ = age_ = helped_ = 0;
    lost_ = 0;
}

unsigned Pace::next(double time, double share, bool lowest)
{
    // The rest of a sixtieth of a second is for the copy to the window.
    constexpr double limit = 0.0145;
    constexpr unsigned often = second / 10, longest = 300 * second;
    ++age_;
    if (!rose_ && age_ <= second / 2) {
        // Another program can hold up the GPU for a moment, whatever the level.
        // So look at half a second of this one before the next step down.
        const double hoped = before_ * share;
        helped_ += std::abs(time - hoped) < (before_ - hoped) / 2;
        if (age_ == second / 2) {
            const bool helped = helped_ >= second / 4;
            patience_ = std::max(patience_, (helped ? 10 : 2) * second);
        }
        return level_;
    }
    ++seen_;
    tight_ += time > limit * share;
    if (time > limit) {
        ++late_;
        lost_ += time;
    }
    if (late_ == often && !lowest) {
        // It was too early to come back.
        const bool early = rose_ && age_ < 30 * second;
        patience_ = early ? std::min(2 * patience_, longest) : 0;
        before_ = lost_ / often;
        change(level_ + 1);
    } else if (seen_ == second) {
        calm_ = tight_ < often / 2 ? calm_ + second : 0;
        seen_ = late_ = tight_ = 0;
        lost_ = 0;
        if (level_ && calm_ >= patience_) {
            change(level_ - 1);
        }
    }
    return level_;
}

} // namespace ngb
