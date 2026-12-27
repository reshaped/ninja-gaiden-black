#include "strokes.h"
#include "numbers.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace ngb::flash
{
namespace
{
struct Vec {
    float x, y, z;
};
constexpr Vec operator+(Vec a, Vec b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
constexpr Vec operator-(Vec a, Vec b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
constexpr Vec operator*(Vec a, float by)
{
    return {a.x * by, a.y * by, a.z * by};
}
constexpr Vec up{0, 1, 0};

Vec vec(const Point &p)
{
    return {p[0], p[1], p[2]};
}

// Between 0 and 1, and the same for each burst of one kind. Every stroke takes
// its share whether or not it is still there, so it keeps its place.
class Noise
{
    std::minstd_rand next_;

  public:
    explicit Noise(unsigned seed) : next_(seed)
    {
    }
    float operator()()
    {
        return float(next_()) / float(std::minstd_rand::max());
    }
};

struct Marks {
    std::vector<frame::Vertex> vertices;
    std::vector<uint32_t> indices;

    // A diamond, full in the middle and clear at its four corners, so that it
    // tapers in width and in strength.
    void stroke(Vec middle, Vec tip, Vec tail, Vec side, frame::Color color)
    {
        const auto first = uint32_t(vertices.size());
        add(middle, color);
        color[3] = 0;
        for (const Vec v : {tip, side, tail, side * -1}) {
            add(middle + v, color);
        }
        for (unsigned i = 0; i < 4; ++i) {
            for (const auto at : {0U, 1 + i, 1 + (i + 1) % 4}) {
                indices.push_back(first + at);
            }
        }
    }
    void add(Vec at, const frame::Color &color)
    {
        vertices.push_back({at.x, at.y, at.z, 0, 0, color});
    }
};

// What all strokes of one picture share.
struct Brush {
    Marks marks{};
    Vec feet;
    Vec right; // level, across the screen
    float past; // of the burst, from 0 to 1
    float strength;
    float pixel; // as wide as one there
};

// One mark on each joint, so that the pose stays readable. Those at the hands
// and feet are smaller, or he would turn into a column.
void pose(Brush &brush, const Burst &burst)
{
    auto &[marks, feet, right, t, strength, pixel] = brush;
    // The dark silhouette breaks into lines before the cuts fade.
    const float left = (1 - t) * (1 - t);
    const Vec middle = vec(burst_middle(burst));
    for (const auto &joint : burst.joints) {
        const Vec off = vec(joint) - middle;
        const float far = std::hypot(off.x, off.y, off.z);
        const float radius = std::clamp(.22F - .28F * far, .085F, .2F);
        const Vec p = vec(joint);
        const float tail = burst.in_air
                               ? radius * 2
                               : std::clamp(p.y - feet.y, 0.F, radius * 2);
        marks.stroke(p, up * (radius * 2.6F), up * -tail,
                     right * (radius * (.78F * left)),
                     {.01F, .03F, .07F, strength * left});
    }
}

// Parallel cuts pull the pose apart vertically. On return the outer strokes
// close in around him, leaving his face and the next attack clear.
void cuts(Brush &brush, const Burst &burst, Noise &noise)
{
    auto &[marks, feet, right, t, strength, pixel] = brush;
    const bool arrival = burst.arrival;
    const int count = arrival ? arrival_cuts : departure_cuts;
    const auto &lives = arrival ? arrival_lives : departure_lives;
    for (int i = 0; i < count; ++i) {
        const float phase = t / (lives[0] + (lives[1] - lives[0]) * noise());
        // The two sides are staggered in pairs, and the overlap within each
        // pair is offset, so that the bright edges stay apart from afar.
        const float side = (i % 2 ? -1.F : 1.F) * (float(i / 2) + noise()) *
                           (2.F / float(count));
        const float height = noise();
        // Keep a few strong brush marks among the short flecks.
        const bool long_cut = i % 5 == 1 || i % 5 == 3;
        const float width = (long_cut ? .029F : .009F) + .018F * noise();
        const float above = (long_cut ? .5F : .12F) + .34F * noise();
        const float below = (long_cut ? .54F : .12F) + .32F * noise();
        if (phase >= 1) {
            continue;
        }
        const float life = 1 - phase;
        float alpha = strength * (1 - phase * phase);
        Vec p;
        if (arrival) {
            // They frame the shoulders and leave the middle clear, so that his
            // head and the way he faces read on the first picture.
            const float x =
                std::copysign(.2F, side) + side * (.18F + .2F * life);
            const float y = .42F + height * (1.14F - .28F * side * side);
            p = feet + right * x + up * (y - .18F * phase);
            alpha *= life;
        } else {
            const auto &joints = burst.joints;
            p = joints.empty()
                    ? feet + right * (side * .35F) +
                          up * (.28F + 1.23F * height)
                    : vec(joints[size_t(i) * joints.size() / size_t(count)]) +
                          right * (side * .12F);
            p.y += phase * (.18F + height * .32F);
        }
        const Vec tip = up * (above * life);
        const float down = below * life;
        const Vec tail =
            up * -(burst.in_air ? down : std::clamp(p.y - feet.y, 0.F, down));
        const Vec nib = right * (std::max)(width * life, pixel);
        marks.stroke(p, tip, tail, nib, {.007F, .012F, .031F, alpha});
        // A narrow light edge keeps the ink legible against dark scenery.
        if (long_cut || i % 4 == 0) {
            const Vec edge = p + nib * std::copysign(.68F, side);
            const Vec line =
                right * (std::max)(pixel * 1.2F, width * life * .38F);
            marks.stroke(edge, tip, tail, line, {.74F, .82F, .94F, alpha});
            if (long_cut) {
                // A sharp glint runs along the edge as the stroke closes.
                marks.stroke(edge + tip * .28F, tip * .58F, tip * -.28F,
                             right * (std::max)(pixel, .18F * width * life),
                             {1, 1, 1, alpha});
            }
        }
    }
}
} // namespace

Point burst_middle(const Burst &burst)
{
    return {burst.feet[0], burst.feet[1] + burst_half_height, burst.feet[2]};
}

frame::Geometry burst_mesh(const Burst &burst, const Lens &lens)
{
    const int lasts = burst.arrival ? back_ink_steps : leave_ink_steps;
    if (burst.age < 0 || burst.age >= lasts) {
        return nullptr;
    }
    const auto &m = lens.view;
    const auto middle = burst_middle(burst);
    const float depth =
        middle[0] * m[2] + middle[1] * m[6] + middle[2] * m[10] + m[14];
    // Near the lens it would fill the screen.
    const float strength =
        ink_strength * std::clamp((depth - ink_near) * 2, 0.F, 1.F);
    const float level = std::hypot(m[0], m[8]);
    if (!(strength > 0) || !(level > 0)) {
        return nullptr;
    }
    Brush brush{.feet = vec(burst.feet),
                .right = {m[0] / level, 0, m[8] / level},
                .past = float(burst.age) / float(lasts),
                .strength = strength,
                .pixel = 2 * depth /
                         (float(lens.height) * (std::max)(lens.scale, 1.F))};
    // One diamond per joint and up to three per cut, including the glint.
    const auto count = burst.arrival ? arrival_cuts : departure_cuts;
    const auto diamonds = burst.joints.size() + 3 * size_t(count);
    brush.marks.vertices.reserve(5 * diamonds);
    brush.marks.indices.reserve(12 * diamonds);
    Noise noise(burst.arrival ? 109 : 73);
    pose(brush, burst);
    cuts(brush, burst, noise);
    return std::make_shared<const frame::MeshData>(
        std::move(brush.marks.vertices), std::move(brush.marks.indices));
}
} // namespace ngb::flash
