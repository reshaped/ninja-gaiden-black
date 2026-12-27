#include "way.h"
#include "numbers.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <map>
#include <ranges>
#include <span>
#include <vector>

// He lands only where he could have walked or jumped himself. find_place tries
// the places that the player wants most first. Those are around an opponent:
// behind him, then beside him, then in front, on foot or else by a jump. Unless
// he cannot reach one on his own floor, the places ahead come next. There a
// free walk straight on wins at once, or else the cheapest walk or jump that is
// good. After that come the places close around him, if the caller wants any,
// and then the one where he is. The world answers only so many questions, so
// the cheap ones that rule out the most are asked first.
namespace ngb::flash
{
namespace
{
constexpr float full_turn = 6.2831853F;

Way turned(Way way, float angle)
{
    const float s = std::sin(angle), c = std::cos(angle);
    return {way.x * c + way.z * s, way.z * c - way.x * s};
}

Way turned_degrees(Way way, float degrees)
{
    return turned(way, degrees * full_turn / 360);
}

Way turned_eighths(Way way, int eighths)
{
    return turned(way, full_turn * float(eighths) / 8);
}

Place moved(const Place &from, Way way, float distance)
{
    return {from.x + way.x * distance, from.y, from.z + way.z * distance};
}

float distance(const Place &a, const Place &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

Landing landing_on(const Place &floor, Way facing, LandingKind kind)
{
    return {.at = floor, .facing = facing, .kind = kind, .floor = floor.y};
}

bool stands(Ground &ground, const Place &at)
{
    if (!ground.footing(at)) {
        return false;
    }
    for (int ring = 1; ring <= footing_rings; ++ring) {
        for (int i = 0; i < 8; ++i) {
            const auto way = turned_eighths({0, 1}, i);
            if (!ground.footing(moved(at, way, footing_step * float(ring)))) {
                return false;
            }
        }
    }
    return true;
}

// None if it is not known what he would set off.
std::optional<int> areas_known(Ground &ground)
{
    const auto areas = ground.areas();
    return areas && *areas <= areas_most ? areas : std::nullopt;
}

// One place on a walk, and whether something solid holds him there. It can
// where he starts, and then he may walk out of it and never back in.
struct Sample {
    Place at;
    bool inside;
};

// The points up to the next sample. His way can cut off just the corner of a
// place.
std::array<Place, place_points> points_between(const Place &last,
                                               const Place &at)
{
    std::array<Place, place_points> points;
    for (int i = 0; i < place_points; ++i) {
        const float share = float(i + 1) / place_points;
        points[i] = {last.x + (at.x - last.x) * share,
                     last.y + (at.y - last.y) * share,
                     last.z + (at.z - last.z) * share};
    }
    return points;
}

// The next sample of a walk, if he can go on to it. It asks nothing about the
// areas.
std::optional<Sample> next_sample(Ground &ground, const Sample &last, Place at)
{
    if (ground.spent()) {
        return {};
    }
    const auto floor = ground.floor(at);
    if (!floor) {
        return {};
    }
    at.y = *floor;
    for (const auto &point : points_between(last.at, at)) {
        if (ground.forbidden(point)) {
            return {};
        }
    }
    if (ground.wall(last.at, at, last.inside) || ground.spent()) {
        return {};
    }
    const bool open = ground.open(at);
    if (!open && (!last.inside || ground.spent())) {
        return {};
    }
    return Sample{at, !open};
}

// A walk in a straight line, for as long as each sample of it was good.
struct Walk {
    Sample from;
    std::vector<Sample> samples;
    bool whole; // He got to the end.
    // For each area the first sample in it, or the number of samples.
    std::vector<std::size_t> entered;
};

Walk walk_to(Ground &ground, const Sample &from, const Place &to)
{
    Walk walk{from, {}, false, {}};
    const auto areas = areas_known(ground);
    if (!areas) {
        return walk;
    }
    const auto steps =
        (std::max)(std::size_t(std::ceil(distance(from.at, to) / sample_step)),
                   std::size_t(1));
    walk.entered.assign(*areas, steps);
    auto last = from;
    for (std::size_t i = 0; i < steps; ++i) {
        const float part = float(i + 1) / float(steps);
        const auto next =
            next_sample(ground, last,
                        {from.at.x + (to.x - from.at.x) * part, last.at.y,
                         from.at.z + (to.z - from.at.z) * part});
        if (!next) {
            return walk;
        }
        const auto points = points_between(last.at, next->at);
        for (int area = 0; area < *areas; ++area) {
            if (walk.entered[area] == steps &&
                std::ranges::any_of(points, [&](const Place &point) {
                    return ground.in_area(area, point);
                })) {
                walk.entered[area] = i;
            }
        }
        walk.samples.push_back(*next);
        last = *next;
    }
    walk.whole = true;
    return walk;
}

// Whether he could end a walk with this sample of it.
bool can_end(Ground &ground, const Walk &walk, std::size_t sample)
{
    const auto &[at, inside] = walk.samples[sample];
    if (inside) {
        return false;
    }
    // Walking would have set off an area that lies between the two ends.
    for (int area = 0; area < int(walk.entered.size()); ++area) {
        if (walk.entered[area] <= sample &&
            !ground.in_area(area, walk.from.at) && !ground.in_area(area, at)) {
            return false;
        }
    }
    return stands(ground, at);
}

// Where a walk to a place ends, if he gets there and can stay.
std::optional<Place> cross(Ground &ground, const Sample &from, const Place &to)
{
    const auto walk = walk_to(ground, from, to);
    if (!walk.whole || !can_end(ground, walk, walk.samples.size() - 1)) {
        return {};
    }
    return walk.samples.back().at;
}

// The same for a place that no fighter takes.
std::optional<Place> cross_to_free(Ground &ground, const Sample &from,
                                   const Place &to)
{
    // A look at the height he comes from spares most walks to a taken place.
    // The walk gives the height at which he will stand.
    if (ground.spent() || ground.clearance(to) < personal) {
        return {};
    }
    const auto at = cross(ground, from, to);
    return at && ground.clearance(*at) >= personal ? at : std::nullopt;
}

// Whether a place there is on the same floor as he is, or about as high.
bool level(const Target &target, const Place &at)
{
    return std::fabs(at.y - target.at.y) <= foe_height;
}

// A place around an opponent.
struct Side {
    Place at;
    Way away; // from him
};

std::vector<Side> sides_of(const Target &target, std::span<const float> turns)
{
    const float reach = std::fmax(target.reach, least_reach);
    std::vector<Side> sides;
    for (const float degrees : turns) {
        const auto away = turned_degrees(target.back, degrees);
        for (const float gap : behind_gaps) {
            sides.push_back({moved(target.at, away, reach + gap), away});
        }
    }
    return sides;
}

// As close to an opponent as a straight walk brings him, if he can go around
// him from there. He enters no area on it, so the ways on can be judged as if
// he had started there. While something solid still holds him each of those
// would cost its whole length, and nearly none would end well.
std::optional<Sample> walk_up_to(Ground &ground, const Sample &from,
                                 const Target &target)
{
    const float near = std::fmax(target.reach, hub_reach);
    const auto walk = walk_to(ground, from, target.at);
    if (ground.spent()) {
        return {};
    }
    auto count = walk.samples.size();
    for (int area = 0; area < int(walk.entered.size()); ++area) {
        if (walk.entered[area] < count && !ground.in_area(area, from.at)) {
            count = walk.entered[area];
        }
    }
    if (!count) {
        return {};
    }
    const auto &last = walk.samples[count - 1];
    // A walk can lead under his balcony, or past the ledge that he stands on.
    if (last.inside || !level(target, last.at) ||
        distance(last.at, target.at) > near) {
        return {};
    }
    return last;
}

// The first free side of an opponent that a straight walk from `start` leads
// to, and that is not too close to where he left.
std::optional<Landing> walk_to_side(Ground &ground, const Place &left,
                                    const Sample &start, const Target &target,
                                    std::span<const float> turns)
{
    for (auto [side, away] : sides_of(target, turns)) {
        side.y = start.at.y;
        if (distance(left, side) < least_way) {
            continue;
        }
        const auto at = cross_to_free(ground, start, side);
        // Not with a wall between the two.
        if (at && level(target, *at) &&
            !ground.wall({target.at.x, at->y, target.at.z}, *at, false)) {
            return landing_on(*at, {-away.x, -away.z},
                              LandingKind::at_foe_on_foot);
        }
    }
    return {};
}

std::optional<Landing> walk_to_foe(Ground &ground, const Sample &from,
                                   const Target &target)
{
    if (const auto close = walk_up_to(ground, from, target)) {
        const std::span<const float> turns =
            target.airborne ? std::span<const float>(behind_turns)
                            : std::span<const float>(around_turns);
        if (const auto landing =
                walk_to_side(ground, from.at, *close, target, turns)) {
            return landing;
        }
    }
    // Something stands between the two, so pass it on the way to his side.
    return level(target, from.at)
               ? walk_to_side(ground, from.at, from, target, behind_turns)
               : std::nullopt;
}

// The jumps along one straight way from him. Each goes up where he is, over at
// one height and down. Many of them need the same air, so each answer is kept,
// which spares asking again.
class JumpLine
{
  public:
    JumpLine(Ground &ground, const Place &from, Way way, float step,
             int samples)
        : ground_(ground), from_(from), way_(way), step_(step),
          floors_(std::size_t(samples * place_points) + 1)
    {
    }
    Place at(float sample, float y) const
    {
        return moved({from_.x, y, from_.z}, way_, step_ * sample);
    }
    // The floors over and under a sample, the highest first.
    const std::vector<float> &floors(int sample)
    {
        return floors_at(sample * place_points);
    }
    // Where he would stand after a jump to this floor of a sample, if he can.
    std::optional<Place> jump_to(int sample, float floor)
    {
        auto to = at(float(sample), floor);
        if (ground_.jumps_spent() || known_blocked(sample, floor)) {
            return {};
        }
        const auto rest = ground_.floor_after_jump(to);
        if (!rest || ground_.forbidden(to)) {
            return {};
        }
        to.y = *rest;
        if (!jump_reaches(step_ * float(sample), to.y - from_.y) ||
            ground_.clearance(to) < personal || !stands(ground_, to)) {
            return {};
        }
        for (const float height : heights_to(to.y)) {
            if (ground_.jumps_spent()) {
                return {};
            }
            auto &lane = lane_at(height);
            // A floor over his head there spares him the way over it.
            if (!covered(sample * place_points, to.y + floor_step,
                         lane.height) &&
                goes_over(lane, sample) && !ground_.jumps_spent() &&
                ground_.shaft(to, lane.height)) {
                // Higher up he would pass the same areas.
                return harmless(lane.height, sample, to) ? std::optional(to)
                                                         : std::nullopt;
            }
        }
        return {};
    }

  private:
    // The way over at one height.
    struct Lane {
        float height; // of his feet
        bool went_up = false; // The way up to it was asked about.
        bool blocked = false; // after the samples that are clear
        int clear_samples = 0;
    };
    // What lies on the way at one height.
    struct Row {
        int points_asked = 0;
        // For each of watched_ the first point in it, or no_point.
        std::vector<int> entered;
        std::vector<int> forbidden_points;
    };
    static constexpr int no_point = 1 << 30;
    Ground &ground_;
    const Place from_; // on the floor
    const Way way_;
    const float step_; // between two samples
    const float feet_ = (std::max)(ground_.feet(), from_.y);
    std::vector<Lane> lanes_;
    int own_lanes_ = 0; // at the own heights of floors
    // At each point, the highest first.
    std::vector<std::optional<std::vector<float>>> floors_;
    std::map<int, Row> rows_; // so many times body_gap over the floor he left
    // The areas that do not hold him as he leaves.
    std::optional<std::vector<int>> watched_;

    // The one at this height, or at hardly more.
    Lane *find_lane(float height)
    {
        for (auto &lane : lanes_) {
            if (lane.height >= height && lane.height < height + lanes_apart) {
                return &lane;
            }
        }
        return nullptr;
    }
    Lane &lane_at(float height)
    {
        if (auto *const known = find_lane(height)) {
            return *known;
        }
        return lanes_.emplace_back(Lane{height});
    }
    // The heights at which he may go over to a floor, the lowest first. As high
    // as the floor he needs the least room over it. A rail can stand on it, so
    // then come heights lane_step apart. Over his own jump he only climbs onto
    // a ledge.
    std::vector<float> heights_to(float floor)
    {
        const float least = (std::max)(feet_, floor),
                    most = from_.y +
                           (std::max)(jump_rise, floor - from_.y + lane_step);
        std::vector<float> heights;
        // On a slope each place has a height of its own, and a lane for each
        // would use up the whole search.
        if (least <= feet_ || find_lane(least) ||
            own_lanes_++ < own_lanes_most) {
            heights.push_back(least);
        }
        for (float height = feet_ + lane_step; height <= most;
             height += lane_step) {
            if (height > least) {
                heights.push_back(height);
            }
        }
        return heights;
    }
    // Whether each way over is known to be blocked. This asks nothing.
    bool known_blocked(int sample, float floor)
    {
        for (const float height : heights_to(floor)) {
            const auto &lane = lane_at(height);
            if (!lane.blocked || lane.clear_samples >= sample) {
                return false;
            }
        }
        return true;
    }
    // Whether he can go up to this height and over to a sample.
    bool goes_over(Lane &lane, int sample)
    {
        if (!lane.went_up) {
            lane.went_up = true;
            lane.blocked =
                ground_.jumps_spent() ||
                !ground_.shaft({from_.x, feet_, from_.z}, lane.height);
        }
        while (!lane.blocked && lane.clear_samples < sample) {
            const auto last = at(float(lane.clear_samples), lane.height),
                       next = at(float(lane.clear_samples + 1), lane.height);
            // The segments cost less and find most of what is in his way.
            lane.blocked = ground_.jumps_spent() ||
                           ground_.wall_in_air(last, next) ||
                           ground_.jumps_spent() || !ground_.open_in_air(next);
            lane.clear_samples += !lane.blocked;
        }
        return lane.clear_samples >= sample;
    }
    static float sample_of(int point)
    {
        return float(point) / place_points;
    }
    const std::vector<float> &floors_at(int point)
    {
        auto &floors = floors_[std::size_t(point)];
        if (!floors) {
            float found[floors_most];
            const int count =
                ground_.jumps_spent()
                    ? 0
                    : ground_.floors(at(sample_of(point), from_.y),
                                     from_.y - drop_most, from_.y + ledge_catch,
                                     found);
            floors.emplace(found, found + count);
        }
        return *floors;
    }
    // Whether a floor lies between the two heights. Then the lower one is
    // inside of a cliff, or under a ledge that he passes over.
    bool covered(int point, float low, float high)
    {
        return std::ranges::any_of(floors_at(point), [=](float floor) {
            return floor > low && floor <= high;
        });
    }
    const std::vector<int> &watched()
    {
        if (!watched_) {
            watched_.emplace();
            for (int area = 0; area < *ground_.areas(); ++area) {
                if (!ground_.in_area(area, from_)) {
                    watched_->push_back(area);
                }
            }
        }
        return *watched_;
    }
    float row_height(int row) const
    {
        return from_.y + body_gap * float(row);
    }
    const Row &row_up_to(int index, int point)
    {
        auto &row = rows_[index];
        row.entered.resize(watched().size(), no_point);
        for (; row.points_asked <= point && !ground_.jumps_spent();
             ++row.points_asked) {
            const auto passed =
                at(sample_of(row.points_asked), row_height(index));
            for (std::size_t i = 0; i < row.entered.size(); ++i) {
                if (row.entered[i] == no_point &&
                    ground_.in_area(watched()[i], passed)) {
                    row.entered[i] = row.points_asked;
                }
            }
            if (ground_.forbidden(passed)) {
                row.forbidden_points.push_back(row.points_asked);
            }
        }
        return row;
    }
    // Whether nothing at this height would have stopped him or been set off,
    // as an area with neither of the two ends in it would.
    bool row_harmless(int index, float top, int last, const Place &to)
    {
        const auto &row = row_up_to(index, last);
        if (row.points_asked <= last) {
            return false;
        }
        for (std::size_t i = 0; i < row.entered.size(); ++i) {
            if (row.entered[i] <= last && !ground_.in_area(watched()[i], to)) {
                return false;
            }
        }
        return std::ranges::none_of(row.forbidden_points, [&](int point) {
            return point <= last && !covered(point, row_height(index), top);
        });
    }
    bool dry_below(float top, int sample)
    {
        for (int i = 0; i <= sample; ++i) {
            const auto &floors = floors_at(i * place_points);
            const auto under = std::ranges::find_if(
                floors, [=](float floor) { return floor <= top; });
            const float bottom =
                under != floors.end() ? *under : from_.y - drop_most;
            for (float y = top; y > bottom; y -= sample_step) {
                if (ground_.wet(at(float(i), y))) {
                    return false;
                }
            }
        }
        return true;
    }
    // Whether all of the way is harmless. A real jump is lower than its
    // corners, so ask down to the lower end.
    bool harmless(float top, int sample, const Place &to)
    {
        const auto row_of = [&](float y) { return (y - from_.y) / body_gap; };
        const int low =
            int(std::floor(row_of((std::min)(from_.y, to.y)) + .001F));
        const int high = int(std::ceil(row_of(top) - .001F));
        for (int index = low; index <= high; ++index) {
            if (!row_harmless(index, top, sample * place_points, to)) {
                return false;
            }
        }
        return dry_below(top, sample);
    }
};

// For an opponent on a ledge, on a floor below or across a gap.
std::optional<Landing> jump_to_foe(Ground &ground, const Place &from,
                                   const Target &target)
{
    for (const auto &[side, away] : sides_of(target, around_turns)) {
        const float across = distance(from, side);
        if (across < least_way || !jump_reaches(across, side.y - from.y)) {
            continue;
        }
        const int samples = int(std::ceil(across / sample_step));
        JumpLine line(ground, from,
                      {(side.x - from.x) / across, (side.z - from.z) / across},
                      across / float(samples), samples);
        const auto at = line.jump_to(samples, side.y);
        if (at && !ground.wall_in_air({target.at.x, at->y, target.at.z}, *at)) {
            return landing_on(*at, {-away.x, -away.z},
                              LandingKind::at_foe_by_jump);
        }
    }
    return {};
}

// The farthest free place that he can walk to along a way.
std::optional<Place> farthest_walk(Ground &ground, const Sample &from, Way way)
{
    const auto walk = walk_to(ground, from, moved(from.at, way, most_ahead));
    for (auto i = walk.samples.size(); i-- > 0;) {
        const auto &at = walk.samples[i].at;
        if (ground.spent() || distance(from.at, at) < least_ahead) {
            break;
        }
        if (ground.clearance(at) >= personal && can_end(ground, walk, i)) {
            return at;
        }
    }
    return {};
}

// The samples of a way ahead that a jump may end on.
constexpr int nearest_jump = int(least_ahead / sample_step) + 1,
              farthest_jump = int(jump_across / sample_step + .5F);

// How high the highest ledge is that he can jump to and that is wide enough to
// stand on, or else how low he may drop.
float ledge_height(JumpLine &line, float home)
{
    float ledge = home - drop_most, last = home;
    // Of the ledge under this sample, as far as it has come.
    int samples_wide = 0;
    bool reached = false;
    for (int i = nearest_jump; i <= farthest_jump; ++i) {
        const auto &floors = line.floors(i);
        const float highest = floors.empty() ? last : floors.front();
        const bool goes_on =
            !floors.empty() && std::fabs(highest - last) <= floor_step;
        samples_wide = goes_on ? samples_wide + 1 : 1;
        reached = (goes_on && reached) ||
                  jump_reaches(float(i) * sample_step, highest - home);
        last = highest;
        if (reached && highest - home > floor_step &&
            float(samples_wide) * sample_step >
                2 * footing_rings * footing_step) {
            ledge = (std::max)(ledge, highest);
        }
    }
    return ledge;
}

// A place ahead that he may want.
struct Choice {
    float cost;
    Place at;
    bool turned;
    JumpLine *line = nullptr; // of the jump to it, or none for a walk
    int sample = 0; // on that line
};

float cost_of(float across, float degrees, float rise)
{
    return short_cost * (std::max)(most_ahead - across, 0.F) +
           far_cost * (std::max)(across - most_ahead, 0.F) +
           side_cost * std::fabs(degrees) +
           (rise > 0 ? rise_cost * rise : -drop_cost * rise);
}

// He wants to be on a ledge, and neither at its foot nor past it.
float cost_below(float ledge, float height)
{
    return ledge - height > floor_step ? passed_cost : 0;
}

// Add each floor that is near enough for a jump. Whether the way there is free
// costs far more to ask, so that waits until its turn comes.
void add_jumps(std::vector<Choice> &choices, JumpLine &line, float home,
               float degrees, float ledge)
{
    for (int i = nearest_jump; i <= farthest_jump; ++i) {
        const float across = float(i) * sample_step;
        for (const float floor : std::views::reverse(line.floors(i))) {
            const float rise = floor - home;
            // A jump can turn to reach a ledge or clear a long gap. Keep
            // short jumps on the same floor straight.
            if (degrees && across < most_ahead &&
                std::fabs(rise) <= floor_step) {
                continue;
            }
            if (jump_reaches(across, rise)) {
                choices.push_back({cost_of(across, degrees, rise) + jump_cost +
                                       cost_below(ledge, floor),
                                   line.at(float(i), floor), degrees != 0,
                                   &line, i});
            }
        }
    }
}

// Stay within a narrow cone around the direction of the stick.
std::optional<Landing> best_ahead(Ground &ground, const Sample &from, Way ahead)
{
    std::vector<Choice> choices;
    std::deque<JumpLine> lines; // The choices point to them.
    for (const float degrees : slide_turns) {
        const auto way = turned_degrees(ahead, degrees);
        const auto walk = farthest_walk(ground, from, way);
        const float walked = walk ? distance(from.at, *walk) : 0;
        const bool whole = walked > most_ahead - sample_step / 2;
        // On most floors the first way is free, and nothing beats it.
        if (!degrees && whole) {
            return landing_on(*walk, ahead, LandingKind::ahead_on_foot);
        }
        float ledge = from.at.y - drop_most;
        // No jump gets him out of something solid that holds him.
        if (!from.inside) {
            auto &line = lines.emplace_back(ground, from.at, way, sample_step,
                                            farthest_jump);
            ledge = ledge_height(line, from.at.y);
            add_jumps(choices, line, from.at.y, degrees, ledge);
        }
        if (walk) {
            choices.push_back({cost_of(walked, degrees, walk->y - from.at.y) +
                                   (whole ? 0 : cost_below(ledge, walk->y)),
                               *walk, degrees != 0});
        }
    }
    std::ranges::stable_sort(choices, {}, &Choice::cost);
    for (const auto &choice : choices) {
        // A small correction can catch the lip of a ledge. On the same
        // floor it must not turn a press into a slide along a wall.
        if (ground.spent()) {
            return {};
        }
        if (choice.turned && choice.at.y <= from.at.y + floor_step) {
            const auto front =
                moved(from.at, ahead, distance(from.at, choice.at));
            if (ground.wall(from.at, front, from.inside) || ground.spent()) {
                continue;
            }
        }
        if (!choice.line) {
            return landing_on(choice.at, ahead, LandingKind::ahead_on_foot);
        }
        if (const auto at = choice.line->jump_to(choice.sample, choice.at.y)) {
            return landing_on(*at, ahead, LandingKind::ahead_by_jump);
        }
    }
    return {};
}

std::optional<Landing> walk_nearby(Ground &ground, const Sample &from,
                                   Way ahead)
{
    for (const float ring : ring_ways) {
        for (int i = 0; i < 8; ++i) {
            const auto way = turned_eighths(ahead, i);
            if (const auto at =
                    cross_to_free(ground, from, moved(from.at, way, ring))) {
                return landing_on(*at, ahead, LandingKind::ahead_on_foot);
            }
        }
    }
    return {};
}

std::optional<Landing> find_place(Ground &ground, const Sample &from, Way ahead,
                                  const std::vector<Target> &targets,
                                  Fallback fallback)
{
    bool blocked = false; // He never passes one whom he cannot reach here.
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto landing = walk_to_foe(ground, from, targets[i]);
        if (!landing && !from.inside && !targets[i].airborne) {
            landing = jump_to_foe(ground, from.at, targets[i]);
        }
        if (landing) {
            landing->target = i;
            return landing;
        }
        blocked |= level(targets[i], from.at);
    }
    if (!blocked) {
        if (const auto landing = best_ahead(ground, from, ahead)) {
            return landing;
        }
    }
    return fallback == Fallback::nearby ? walk_nearby(ground, from, ahead)
                                        : std::nullopt;
}
} // namespace

bool jump_reaches(float across, float rise)
{
    // Up to the top of his jump he comes down on the floor on its far half. A
    // ledge over that he has to catch on the first.
    const float part = rise <= 0 ? 1
                       : rise <= jump_rise
                           ? (1 + std::sqrt(1 - rise / jump_rise)) / 2
                       : rise <= ledge_catch ? .5F
                                             : 0;
    return rise >= -drop_most && across <= jump_across * part + .001F && part;
}

bool way_crosses(Ground &ground, const Place &from, Place &to)
{
    const auto at = cross(ground, {from, !ground.open(from)}, to);
    to = at.value_or(to);
    return at.has_value();
}

std::optional<Landing> way_below(Ground &ground, Place at, Way facing)
{
    if (!areas_known(ground)) {
        return {};
    }
    const auto floor = ground.floor(at);
    if (!floor || *floor >= ground.feet() ||
        ground.feet() - *floor > drop_most) {
        return {};
    }
    at.y = *floor;
    if (ground.forbidden(at) || ground.clearance(at) < personal ||
        !stands(ground, at) || !ground.shaft(at, ground.feet()) ||
        ground.spent()) {
        return {};
    }
    return landing_on(at, facing, LandingKind::below);
}

std::optional<Landing> way_find(Ground &ground, const Place &from, Way ahead,
                                const std::vector<Target> &targets,
                                Fallback fallback)
{
    if (!areas_known(ground)) {
        return {};
    }
    const auto landing = find_place(ground, {from, !ground.open(from)}, ahead,
                                    targets, fallback);
    // After a refused question nothing that was found counts, since the world
    // may have hidden something better or something in the way.
    if (landing && !ground.spent()) {
        return landing;
    }
    return landing_on(from, ahead, LandingKind::in_place);
}
} // namespace ngb::flash
