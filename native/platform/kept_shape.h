#pragma once
#include <d3d8types.h>
#include "render/graphics.h"
#include "render/vertex.h"

namespace ngb
{
// The game has one set of flat pictures and texts, made for 4:3. In 16:9 it
// spreads them over the wider screen, and gives only some of them their own
// width back. The original stretches the others.
//
// While a KeptShape lives, all that the game puts on its draw list keeps its
// shape. It moves toward a place that stays where it is, given in the 720
// pixels of the screen, so parts that belong together stay together. The
// outermost one counts. What covers the whole width still does. At 4:3 nothing
// changes.
class KeptShape
{
  public:
    static constexpr float left = 0, middle = 360, right = 720;

    explicit KeptShape(float still) : outer(place)
    {
        about(still);
    }
    ~KeptShape()
    {
        place = outer;
    }
    KeptShape(const KeptShape &) = delete;
    KeptShape &operator=(const KeptShape &) = delete;

    // What comes next moves toward another place.
    void about(float still)
    {
        const bool wide = present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN;
        if (wide && !outer.kept) {
            place = {true, still};
        }
    }
    // What comes next stays as the game places it.
    void off()
    {
        place = outer;
    }

    // The corners of a picture, a panel or a line that was just put on the
    // list. A panel or a line that reaches an edge of the screen still does.
    static void keep(QuadVertex *corners, int count, bool picture)
    {
        if (!place.kept) {
            return;
        }
        float first = corners[0].x, last = first;
        for (int i = 1; i < count; ++i) {
            first = corners[i].x < first ? corners[i].x : first;
            last = corners[i].x > last ? corners[i].x : last;
        }
        // The game shifts all of them by half a pixel.
        const float end = right - 1;
        if (first <= left && last >= end) {
            return;
        }
        for (int i = 0; i < count; ++i) {
            auto &x = corners[i].x;
            if (picture || (x > left && x < end)) {
                x = place.still + (x - place.still) * width;
            }
        }
    }
    // How wide something is that a KeptShape of its own will show.
    static float shown(float measured)
    {
        const bool wide = present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN;
        return wide && !place.kept ? measured * width : measured;
    }

  private:
    static constexpr float width = ASPECT_NARROW / ASPECT_WIDE;
    struct Place {
        bool kept;
        float still;
    };
    static inline thread_local Place place;
    Place outer;
};
} // namespace ngb
