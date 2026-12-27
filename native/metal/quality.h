// What a picture has beyond what its frame says, and how many pixels.
#pragma once
#include "frame/frame.h"

namespace ngb
{

struct Extent {
    uint32_t width = 0, height = 0;
    bool operator==(const Extent &) const = default;
};

// The defaults are the original look. Each image has the pixels of its frame,
// and each surface the filter that the game asks for.
struct RenderQuality {
    bool antialias = true; // an edge filter, unless there are more samples
    // Above 1, slanted surfaces keep finer levels than the game asks for.
    unsigned anisotropy = 1;
    // How many places in each pixel of a sharp picture edges are drawn at.
    unsigned samples = 1;
    // Pictures on surfaces are drawn from twice their size, with fine grain
    // where one of their texels covers many pixels.
    bool fine_textures = false;
    // Draw as many pixels as the display shows, and at least 1080 lines. Every
    // image of the picture's size gets as many. Any other keeps its own size,
    // and with it the look of the game's glow, trails and heat.
    bool sharp = false;
    Extent display{}; // where a picture without a layer would go
    // Draw a sharp picture with fewer pixels for as long as the GPU does not
    // finish sixty in a second.
    bool steady = false;
    bool operator==(const RenderQuality &) const = default;
};

// What a person sees who does not ask for the original look.
constexpr RenderQuality sharp_quality()
{
    return {.anisotropy = 8,
            .samples = 4,
            .fine_textures = true,
            .sharp = true,
            .steady = true};
}

// Each level below 0 has fewer lines, down to the least.
Extent sharp_extent(frame::Aspect aspect, Extent display, unsigned level);

// Picks the level from the time that the GPU takes for each picture. It goes
// down within a second and comes back after a while without trouble, and later
// each time that this turns out to be too early. The while is short when it was
// not the lost pixels that ended the trouble.
class Pace
{
  public:
    // One picture's time in seconds. share is how many of the pixels of the
    // level above the picture had. Returns the level for the next ones.
    unsigned next(double time, double share, bool lowest);
    unsigned level() const
    {
        return level_;
    }

  private:
    static constexpr unsigned second = 60; // in pictures
    void change(unsigned level);
    unsigned level_ = 0;
    unsigned seen_ = 0, late_ = 0, tight_ = 0; // in this second
    double lost_ = 0; // the time of those that were late
    unsigned calm_ = 0; // pictures since the last trouble
    unsigned age_ = 0; // and since the last change
    unsigned patience_ = 0;
    bool rose_ = true; // The last change was up, or there was none.
    double before_ = 0; // what a late picture took before the last step down
    unsigned helped_ = 0; // pictures that took as much less as they lost pixels
};

} // namespace ngb
