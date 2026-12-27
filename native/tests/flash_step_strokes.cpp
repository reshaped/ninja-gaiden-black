// The ink of Flash Step as a mesh. The pose and the lens are made up.
#include "flash_step/numbers.h"
#include "flash_step/strokes.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
using namespace ngb::flash;
using ngb::frame::Geometry;
using ngb::frame::Vertex;

// Feet, knees, hips, chest, hands and head of one who stands in a stride, away
// from the middle of the world.
constexpr Point feet{12, 3, -40};
std::vector<Point> stride()
{
    std::vector<Point> joints;
    for (const Point &p : std::initializer_list<Point>{{.2F, .08F, .3F},
                                                       {-.2F, .1F, -.35F},
                                                       {.15F, .5F, .2F},
                                                       {-.15F, .48F, -.15F},
                                                       {0, .95F, 0},
                                                       {0, 1.3F, .05F},
                                                       {.55F, 1.1F, .4F},
                                                       {-.45F, 1, -.3F},
                                                       {0, 1.65F, .1F}}) {
        joints.push_back({feet[0] + p[0], feet[1] + p[1], feet[2] + p[2]});
    }
    return joints;
}

// He stands this far ahead, in the middle of a picture with the game's height.
Lens lens(float ahead)
{
    Lens lens;
    lens.view[12] = -feet[0];
    lens.view[13] = -feet[1] - 1;
    lens.view[14] = ahead - feet[2];
    lens.scale = 1.8F;
    return lens;
}

const std::vector<Point> joints = stride();
int lasts(bool arrival)
{
    return arrival ? back_ink_steps : leave_ink_steps;
}
Burst burst(bool arrival, bool in_air, int age)
{
    return {arrival, in_air, age, feet,
            arrival ? std::span<const Point>{} : joints};
}

template <class T> bool same(const std::vector<T> &a, const std::vector<T> &b)
{
    return a.size() == b.size() &&
           !std::memcmp(a.data(), b.data(), a.size() * sizeof(T));
}

float strongest(const Geometry &mesh)
{
    float most = 0;
    for (const auto &v : mesh->vertices) {
        most = (std::max)(most, v.color[3]);
    }
    return most;
}

void check_kind(bool arrival, bool in_air)
{
    size_t vertices = 0, indices = 0;
    float reach = 0;
    const auto middle = burst_middle(burst(arrival, in_air, 0));
    for (int age = 0; age < lasts(arrival); ++age) {
        const auto mesh = burst_mesh(burst(arrival, in_air, age), lens(5));
        const auto again = burst_mesh(burst(arrival, in_air, age), lens(5));
        assert(mesh && strongest(mesh) > 0 &&
               same(mesh->vertices, again->vertices) &&
               same(mesh->indices, again->indices));
        vertices = (std::max)(vertices, mesh->vertices.size());
        indices = (std::max)(indices, mesh->indices.size());
        for (const auto &v : mesh->vertices) {
            reach =
                (std::max)(reach, std::hypot(v.x - middle[0], v.y - middle[1],
                                             v.z - middle[2]));
            assert(v.color[3] >= 0 && v.color[3] <= 1);
        }
    }
    const float first =
        strongest(burst_mesh(burst(arrival, in_air, 0), lens(5)));
    const float last = strongest(
        burst_mesh(burst(arrival, in_air, lasts(arrival) - 1), lens(5)));
    std::printf("%s %s, at most %zu vertices and %zu indices, %.2f metres "
                "around him, from %.2f down to %.2f\n",
                arrival ? "Arrival" : "Departure",
                in_air ? "in the air" : "on the ground", vertices, indices,
                reach, first, last);
    assert(vertices < 1000 && indices < 2500);
    assert(reach < burst_reach);
    // Nothing is there and then gone.
    assert(first > .9F * ink_strength && last < .15F * ink_strength);
    for (int age : {-1, lasts(arrival), lasts(arrival) + 1}) {
        assert(!burst_mesh(burst(arrival, in_air, age), lens(5)));
    }
}

// It starts in the pose that he left, with a mark on every joint.
void check_pose()
{
    const auto mesh = burst_mesh(burst(false, false, 0), lens(5));
    for (const auto &joint : joints) {
        assert(std::ranges::any_of(mesh->vertices, [&](const Vertex &v) {
            return v.color[3] > .9F * ink_strength &&
                   std::hypot(v.x - joint[0], v.y - joint[1], v.z - joint[2]) <
                       .001F;
        }));
    }
}

// The same strokes in the air and on the ground. The floor only clips their
// lower tips. Neither end of a step kicks anything up.
void check_floor()
{
    for (bool arrival : {false, true}) {
        for (int age = 0; age < lasts(arrival); ++age) {
            const auto ground = burst_mesh(burst(arrival, false, age), lens(5));
            const auto air = burst_mesh(burst(arrival, true, age), lens(5));
            assert(ground->vertices.size() == air->vertices.size());
            assert(ground->indices == air->indices);
            for (size_t i = 0; i < air->vertices.size(); ++i) {
                const auto &a = air->vertices[i];
                const auto &g = ground->vertices[i];
                assert(g.x == a.x && g.z == a.z && g.color == a.color);
                assert(std::fabs(g.y - (std::max)(feet[1], a.y)) < .001F);
            }
            if (!arrival && !age) {
                assert(std::ranges::min(air->vertices, {}, &Vertex::y).y <
                       feet[1] - .4F);
            }
        }
    }
}

// His return frames him without covering him or falling into a pool at his
// feet.
void check_clear_middle()
{
    for (int age = 0; age < lasts(true); ++age) {
        const auto mesh = burst_mesh(burst(true, false, age), lens(5));
        for (const auto &v : mesh->vertices) {
            assert(std::fabs(v.x - feet[0]) > .13F);
            assert(v.color[3] == 0 || v.y > feet[1] + .2F);
        }
    }
}

void check_lens()
{
    // At the lens there is none, and it grows clear before that.
    const auto far = strongest(burst_mesh(burst(false, false, 0), lens(5)));
    const auto near =
        strongest(burst_mesh(burst(false, false, 0), lens(ink_near + .25F)));
    assert(near > .4F * far && near < .6F * far);
    for (float ahead : {ink_near, 0.F, -5.F}) {
        assert(!burst_mesh(burst(false, false, 0), lens(ahead)));
    }
    // From afar no cut is narrower than a pixel. The last vertex of a stroke
    // and the one two before it are its two sides.
    const auto distant = lens(60);
    const auto mesh = burst_mesh(burst(true, false, 0), distant);
    const float pixel = 2 * 60 / (float(distant.height) * distant.scale);
    const auto &v = mesh->vertices;
    assert(v.size() % 5 == 0);
    for (size_t i = v.size() - 5 * size_t(arrival_cuts); i < v.size(); i += 5) {
        assert(std::fabs(v[i + 2].x - v[i + 4].x) > 1.99F * pixel);
    }
}
} // namespace

int main()
{
    for (bool arrival : {false, true}) {
        for (bool in_air : {false, true}) {
            check_kind(arrival, in_air);
        }
    }
    check_pose();
    check_floor();
    check_clear_middle();
    check_lens();
}
