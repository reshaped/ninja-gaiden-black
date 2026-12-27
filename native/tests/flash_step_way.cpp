// Where Flash Step may land. The ground is made up, and so are the areas and
// the fighters. The disc's own are asked in flash_step_fight.
#include "flash_step/numbers.h"
#include "flash_step/way.h"
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <iterator>
#include <vector>

using namespace ngb::flash;

namespace
{
using Test = std::function<bool(const Place &)>;

// A flat floor without end, until a check puts something on it.
struct MadeUp final : Ground {
    std::function<float(const Place &)> height = [](const Place &) {
        return 0.F;
    };
    // Another floor over or under that one, where there is any.
    std::function<std::optional<float>(const Place &)> second =
        [](const Place &) { return std::optional<float>(); };
    Test hole = never, solid = never, wet_floor = never;
    float sheet = 100; // a wall as thin as paper at this z, seen from below it
    float fence = 100; // the same, at this x
    bool known = true;
    std::vector<Test> watched;
    std::vector<Place> fighters;
    // Each question takes from it what it costs on the disc's floors while he
    // stands on one. Or charge one family at a time, once for each question, to
    // put a refusal at an exact query.
    enum class Charge { all, floors, footing, walls, bodies };
    Charge charge = Charge::all;
    ProbeBudget budget{probes_most};

    // Whether the question is answered. After one that was not, nobody may ask
    // another.
    bool take(Charge family, int cost)
    {
        assert(!budget.exhausted);
        if (charge != Charge::all) {
            return charge != family || budget.take();
        }
        while (cost > 0 && budget.take()) {
            --cost;
        }
        return !cost;
    }

    static bool never(const Place &)
    {
        return false;
    }
    // Of the two floors the one that is nearer to this height.
    float near(const Place &at) const
    {
        const float y = height(at);
        const auto other = second(at);
        return other && std::fabs(*other - at.y) < std::fabs(y - at.y) ? *other
                                                                       : y;
    }
    std::optional<float> floor(const Place &at) override
    {
        if (!take(Charge::floors, 1)) {
            return {};
        }
        const float y = near(at);
        // The game's column is as wide as he is, so it bridges a gap.
        const bool stands =
            !hole({at.x - .2F, y, at.z}) || !hole({at.x + .2F, y, at.z}) ||
            !hole({at.x, y, at.z - .2F}) || !hole({at.x, y, at.z + .2F});
        return stands && std::fabs(y - at.y) <= floor_step ? std::optional(y)
                                                           : std::nullopt;
    }
    bool footing(const Place &at) override
    {
        return take(Charge::footing, 1) && !hole({at.x, near(at), at.z}) &&
               std::fabs(near(at) - at.y) <= floor_step;
    }
    bool open(const Place &feet) override
    {
        return take(Charge::bodies, 2 * int(std::size(body_heights))) &&
               !holds(feet);
    }
    // Whether something solid is in his body with its feet here.
    bool holds(const Place &feet) const
    {
        for (float up = 0; up < body_tall; up += .1F) {
            if (solid({feet.x, feet.y + up, feet.z})) {
                return true;
            }
        }
        return false;
    }
    bool wall(const Place &from, const Place &to, bool inside) override
    {
        if (!take(Charge::walls, int(std::size(body_heights)))) {
            // Even a false answer here must never admit the landing.
            return false;
        }
        for (int i = 1; !inside && i < 10; ++i) {
            const float part = float(i) / 10;
            if (holds({from.x + (to.x - from.x) * part, to.y,
                       from.z + (to.z - from.z) * part})) {
                return true;
            }
        }
        return (from.x < fence) != (to.x < fence) ||
               (from.z < sheet && to.z >= sheet) ||
               (!inside && from.z >= sheet && to.z < sheet);
    }
    bool forbidden(const Place &feet) override
    {
        assert(!budget.exhausted);
        return wet_floor(feet) || water(feet);
    }
    std::optional<int> areas() override
    {
        return known ? std::optional(int(watched.size())) : std::nullopt;
    }
    bool in_area(int area, const Place &feet) override
    {
        assert(!budget.exhausted);
        return watched[area](feet);
    }
    float clearance(const Place &feet) override
    {
        assert(!budget.exhausted);
        float least = 100;
        for (const auto &at : fighters) {
            if (std::fabs(at.y - feet.y) <= foe_height) {
                least =
                    std::fmin(least, std::hypot(at.x - feet.x, at.z - feet.z));
            }
        }
        return least;
    }
    bool spent() override
    {
        return budget.exhausted;
    }
    bool jumps_spent() override
    {
        return budget.exhausted || budget.jumps_spent();
    }
    float feet() override
    {
        return start_height;
    }
    int floors(const Place &at, float low, float high,
               float (&found)[floors_most]) override
    {
        const float y = height(at);
        const float other = second(at).value_or(y);
        int count = 0;
        // One for each floor, and one that finds no more.
        bool more = take(Charge::floors, 1);
        for (const float each : {std::fmax(y, other), std::fmin(y, other)}) {
            if (more && each >= low && each <= high &&
                !hole({at.x, each, at.z}) && (!count || found[0] != each)) {
                found[count++] = each;
                more = take(Charge::floors, 1);
            }
        }
        return count;
    }
    std::optional<float> floor_after_jump(const Place &at) override
    {
        return floor(at);
    }
    // Whether something is in a body with its feet here. A floor is, if it
    // runs through him.
    bool open_in_air(const Place &feet) override
    {
        return take(Charge::bodies, 2 * int(std::size(body_heights))) &&
               !blocked(feet);
    }
    bool blocked(const Place &feet) const
    {
        const auto over = [&](std::optional<float> y) {
            return y && *y > feet.y + .1F && *y < feet.y + body_tall;
        };
        // The first floor has a cliff under each edge of it.
        return holds(feet) || height(feet) > feet.y + .1F || over(second(feet));
    }
    bool wall_in_air(const Place &from, const Place &to) override
    {
        if (!take(Charge::walls, int(std::size(body_heights)))) {
            return false; // As in wall.
        }
        for (int i = 1; i < 10; ++i) {
            const float part = float(i) / 10;
            if (blocked({from.x + (to.x - from.x) * part, from.y,
                         from.z + (to.z - from.z) * part})) {
                return true;
            }
        }
        return (from.x < fence) != (to.x < fence) ||
               (from.z < sheet) != (to.z < sheet);
    }
    bool shaft(const Place &feet, float top) override
    {
        if (!take(Charge::bodies, 1 + 2 * int((top - feet.y) / body_gap) +
                                      2 * int(std::size(body_heights)))) {
            return false;
        }
        for (Place at = feet; at.y < top; at.y += .1F) {
            if (blocked(at)) {
                return false;
            }
        }
        return !blocked({feet.x, top, feet.z});
    }
    bool wet(const Place &at) override
    {
        assert(!budget.exhausted);
        return water(at);
    }
    float start_height = 0; // of his feet
    Test water = never; // under a way through the air
    static constexpr float body_tall = 1.8F;
};

constexpr Place start{0, 0, 0};
constexpr Way north{0, 1};

Test between(float low, float high)
{
    return [=](const Place &at) { return at.z > low && at.z < high; };
}

bool crosses(MadeUp &ground, Place &to)
{
    return way_crosses(ground, start, to);
}

// Whether there is a place, and it is not the one where he is.
bool goes(const std::optional<Landing> &landing)
{
    assert(landing);
    assert(!landing->in_place() ||
           (!landing->at_foe() && landing->at.x == start.x &&
            landing->at.y == start.y && landing->at.z == start.z));
    return !landing->in_place();
}

// How far he gets to the north, or 0 if he stays.
float ahead(MadeUp &ground)
{
    ground.budget = {probes_most};
    const auto landing = way_find(ground, start, north, {}, Fallback::none);
    if (!goes(landing)) {
        return 0;
    }
    assert(!landing->at_foe() && landing->facing.z == 1 &&
           std::fabs(landing->at.x) < .001F);
    return landing->at.z;
}

// Whether he keeps to his side of a line that is too close for a step ahead. He
// can go along it.
bool keeps_before(MadeUp &ground, float line)
{
    ground.budget = {probes_most};
    const auto landing = way_find(ground, start, north, {}, Fallback::none);
    return !goes(landing) ||
           (landing->at.z < line && std::fabs(landing->at.x) > .5F);
}

void check_crossing()
{
    MadeUp ground;
    assert(ahead(ground) == most_ahead);
    // Dry where he leaves and where he would land, and wet between.
    ground.wet_floor = between(1, 2);
    float got = ahead(ground);
    assert(got > 0 && got <= 1);
    ground.wet_floor = between(.3F, .6F);
    assert(keeps_before(ground, .3F));
    ground.wet_floor = MadeUp::never;
    ground.solid = between(2, 2.4F);
    got = ahead(ground);
    assert(got > 1.5F && got <= 2);
    ground.solid = MadeUp::never;
    // Between two samples, so that no body touches it.
    for (ground.sheet = .8F; ground.sheet < most_ahead; ground.sheet += .01F) {
        got = ahead(ground);
        assert(got < ground.sheet);
    }
    ground.sheet = 100;
    // A pit that he cannot jump across.
    ground.hole = between(1.5F, 9);
    got = ahead(ground);
    assert(got > 0 && got <= 1.5F - footing_step * footing_rings);
    ground.hole = MadeUp::never;
    // Where he is he can stay.
    Place here = start;
    assert(crosses(ground, here));
    // The search stops when it has asked enough.
    ground.budget = {3};
    assert(!goes(way_find(ground, start, north, {}, Fallback::none)));
}

void check_floors()
{
    MadeUp ground;
    // Stairs up, and over a crest and down again.
    ground.height = [](const Place &at) {
        return .2F * std::floor(std::fmax(at.z, 0.F) / .3F);
    };
    assert(ahead(ground) == most_ahead);
    ground.height = [](const Place &at) {
        return 1 - std::fabs(1 - std::fmin(std::fmax(at.z, 0.F), 2.F));
    };
    assert(ahead(ground) == most_ahead);
    // A ledge that is too high to step up, and one too high to step down. On
    // foot he gets no farther.
    for (float ledge : {.5F, -.5F}) {
        ground.height = [=](const Place &at) { return at.z > 2 ? ledge : 0; };
        for (Place to{0, 0, .8F}; to.z < 3; to = {0, 0, to.z + .1F}) {
            ground.budget = {probes_most};
            assert(crosses(ground, to) ==
                   (to.z <= 2 - footing_step * footing_rings + .01F));
        }
    }
}

// A slot under the place where he would stand, turned any way and off centre.
void check_slots()
{
    for (float turn = 0; turn < 3.14F; turn += .05F) {
        for (float off = -.15F; off <= .15F; off += .01F) {
            MadeUp ground;
            ground.hole = [=](const Place &at) {
                const float across =
                    (at.z - 2) * std::cos(turn) - at.x * std::sin(turn) - off;
                return std::fabs(across) < .1F;
            };
            Place to{0, 0, 2};
            const bool lands = crosses(ground, to);
            assert(!lands);
        }
    }
    // One that ends inside his feet, between two of eight directions.
    MadeUp ground;
    ground.hole = [](const Place &at) {
        return at.x > .1F && std::fabs(at.z - 2 - at.x * .4F) < .1F;
    };
    Place to{0, 0, 2};
    bool lands = crosses(ground, to);
    assert(!lands);
    // He can stand across a crack as thin as a blade.
    ground.hole = [](const Place &at) {
        return std::fabs(at.z - 2.06F) < .01F;
    };
    lands = crosses(ground, to);
    assert(lands);
}

void check_areas()
{
    MadeUp ground;
    ground.watched = {between(1, 2)};
    float got = ahead(ground);
    assert(got > 1 && got < 2); // Inside is as if he had walked in.
    ground.watched = {between(-1, 1.5F)};
    assert(ahead(ground) == most_ahead);
    // The second counts as much as the first.
    ground.watched = {between(-1, 1.5F), between(.2F, .6F)};
    assert(keeps_before(ground, .6F));
    // A pit behind an area leaves the places before the area.
    ground.watched = {between(2, 2.1F)};
    ground.hole = between(2.3F, 9);
    got = ahead(ground);
    assert(got > 1.7F && got <= 2);
    // An area in two parts, with places between them, and no way past it.
    ground.solid = [](const Place &at) { return std::fabs(at.x) > .3F; };
    ground.watched = {[](const Place &at) {
        return between(1, 1.1F)(at) || between(2.41F, 2.5F)(at);
    }};
    ground.hole = between(2.8F, 9);
    got = ahead(ground);
    assert(got > .7F && got <= 1);
    ground.hole = ground.solid = MadeUp::never;
    // Only its corner lies across the way, wherever the samples are.
    for (float low = .1F; low < .58F; low += .01F) {
        ground.watched = {between(low, low + .06F)};
        assert(keeps_before(ground, low + .06F));
        ground.watched.clear();
        ground.wet_floor = between(low, low + .06F);
        assert(keeps_before(ground, low));
        ground.wet_floor = MadeUp::never;
    }
    // So many that it cannot keep count of them.
    ground.watched.assign(areas_most, MadeUp::never);
    assert(ahead(ground) == most_ahead);
    // Then he may not even leave.
    const Target target{{0, 0, 3}, north, .5F};
    const auto refuses = [&] {
        for (const auto fallback : {Fallback::none, Fallback::nearby}) {
            ground.budget = {probes_most};
            if (way_find(ground, start, north, {}, fallback) ||
                way_find(ground, start, north, {target}, fallback)) {
                return false;
            }
        }
        return true;
    };
    ground.watched.push_back(MadeUp::never);
    assert(refuses());
    ground.watched.clear();
    ground.known = false;
    assert(refuses());
    ground.known = true;
    assert(!refuses());
}

void check_opponents()
{
    MadeUp ground;
    const Target target{{0, 0, 3}, {0, 1}, .5F};
    ground.fighters = {target.at};
    auto landing = way_find(ground, start, north, {target}, Fallback::none);
    assert(landing && landing->at_foe() && landing->facing.z == -1 &&
           std::fabs(landing->at.z - 4.27F) < .001F);
    // His back to a wall: closer, and then to a side.
    ground.solid = between(4.1F, 9);
    landing = way_find(ground, start, north, {target}, Fallback::none);
    assert(landing && landing->at_foe() &&
           std::fabs(landing->at.z - 3.99F) < .001F);
    ground.solid = between(3.95F, 9);
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {target}, Fallback::none);
    assert(landing && landing->at_foe() && landing->at.z < 3.95F &&
           std::fabs(landing->at.x) > .3F);
    // He looks at the opponent from there too.
    const float x = target.at.x - landing->at.x,
                z = target.at.z - landing->at.z;
    assert((x * landing->facing.x + z * landing->facing.z) / std::hypot(x, z) >
           .999F);
    // Another fighter stands there.
    ground.solid = MadeUp::never;
    ground.fighters.push_back({0, 0, 4.2F});
    landing = way_find(ground, start, north, {target}, Fallback::none);
    assert(landing && landing->at_foe() && std::fabs(landing->at.x) > .3F);
    // He stands on the other side of a fence, close to it.
    ground.fighters.pop_back();
    ground.fence = -.2F;
    ground.budget = {probes_most};
    landing = way_find(ground, start, {-1, 0}, {{{-.4F, 0, 2}, {1, 0}, .5F}},
                       Fallback::none);
    assert(!goes(landing));
    ground.fence = 100;
    // A wall behind which no place is left. The way up to it is free, but he
    // does not leave for less than the opponent.
    ground.sheet = 2.5F;
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {target}, Fallback::none);
    assert(!goes(landing));
}

// The place that he takes at an opponent, or none.
std::optional<Place> beside(MadeUp &ground, const Target &target)
{
    ground.budget = {probes_most};
    const auto landing =
        way_find(ground, start, north, {target}, Fallback::none);
    if (!goes(landing)) {
        return {};
    }
    assert(landing->at_foe() && landing->floor == landing->at.y);
    return landing->at;
}

// Up to an opponent and around him, on ways that he could walk.
void check_around()
{
    MadeUp ground;
    const auto box = [](float west, float east, float south, float north) {
        return [=](const Place &at) {
            return at.x > west && at.x < east && at.z > south && at.z < north;
        };
    };
    const Target away{{0, 0, 3}, {0, 1}, .5F}, aside{{0, 0, 3}, {1, 0}, .5F};
    // A pillar on the straight way behind him, and none on the way to him.
    ground.solid = box(.4F, .8F, 1, 2);
    auto at = beside(ground, aside);
    assert(at && std::fabs(at->x - 1.27F) < .001F &&
           std::fabs(at->z - 3) < .001F);
    // One on the way to him. Straight ways still pass it to either side.
    ground.solid = box(-.2F, .2F, 1.8F, 2);
    at = beside(ground, away);
    assert(at && at->z > 3);
    // His back so close to a wall, or to a ledge, that only his sides are free.
    for (const bool wall : {true, false}) {
        ground.solid = ground.hole = MadeUp::never;
        (wall ? ground.solid : ground.hole) = between(3.3F, 9);
        at = beside(ground, away);
        assert(at && std::fabs(std::fabs(at->x) - 1.27F) < .001F &&
               std::fabs(at->z - 3) < .001F);
    }
    // And in a corridor, so that only his front is.
    ground.hole = MadeUp::never;
    ground.solid = [](const Place &at) {
        return std::fabs(at.x) > .3F || at.z > 3.3F;
    };
    at = beside(ground, away);
    assert(at && std::fabs(at->x) < .001F && at->z > .7F && at->z < 3);
    // There he would be hardly farther than he is now.
    at = beside(ground, {{0, 0, 1.7F}, {0, 1}, .5F});
    assert(at && at->z > .7F);
    ground.solid = [](const Place &at) {
        return std::fabs(at.x) > .3F || at.z > 1.8F;
    };
    at = beside(ground, {{0, 0, 1.5F}, {0, 1}, .5F});
    assert(!at);
    ground.solid = MadeUp::never;
    // On stairs each place has its own height.
    ground.height = [](const Place &at) {
        return .2F * std::floor(std::fmax(at.z, 0.F) / .3F);
    };
    const Target on_stairs{
        {0, ground.height(away.at), 3}, away.back, away.reach};
    at = beside(ground, on_stairs);
    assert(at && at->z > 4 && at->y == ground.height(*at));
    // Someone who is far below them does not take it.
    ground.fighters = {{0, 0, 4.27F}};
    at = beside(ground, on_stairs);
    assert(at && std::fabs(at->z - 4.27F) < .001F && std::fabs(at->x) < .001F);
    // Someone does who stands there, far above the opponent on a steep slope.
    ground.height = [](const Place &at) { return .8F * at.z; };
    ground.fighters = {{0, .8F * 4.27F, 4.27F}};
    at = beside(ground, {{0, 2.4F, 3}, away.back, away.reach});
    assert(at && ground.clearance(*at) >= personal);
}

// An area that an event watches, near an opponent.
void check_area_around()
{
    MadeUp ground;
    const Target target{{0, 0, 3}, {0, 1}, .5F};
    // Between the two, wherever the samples are. No place is worth it.
    for (float low = .1F; low < 2; low += .07F) {
        ground.watched = {between(low, low + .06F)};
        const auto at = beside(ground, target);
        assert(!at);
    }
    // Behind the opponent, so that only the last part of the way would cross
    // it. He stays on this side.
    ground.watched = {between(3.7F, 3.8F)};
    auto at = beside(ground, target);
    assert(at && at->z < 3.7F);
    // Around the place behind him, and around the two of them. He walks in.
    for (const float low : {3.9F, 2.9F, 1.F}) {
        ground.watched = {between(low, 9)};
        at = beside(ground, target);
        assert(at && std::fabs(at->z - 4.27F) < .001F);
    }
    // He comes from inside of it, and has to go around the opponent.
    ground.watched = {between(-1, 2)};
    ground.solid = [](const Place &at) {
        return at.x > .4F && at.x < .8F && at.z > 1 && at.z < 2;
    };
    at = beside(ground, {target.at, {1, 0}, target.reach});
    assert(at && std::fabs(at->x - 1.27F) < .001F);
    ground.solid = MadeUp::never;
    // The first of two does not hide the second.
    ground.watched = {between(-1, 2), between(2.2F, 2.3F)};
    at = beside(ground, target);
    assert(!at);
}

// A closed door as thin as paper, with an opponent on its other side.
void check_door()
{
    MadeUp ground;
    for (float far = .1F; far < 1.5F; far += .1F) {
        ground.sheet = 3 - far;
        for (const float back : {1.F, -1.F}) {
            const auto at = beside(ground, {{0, 0, 3}, {0, back}, .5F});
            assert(!at);
        }
    }
}

// A place is never one that the last question of too many gave, and the search
// asks nothing after that one.
void check_budget()
{
    MadeUp ground;
    ground.fighters = {{0, 0, 3}};
    ground.watched = {between(-1, 2)};
    const Target target{{0, 0, 3}, {0, 1}, .5F};
    const struct {
        std::vector<Target> opponents;
        Test solid;
    } cases[] = {{{target}, between(3.3F, 9)},
                 {{}, between(3.3F, 9)},
                 // He has to get out of something first.
                 {{}, between(-1, .3F)}};
    for (const auto &[opponents, solid] : cases) {
        ground.solid = solid;
        int found = 0;
        for (int probes = 0; probes < probes_most; ++probes) {
            ground.budget = {probes};
            const auto landing =
                way_find(ground, start, north, opponents,
                         opponents.empty() ? Fallback::nearby : Fallback::none);
            assert(ground.budget.used <= probes);
            if (goes(landing)) {
                assert(!ground.spent());
                ++found;
            }
        }
        assert(found > 0 && found < probes_most);
    }
}

// The last floor, footing point, body and wall query can each be the
// first one refused. A shorter plan may not follow an incomplete one.
void check_refused_query()
{
    const Target foe{{0, 0, 3}, {0, 1}, .5F};
    const auto steps = [](float way) {
        return int(std::ceil(way / sample_step));
    };
    // Up to him, on behind him, and one between the two.
    const int walls = steps(foe.at.z) + steps(foe.reach + behind_gaps[0]) + 1;
    const struct {
        MadeUp::Charge charge;
        int required;
        std::vector<Target> opponents;
    } cases[] = {{MadeUp::Charge::floors, steps(most_ahead), {}},
                 {MadeUp::Charge::bodies, steps(most_ahead) + 1, {}},
                 {MadeUp::Charge::footing, 1 + 8 * footing_rings, {}},
                 {MadeUp::Charge::walls, walls, {foe}}};
    for (const auto &[charge, required, opponents] : cases) {
        MadeUp ground;
        ground.charge = charge;
        ground.budget = {required - 1};
        assert(
            !goes(way_find(ground, start, north, opponents, Fallback::nearby)));
        assert(ground.spent() && ground.budget.used == required - 1);
        ground.budget = {required};
        const auto landing =
            way_find(ground, start, north, opponents, Fallback::none);
        assert(goes(landing) && landing->at_foe() == !opponents.empty());
        assert(!ground.spent() && ground.budget.used == required);
    }
}

// At the foot of a slope or at its top, where nobody is level with him as he
// leaves.
void check_slope()
{
    for (float rise : {-.8F, .8F}) {
        MadeUp ground;
        ground.height = [=](const Place &at) { return rise * at.z; };
        assert(ahead(ground) == most_ahead);
        ground.fighters = {{0, rise * most_ahead, most_ahead}};
        const float got = ahead(ground);
        assert(got > most_ahead - 1 && got <= most_ahead - personal);
    }
}

// A wall flip has one landing. A clear spot beside it does not count.
void check_below()
{
    MadeUp ground;
    ground.start_height = 3;
    const auto drop = [&] {
        ground.budget = {probes_most};
        return way_below(ground, start, north);
    };
    const auto landing = drop();
    assert(landing && landing->kind == LandingKind::below && landing->grounded);
    assert(landing->at.x == start.x && landing->at.z == start.z &&
           landing->at.y == 0 && landing->facing.z == north.z);
    ground.fighters.push_back(start);
    assert(!drop());
    ground.fighters.clear();
    ground.solid = [](const Place &p) { return p.y > 2 && p.y < 2.5F; };
    assert(!drop());
    ground.solid = MadeUp::never;
    ground.hole = between(.1F, .3F);
    assert(!drop());
    ground.hole = MadeUp::never;
    ground.wet_floor = between(-.1F, .1F);
    assert(!drop());
    ground.wet_floor = MadeUp::never;
    ground.start_height = drop_most + .1F;
    assert(!drop());
    ground.start_height = drop_most;
    assert(drop());
    ground.known = false;
    assert(!drop());
}

// Aim into a wall, obliquely into it and deliberately along it.
void check_wall()
{
    MadeUp ground;
    ground.solid = between(.55F, 9);
    const auto aim = [&](Way way) {
        ground.budget = {probes_most};
        return way_find(ground, start, way, {}, Fallback::none);
    };
    assert(!goes(aim(north)));
    assert(!goes(aim({.6F, .8F})));
    const auto along = aim({1, 0});
    assert(goes(along) && along->at.z == 0 &&
           std::fabs(along->at.x - most_ahead) < .001F);
    ground.solid = between(2.F, 9);
    const auto short_step = aim(north);
    assert(goes(short_step) && short_step->at.x == 0 &&
           short_step->at.z >= least_ahead && short_step->at.z < 2);
    ground.solid = [](const Place &at) {
        return at.z > .4F || std::fabs(at.x) > .4F;
    };
    assert(!goes(aim(north)));
}

// What he gets without an opponent, on the way north.
std::optional<Landing> next(MadeUp &ground)
{
    ground.budget = {probes_most};
    const auto landing = way_find(ground, start, north, {}, Fallback::none);
    if (!goes(landing)) {
        return {};
    }
    assert(landing->facing.z == 1 && !landing->at_foe());
    assert(!landing->by_jump() ||
           (landing->grounded && landing->floor == landing->at.y));
    return landing;
}

// A cliff to the north, with a floor on top of it.
std::function<float(const Place &)> cliff(float at_z, float rise)
{
    return [=](const Place &at) { return at.z > at_z ? rise : 0; };
}

void check_ledge()
{
    // Up to the height that he can climb to, he wants to be on it.
    for (float rise = .4F; rise < ledge_catch; rise += .1F) {
        MadeUp ground;
        ground.height = cliff(1.2F, rise);
        const auto landing = next(ground);
        assert(landing && landing->by_jump() && landing->at.y == rise &&
               std::fabs(landing->at.x) < .001F && landing->at.z > 1.4F);
    }
    MadeUp ground;
    ground.height = cliff(1.2F, ledge_catch + .1F);
    auto landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z < 1.2F);
    // A grate stands on its edge, all the way up.
    ground.height = cliff(1.2F, 1);
    ground.sheet = 1.25F;
    landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z < 1.2F);
    ground.sheet = 100;
    // The room is too low up there, and then only where he would leave.
    for (const float to_z : {100.F, .5F}) {
        ground.solid = [=](const Place &at) {
            return at.y > 2.2F && at.z < to_z;
        };
        landing = next(ground);
        assert(landing && !landing->by_jump() && landing->at.z < 1.2F);
    }
    // He needs no more room than his body takes up there.
    for (const float rise : {.4F, .6F, 1.2F, 1.6F}) {
        ground.height = cliff(1.2F, rise);
        for (const float room :
             {MadeUp::body_tall - .1F, MadeUp::body_tall + .1F}) {
            ground.solid = [=](const Place &at) { return at.y > rise + room; };
            landing = next(ground);
            assert(landing && landing->by_jump() == (room > MadeUp::body_tall));
        }
    }
    ground.height = cliff(1.2F, 1);
    ground.solid = MadeUp::never;
    // Somebody fills it.
    for (float z = 1; z < 6; z += .3F) {
        ground.fighters.push_back({0, 1, z});
    }
    landing = next(ground);
    assert(!landing || !landing->by_jump() || std::fabs(landing->at.x) > .3F);
    ground.fighters.clear();
    // Out of a jump he can be higher than it already.
    for (const float height : {.6F, 1.3F}) {
        ground.start_height = height;
        landing = next(ground);
        assert(landing && landing->by_jump() && landing->at.y == 1);
    }
    // One as high as he can climb is near enough only up to the top of a jump.
    ground.start_height = 0;
    for (const float edge : {2.F, jump_across / 2 - .1F}) {
        ground.height = cliff(edge, ledge_catch - .1F);
        landing = next(ground);
        assert(landing && landing->by_jump() == (edge == 2));
    }
    // One that is narrow. He does not pass it by for the floor behind it.
    ground.start_height = 0;
    ground.height = [](const Place &at) {
        return at.z > 1.2F && at.z < 2.4F ? 1.F : 0.F;
    };
    landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.y == 1);
    // On one that is too narrow he cannot stand.
    ground.height = [](const Place &at) {
        return at.z > 1.2F && at.z < 1.5F ? 1.F : 0.F;
    };
    landing = next(ground);
    assert(landing && landing->by_jump() && !landing->at.y &&
           landing->at.z > 1.5F);
}

// Looking at jumps never costs him a walk. He finds it with fewer questions
// than it takes to look at every jump, and with any more too.
void check_jumps_leave_walks()
{
    MadeUp ground;
    ground.height = cliff(1.6F, 1);
    ground.sheet = 1.62F;
    ground.budget = {1000000};
    assert(goes(way_find(ground, start, north, {}, Fallback::none)));
    const int all = ground.budget.used;
    int enough = 0;
    for (int probes = 1; probes <= all; ++probes) {
        ground.budget = {probes};
        const auto landing = way_find(ground, start, north, {}, Fallback::none);
        assert(!landing->by_jump() && (goes(landing) || !enough));
        if (!enough && goes(landing)) {
            enough = probes;
        }
    }
    std::printf("A walk took %d questions, and every jump too %d\n", enough,
                all);
    assert(enough && enough < all);
}

// A slope on top of a cliff, with a grate across it. Each place behind the
// grate has another height, and a way over at each of them would cost half as
// much again.
void check_high_slope()
{
    MadeUp ground;
    ground.height = [](const Place &at) {
        return at.z > 1.2F ? .6F + .3F * (at.z - 1.2F) : 0;
    };
    ground.sheet = 2.6F;
    const auto landing = next(ground);
    assert(ground.budget.used < 1500);
    assert(landing && landing->by_jump() && landing->at.y > .6F &&
           landing->at.z < ground.sheet);
}

// Two floors, one over the other.
void check_two_floors()
{
    MadeUp ground;
    ground.second = [](const Place &at) {
        return at.z > 1.2F ? std::optional(2.F) : std::nullopt;
    };
    // Below it his way is free.
    auto landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z == most_ahead);
    // A wall is there now, so the way goes on above.
    ground.solid = [](const Place &at) { return at.z > 1.6F && at.y < 1.8F; };
    landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.y == 2);
    // He stands under it himself.
    ground.second = [](const Place &) { return std::optional(2.F); };
    landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z < 1.6F);
}

void check_gap()
{
    MadeUp ground;
    ground.hole = between(1.4F, 4);
    auto landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.z > 4.2F &&
           landing->at.z <= jump_across + .001F && !landing->at.y);
    // Too wide.
    ground.hole = between(1.4F, jump_across - .1F);
    landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z < 1.4F);
    // With a floor below. The other side still comes first.
    const auto deep = [](float far) {
        return [=](const Place &at) {
            return at.z > 1.4F && at.z < far ? -3.F : 0.F;
        };
    };
    ground.hole = MadeUp::never;
    ground.height = deep(3.4F);
    landing = next(ground);
    assert(landing && landing->by_jump() && !landing->at.y);
    ground.height = deep(9);
    landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.y == -3);
    // Something else is over that floor.
    ground.solid = [](const Place &at) {
        return at.z > 1.4F && at.y > -1 && at.y < -.8F;
    };
    landing = next(ground);
    assert(landing && !landing->by_jump());
    ground.solid = MadeUp::never;
    // As far down as he may leave a jump over a floor, and no farther.
    ground.height = cliff(1.4F, -drop_most - .1F);
    landing = next(ground);
    assert(landing && !landing->by_jump());
    // Water in the gap, however deep the gap is. He would have to pass it.
    ground.height = [](const Place &) { return 0.F; };
    ground.hole = between(1.4F, 3);
    for (const float deep : {0.F, 2.F, 4.F}) {
        ground.water = [=](const Place &at) {
            return at.y < -deep && at.z > 2 && at.z < 2.4F;
        };
        landing = next(ground);
        assert(landing && !landing->by_jump() && landing->at.z < 1.4F);
    }
    // Under a floor it is not in his way.
    ground.hole = MadeUp::never;
    ground.height = deep(3.4F);
    ground.water = [](const Place &at) { return at.y < -3.5F; };
    landing = next(ground);
    assert(landing && landing->by_jump() && !landing->at.y);
}

void check_railing()
{
    MadeUp ground;
    const auto rail = [](float top) {
        return [=](const Place &at) {
            return at.z > 1.4F && at.z < 1.5F && at.y < top;
        };
    };
    ground.solid = rail(1);
    auto landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.z > 3);
    // Out of a jump he passes over it as high as he is.
    ground.solid = rail(1.2F);
    ground.start_height = 1.3F;
    landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.z > 3);
    ground.start_height = 0;
    // One that is higher than he jumps, though he could catch a ledge there.
    ground.solid = rail(jump_rise + lane_step);
    landing = next(ground);
    assert(landing && !landing->by_jump() && landing->at.z < 1.4F);
}

// What an event watches in the air of a jump.
void check_area_across()
{
    MadeUp ground;
    ground.hole = between(1.4F, 3);
    const auto box = [](float south, float north, float low, float high) {
        return [=](const Place &at) {
            return at.z > south && at.z < north && at.y > low && at.y < high;
        };
    };
    // On his way, wherever the samples are, also over his feet and deep below.
    for (float z = 1.5F; z < 2.9F; z += .07F) {
        ground.watched = {box(z, z + .06F, -1, 2)};
        const auto landing = next(ground);
        assert(landing && !landing->by_jump());
    }
    // Where he lands, or where he left. He would set those off anyway.
    ground.watched = {box(2.5F, 9, -1, 2), box(-1, 2, -1, 2)};
    auto landing = next(ground);
    assert(landing && landing->by_jump());
    // A second one between the two still counts.
    ground.watched.push_back(box(2.2F, 2.3F, -1, 2));
    landing = next(ground);
    assert(landing && !landing->by_jump());
    // A way out of the map is there.
    ground.watched.clear();
    ground.wet_floor = box(2, 2.4F, -1, 2);
    landing = next(ground);
    assert(landing && !landing->by_jump());
    // As tall as a door, and lower than the ledge behind it. He would have
    // walked into it.
    ground.hole = MadeUp::never;
    ground.height = cliff(2, 2.2F);
    for (const float tall : {.5F, 1.F, 2.F}) {
        ground.wet_floor = box(1, 1.6F, -1, tall);
        landing = next(ground);
        assert(landing && !landing->by_jump() && landing->at.z <= 1);
    }
    // What is inside of the cliff is not on his way, and neither is what lies
    // under the ledge that he goes to.
    ground.wet_floor = [&](const Place &at) { return at.z > 2 && at.y < 2.1F; };
    landing = next(ground);
    assert(landing && landing->by_jump() && landing->at.y == 2.2F);
}

// An opponent on another floor than his, or beyond a gap.
void check_other_floors()
{
    MadeUp ground;
    const auto at_him = [&](const Place &foe) {
        const auto at = beside(ground, {foe, {0, 1}, .5F});
        assert(!at || std::fabs(at->y - foe.y) <= foe_height);
        return at;
    };
    for (const float rise : {1.F, 2.F, -3.F}) {
        ground.height = cliff(1.6F, rise);
        const auto at = at_him({0, rise, 2.8F});
        assert(at && at->y == rise);
    }
    // On a balcony, with a free floor under it.
    ground.height = [](const Place &) { return 0.F; };
    ground.second = [](const Place &at) {
        return at.z > 1.2F ? std::optional(2.F) : std::nullopt;
    };
    auto at = at_him({0, 2, 2});
    assert(at && at->y == 2);
    // The search does not look around under the balcony first.
    assert(ground.budget.used < probes_most / 3);
    ground.second = [](const Place &) { return std::optional<float>(); };
    ground.hole = between(1.4F, 2.6F);
    at = at_him({0, 0, 3.4F});
    assert(at && at->z > 2.6F);
    // He is too far, too high or too low for a jump.
    ground.hole = between(1.4F, 5.2F);
    assert(!at_him({0, 0, 6.2F}));
    ground.hole = MadeUp::never;
    for (const float rise : {ledge_catch + .1F, -drop_most - .1F}) {
        ground.height = cliff(1.2F, rise);
        ground.budget = {probes_most};
        const auto landing =
            way_find(ground, start, north, {{{0, rise, 2.2F}, north, .5F}},
                     Fallback::none);
        assert(landing && !landing->at_foe() && !landing->by_jump());
    }
    ground.height = [](const Place &) { return 0.F; };
    // Nobody can be reached up there, so the player goes his way.
    ground.hole = MadeUp::never;
    ground.budget = {probes_most};
    const auto landing = way_find(ground, start, north,
                                  {{{0, 2.5F, 3}, north, .5F}}, Fallback::none);
    assert(goes(landing) && !landing->at_foe() && landing->at.z == most_ahead);
}

// The best opponent is one whom he cannot get to.
void check_next_opponent()
{
    MadeUp ground;
    // He is on a balcony. One stands close by under its floor, and one a little
    // farther ahead on it.
    ground.second = [](const Place &) { return std::optional(-3.F); };
    const Target below{{0, -3, 1}, {0, 1}, .5F}, ahead{{0, 0, 4}, {0, 1}, .5F};
    const auto finds = [&](const std::vector<Target> &targets) {
        ground.budget = {probes_most};
        const auto landing =
            way_find(ground, start, north, targets, Fallback::none);
        assert(landing);
        return *landing;
    };
    auto landing = finds({below, ahead});
    // The first one did not use up what the second one needs.
    assert(ground.budget.used < probes_most / 3 && landing.at_foe() &&
           landing.target == 1 && !landing.at.y && landing.at.z > 4);
    // With nobody else he goes on ahead.
    landing = finds({below});
    assert(!landing.at_foe() && landing.at.z == most_ahead);
    // Where the balcony ends he gets to the one below it.
    ground.height = [](const Place &at) { return at.z > .8F ? -3.F : 0.F; };
    landing = finds({{{0, -3, 2.5F}, {0, 1}, .5F}, {{3, 0, 0}, north, .5F}});
    assert(landing.at_foe() && !landing.target && landing.at.y == -3);
    // Nor does he go past one on his own floor whom he cannot get to.
    ground.height = [](const Place &) { return 0.F; };
    ground.sheet = 3;
    landing = finds({below, ahead});
    assert(landing.in_place() && !landing.target);
}

// Something has closed over the place he left.
void check_closed_over()
{
    MadeUp ground;
    const auto box = [](float half) {
        return [=](const Place &at) {
            return std::fabs(at.x) < half && std::fabs(at.z) < half;
        };
    };
    ground.solid = [=](const Place &at) {
        // It fills all but a strip on one side.
        return box(.5F)(at) || at.z > 1 || at.z < -1 || at.x > 1;
    };
    auto landing = way_find(ground, start, north, {}, Fallback::none);
    assert(goes(landing) && !ground.solid(landing->at));
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {}, Fallback::nearby);
    assert(goes(landing) && !ground.solid(landing->at));
    // Only a place beside him is left, and only coming back makes do with it.
    ground.solid = [](const Place &at) {
        return at.x > -.35F || std::fabs(at.z) > .2F;
    };
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {}, Fallback::none);
    assert(!goes(landing));
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {}, Fallback::nearby);
    assert(goes(landing) && landing->at.x < -.35F && landing->at.x > -1.3F &&
           landing->facing.z == 1);
    // So it does with an opponent whom he cannot reach any more.
    ground.budget = {probes_most};
    landing = way_find(ground, start, north, {{{3, 0, 0}, {1, 0}, .5F}},
                       Fallback::nearby);
    assert(goes(landing) && !landing->at_foe() && landing->at.x > -1.3F);
    // The way leads out once and not in again.
    ground.solid = [](const Place &at) {
        return at.z < .3F || (at.z > 1 && at.z < 1.4F);
    };
    ground.budget = {probes_most};
    const float got = ahead(ground);
    assert(got > .3F && got <= 1);
    // No way out at all. He stays, and the game settles him.
    ground.solid = [](const Place &) { return true; };
    ground.budget = {probes_most * 4};
    assert(!goes(way_find(ground, start, north, {}, Fallback::nearby)));
}

// Floors of tiles that are solid, wet or in one of two areas by chance. A
// search from tile to tile, which knows nothing of the planner's, has to reach
// every place that the planner gives. And where a straight walk leads behind an
// opponent, the planner has to give one there.
void check_tiles()
{
    constexpr int side = 31;
    constexpr float width = .5F;
    unsigned seed = 1;
    const auto chance = [&](unsigned most) {
        seed = seed * 1103515245 + 12345;
        return int((seed >> 16) % most);
    };
    const auto heading = [&] {
        const float angle = float(chance(3600)) * 6.2831853F / 3600;
        return Way{std::sin(angle), std::cos(angle)};
    };
    char tiles[side * side];
    const auto tile = [](const Place &at) {
        const int x = int(std::floor(at.x / width + side / 2.F)),
                  z = int(std::floor(at.z / width + side / 2.F));
        assert(x >= 0 && x < side && z >= 0 && z < side);
        return z * side + x;
    };
    // He may cut a corner of a tile between two points of his way. So the
    // planner sees each tile as larger by half of what lies between them.
    constexpr float more = sample_step / place_points / 2;
    const auto is = [&](char kind) {
        return [&, kind](const Place &at) {
            for (const float x : {-more, more}) {
                for (const float z : {-more, more}) {
                    if (tiles[tile({at.x + x, 0, at.z + z})] == kind) {
                        return true;
                    }
                }
            }
            return false;
        };
    };
    MadeUp ground;
    ground.solid = is('#');
    ground.wet_floor = is('~');
    ground.watched = {is('a'), is('b')};
    int behind = 0, along = 0, stayed = 0;
    for (int map = 0; map < 4000; ++map) {
        for (char &kind : tiles) {
            const int what = chance(100);
            kind = what < 12   ? '#'
                   : what < 15 ? '~'
                   : what < 20 ? 'a'
                   : what < 25 ? 'b'
                               : ' ';
        }
        const int home = tile(start);
        tiles[home] = map % 4 ? ' ' : 'a';
        const auto ahead = heading(), to = heading();
        const float far = .6F + float(chance(490)) / 100;
        std::vector<Target> targets;
        if (map % 3) {
            targets = {{{to.x * far, 0, to.z * far}, heading(), .4F}};
        }
        ground.budget = {probes_most};
        const auto landing =
            way_find(ground, start, ahead, targets, Fallback::none);
        const bool found = goes(landing);
        ++(!found ? stayed : targets.empty() ? along : behind);
        ground.budget = {probes_most};
        for (int i = 0; !targets.empty() && !found && i < 10; ++i) {
            const float turn = behind_turns[i / 2] * 6.2831853F / 360,
                        reach = targets[0].reach + behind_gaps[i % 2],
                        s = std::sin(turn), c = std::cos(turn);
            const auto &back = targets[0].back;
            Place at{targets[0].at.x + (back.x * c + back.z * s) * reach, 0,
                     targets[0].at.z + (back.z * c - back.x * s) * reach};
            const bool lost = std::hypot(at.x, at.z) >= least_way &&
                              crosses(ground, at) &&
                              !ground.wall(targets[0].at, at, false);
            assert(!lost);
        }
        if (!found) {
            continue;
        }
        const int last = tile(landing->at);
        bool enters[2];
        for (int area = 0; area < 2; ++area) {
            enters[area] = ground.in_area(area, start) ||
                           ground.in_area(area, landing->at);
        }
        const auto may = [&](int at) {
            return tiles[at] == ' ' || (tiles[at] == 'a' && enters[0]) ||
                   (tiles[at] == 'b' && enters[1]);
        };
        std::vector<int> queue{home};
        std::vector<char> seen(side * side);
        seen[home] = 1;
        for (std::size_t i = 0; i < queue.size() && !seen[last]; ++i) {
            const int x = queue[i] % side, at = queue[i];
            for (int next : {x ? at - 1 : at, x < side - 1 ? at + 1 : at,
                             at - side, at + side}) {
                if (next >= 0 && next < side * side && !seen[next] &&
                    may(next)) {
                    seen[next] = 1;
                    queue.push_back(next);
                }
            }
        }
        assert(seen[last]);
    }
    std::printf("On floors of tiles he found %d places at an opponent and %d "
                "without one, and stayed %d times\n",
                behind, along, stayed);
    assert(behind > 500 && along > 500 && stayed > 500);
}
} // namespace

int main()
{
    check_crossing();
    check_floors();
    check_slots();
    check_areas();
    check_opponents();
    check_around();
    check_area_around();
    check_door();
    check_budget();
    check_refused_query();
    check_slope();
    check_below();
    check_wall();
    check_ledge();
    check_high_slope();
    check_jumps_leave_walks();
    check_two_floors();
    check_gap();
    check_railing();
    check_area_across();
    check_other_floors();
    check_next_opponent();
    check_closed_over();
    check_tiles();
    std::puts("Flash Step lands only where he could have walked or jumped");
}
