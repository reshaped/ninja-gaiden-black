#pragma once
#include "frame/frame.h"
#include <array>
#include <span>

// The strokes of ink that Flash Step leaves behind and comes back in. A mesh
// follows from its arguments alone, noise included, so a picture can be left
// out or made twice. The game's random numbers are not touched.
namespace ngb::flash
{
using Point = std::array<float, 3>; // in the world, in metres

struct Burst {
    bool arrival = false;
    bool in_air = false; // let strokes extend below the feet
    int age = 0; // steps since it began
    Point feet{}; // base of the strokes, below his middle in the air
    std::span<const Point> joints{}; // of the pose he left in, if he leaves
};

// How the picture sees the world.
struct Lens {
    frame::Matrix view = frame::identity; // to the eye, with z ahead
    float scale = 1; // from there down the screen, half of which is 1 at z 1
    unsigned height = 480; // of the picture, in pixels
};

// The middle of the burst, and how far any of it reaches from there.
inline constexpr float burst_half_height = .85F;
Point burst_middle(const Burst &burst);
inline constexpr float burst_reach = 2.2F;

// Triangles with alpha, or none if it is over or at the lens.
frame::Geometry burst_mesh(const Burst &burst, const Lens &lens);
} // namespace ngb::flash
