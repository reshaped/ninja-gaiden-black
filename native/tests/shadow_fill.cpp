// Fill the triangles of a shadow buffer's pass by hand, to compare with what
// Metal left in the image. The places come from the matrix that the game's own
// receivers use, so this shares neither the projection nor its offsets with the
// picture.
#include "disc_picture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace
{
constexpr double farthest = 0xffffff; // the greatest depth of 24 bits

struct Point {
    double x, y, z;
    double rounding; // of the depth, by the matrix's 32-bit numbers
};

// Where the receivers' matrix puts a point of the world, with the center of
// texel n at n + 0.5 and the depth in steps.
Point look_up(const std::array<double, 4> &world,
              const ngb::frame::Matrix &texels)
{
    std::array<double, 4> p{}, sizes{};
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            const double term = world[j] * texels[4 * j + i];
            p[i] += term;
            sizes[i] += std::abs(term);
        }
    }
    if (p[3] <= 0) {
        throw std::runtime_error("caster behind its light");
    }
    const double z = p[2] / p[3];
    return {p[0] / p[3], p[1] / p[3], z,
            (sizes[2] + std::abs(z) * sizes[3]) / p[3] * 0x1p-24};
}
} // namespace

ShadowReport check_shadow(const ShadowPass &shadow,
                          std::span<const float> depths)
{
    const auto &pass = *shadow.pass;
    const unsigned width = pass.width(), height = pass.height();
    if (depths.size() != size_t(width) * height || pass.draws().empty()) {
        throw std::runtime_error("empty shadow buffer");
    }
    // A texel center this near an edge may fall on either side of it. The chip
    // and Metal both round corners, each to its own fraction of a pixel.
    constexpr double rim = 1.0 / 64;
    // How far Metal's rounding moves a corner. The disc's thinnest triangles
    // agree with this much.
    constexpr double moved = 1.0 / 256;
    // The least and the most that may lie at a texel.
    struct Bounds {
        double least = farthest, most = farthest;
    };
    std::vector<Bounds> bounds(depths.size());
    ShadowReport report;
    for (const auto &draw : pass.draws()) {
        const auto &state = draw.state;
        // caster_shadow_draw and focus_shadow_target_begin set these.
        if (state.depth_offset.steps != 0 || state.depth_offset.slopes != 1 ||
            !state.depth_test || !state.depth_write) {
            throw std::runtime_error("shadow caster with other states");
        }
        std::vector<Point> points;
        for (const auto &v : draw.vertices) {
            std::array<double, 4> world{};
            const double p[]{v.x, v.y, v.z, 1};
            for (unsigned i = 0; i < 4; ++i) {
                for (unsigned j = 0; j < 4; ++j) {
                    world[i] += p[j] * state.world[4 * j + i];
                }
            }
            points.push_back(look_up(world, shadow.texels));
        }
        for (size_t n = 2; n < draw.indices.size(); ++n) {
            const auto &a = points[draw.indices[n - 2]];
            const auto &b = points[draw.indices[n - 1]];
            const auto &c = points[draw.indices[n]];
            const double area =
                (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
            if (area == 0) {
                continue;
            }
            ++report.triangles;
            // What the plane gains from one texel to the next.
            const double across =
                ((b.z - a.z) * (c.y - a.y) - (c.z - a.z) * (b.y - a.y)) / area;
            const double down =
                ((b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z)) / area;
            const double slope = std::max(std::abs(across), std::abs(down));
            // Rounded corners also tilt the plane, the more so the thinner the
            // triangle is, and the pass adds the slope to the depth.
            const double thickness =
                std::abs(area) / std::max({std::hypot(b.x - a.x, b.y - a.y),
                                           std::hypot(c.x - b.x, c.y - b.y),
                                           std::hypot(a.x - c.x, a.y - c.y)});
            const double tilt =
                std::hypot(across, down) * 2 * moved / thickness;
            // They move the plane by no more than this. Each triangle needs its
            // own, since a steep one can show beside a flat one.
            const double slack = 1 + slope * 2 * rim + tilt +
                                 std::max({a.rounding, b.rounding, c.rounding});
            const auto range = [](double p, double q, double r, unsigned end) {
                const double low = std::min({p, q, r}) - 1;
                const double high = std::max({p, q, r}) + 1;
                return std::pair{unsigned(std::clamp(low, 0.0, double(end))),
                                 unsigned(std::clamp(high, 0.0, double(end)))};
            };
            const auto [left, right] = range(a.x, b.x, c.x, width);
            const auto [top, bottom] = range(a.y, b.y, c.y, height);
            for (unsigned y = top; y < bottom; ++y) {
                for (unsigned x = left; x < right; ++x) {
                    const double px = x + 0.5, py = y + 0.5;
                    // How far inside the nearest edge the center lies.
                    double inside = INFINITY;
                    const Point *corners[]{&a, &b, &c, &a};
                    for (unsigned i = 0; i < 3; ++i) {
                        const auto &p = *corners[i], &q = *corners[i + 1];
                        const double ex = q.x - p.x, ey = q.y - p.y;
                        const double length = std::hypot(ex, ey);
                        const double away = ex * (py - p.y) - ey * (px - p.x);
                        inside =
                            std::min(inside, length ? std::copysign(1, area) *
                                                          away / length
                                                    : 0);
                    }
                    const double z =
                        a.z + across * (px - a.x) + down * (py - a.y);
                    if (inside < -rim || z < -slope * rim ||
                        z > farthest + slope * rim) {
                        continue;
                    }
                    auto &at = bounds[size_t(y) * width + x];
                    const double stored = std::min(z + slope, farthest);
                    at.least = std::min(at.least, stored - slack);
                    if (inside > rim && z > slope * rim &&
                        z < farthest - slope * rim) {
                        at.most = std::min(at.most, stored + slack);
                    }
                }
            }
        }
    }
    for (size_t i = 0; i < depths.size(); ++i) {
        const auto &at = bounds[i];
        const double stored = std::nearbyint(depths[i] * farthest);
        report.covered += stored < farthest;
        report.nearest = std::min(report.nearest, stored);
        if (stored < farthest) {
            report.deepest = std::max(report.deepest, stored);
        }
        const double off = std::max(at.least - stored, stored - at.most);
        report.wrong += off > 0;
        report.worst = std::max(report.worst, off);
        report.loose += at.most - at.least > 0x10000;
    }
    return report;
}
