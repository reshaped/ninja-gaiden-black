#include "landing.h"
#include "air.h"
#include "areas.h"
#include "body.h"
#include "numbers.h"
#include "character/actions.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move_rules.h"
#include "character/state.h"
#include "collision/column_rest.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "contact/mark.h"
#include "map/link.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "unit/unit.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <iterator>
#include <vector>

namespace ngb::flash
{
namespace
{
const Unit &player = units[0];

Vector vector(const Place &at, float up = 0)
{
    return {at.x, at.y + up, at.z, 1};
}

// Where the feet of a character are. Off the ground the game keeps the place of
// his middle.
Vector feet_of(Unit &unit)
{
    Vector feet = unit.positions[0], point;
    if (unit.move_class != MOVE_CLASS_GROUND) {
        unit_class_point(&point.x, &unit, nullptr, MOVE_CLASS_GROUND);
        // It starts from the place of the last step.
        const auto &was =
            character_states[unit.record].decision.snapshot.unit_point;
        feet.x += point.x - was.x;
        feet.y += point.y - was.y;
        feet.z += point.z - was.z;
    }
    return feet;
}

// All that is within a radius of the line between two points.
struct PushShape {
    int unit;
    Place a, b;
    float radius;
};

bool pushes(int unit)
{
    return units[unit].family == UNIT_CHARACTER &&
           units[unit].record < CHARACTERS && units[unit].file &&
           unit_contact_ops(&units[unit], CONTACT_LIST_PUSH);
}

void add_push_shapes(std::vector<PushShape> &shapes, int unit)
{
    int words[256];
    matrix_push(&matrix_base);
    const bool complete = unit_mark_shapes(
        (unsigned char)unit, CONTACT_LIST_PUSH, std::size(words), words);
    matrix_pop(1);
    // One that is missing here would count as free ground.
    assert(complete);
    const auto real = [](int word) { return std::bit_cast<float>(word); };
    const auto point = [&](const int *at) {
        return Place{real(at[0]), real(at[1]), real(at[2])};
    };
    for (const int *at = words; *at != MARK_SHAPES_END;) {
        switch (*at++) {
        case MARK_SHAPE_SPHERE:
            shapes.push_back({unit, point(at), point(at), real(at[3])});
            at += 4;
            break;
        case MARK_SHAPE_CAPSULE:
            shapes.push_back({unit, point(at), point(at + 3), real(at[6])});
            at += 7;
            break;
        case MARK_SHAPE_SEGMENT:
            shapes.push_back({unit, point(at), point(at + 3), 0});
            at += 6;
            break;
        case MARK_SHAPE_BOX: {
            // The words leave out its own turn about the origin, which keeps
            // the distance of each corner.
            const auto origin = point(at);
            float most = 0;
            for (int i = 0; i < 8; ++i) {
                const auto corner = point(at + 3 + i * 3);
                most = (std::max)(most, std::hypot(corner.x - origin.x,
                                                   corner.z - origin.z,
                                                   corner.y - origin.y));
            }
            shapes.push_back({unit, origin, origin, most});
            at += 27;
            break;
        }
        default:
            assert(!"A shape of an unknown kind");
        }
    }
}

bool in_link_box(const LinkBox &box, const Vector &at)
{
    Vector in = {at.x - box.extent.corner.x, at.y - box.extent.corner.y,
                 at.z - box.extent.corner.z, 0};
    matrix_push(&box.inverse);
    matrix_current_transform_direction_in_place(&in.x);
    matrix_pop(1);
    return in.x >= 0 && in.x <= box.extent.size.x && in.y >= 0 &&
           in.y <= box.extent.size.y && in.z >= 0 && in.z <= box.extent.size.z;
}

int boxes(const LinkBox (&table)[LINK_BOXES])
{
    int count = 0;
    while (count < LINK_BOXES && table[count].key != MAP_NONE) {
        ++count;
    }
    return count;
}

// He walks on the floor below him, whatever his own height. Off the ground his
// body is the whole column from there to his head, since he falls through it.
class LiveGround final : public Ground
{
    const bool aloft_ = body_is_aloft();
    const float feet_ = feet_of(units[0]).y;
    const int exits_ = boxes(exit_boxes), preloads_ = boxes(preload_boxes);
    const int events_ = areas_count();
    // Of all fighters, as they are during this one search.
    std::vector<PushShape> shapes_;
    ProbeBudget probes_{probes_most};
    // One for each point tested against an event's place, a way out or water.
    ProbeBudget tests_{area_tests_most};
    int push_lists_ = 0;
    const std::optional<Place> start_ = floor_below();
    const float kept_ = height_kept();

    std::optional<Place> floor_below()
    {
        const auto &at = player.positions[0];
        if (!aloft_) {
            return Place{at.x, at.y, at.z};
        }
        return under(at, feet_);
    }
    std::optional<Place> under(const Vector &at, float feet)
    {
        alignas(16) const Vector from = {at.x, at.y, at.z, 1},
                                 to = {at.x, feet - most_above, at.z, 1};
        alignas(16) Vector point, normal;
        float distance;
        unsigned short surface;
        if (!probes_.take() ||
            !probe_segment_stage(&units[0], &from.x, &to.x, &point, &normal,
                                 &distance, &surface)) {
            return {};
        }
        return Place{at.x, point.y, at.z};
    }
    // How far his feet hang below the place that the game keeps for him.
    float hang() const
    {
        return player.positions[0].y - feet_;
    }
    // a wall or pole can carry him over a higher floor during a jump
    float height_kept() const
    {
        const float his = player.positions[0].y;
        if (!aloft_) {
            return his;
        }
        const float height = air_height(his);
        return start_ ? (std::min)(his, (std::max)(height, start_->y + hang()))
                      : height;
    }
    // How far the top sphere of his body is above a floor.
    float body_top(float floor) const
    {
        return std::end(body_heights)[-1] + (aloft_ ? feet_ - floor : 0);
    }
    // A sample of a way asks about the floor once and about each height of his
    // body three times. Out of a jump there are more heights, and the search
    // may take as many samples as on the ground.
    int most_probes() const
    {
        const int least = int(std::size(body_heights));
        const float over =
            start_ ? body_top(start_->y) - std::end(body_heights)[-1] : 0;
        const int heights =
            least + (std::max)(0, int(std::ceil(over / body_gap)));
        return probes_most * (1 + 3 * heights) / (1 + 3 * least);
    }
    // Of his body, up to this one.
    template <class F> static bool any_height(float most, F f)
    {
        for (float height : body_heights) {
            if (f(height)) {
                return true;
            }
        }
        for (float height = std::end(body_heights)[-1]; height < most;) {
            height = (std::min)(height + body_gap, most);
            if (f(height)) {
                return true;
            }
        }
        return false;
    }
    // Whether his body up to a height over his feet touches nothing.
    bool body_open(const Place &feet, float most)
    {
        static thread_local Vector points[QUERY_HITS], normals[QUERY_HITS];
        static thread_local float depths[QUERY_HITS];
        static thread_local unsigned short surfaces[QUERY_HITS];
        static thread_local unsigned char indexes[QUERY_HITS];
        return !any_height(most, [&](float height) {
            alignas(16) float ball[] = {feet.x, feet.y + height, feet.z,
                                        body_radius};
            return !probes_.take() ||
                   probe_sphere_stage_both_sides(&units[0], ball, points,
                                                 normals, depths, surfaces) ||
                   !probes_.take() ||
                   probe_sphere_objects_both_sides(&units[0], UNITS, ball,
                                                   indexes, points, normals,
                                                   depths, surfaces);
        });
    }
    bool body_cut(const Place &from, const Place &to, float most, bool inside)
    {
        const auto probe = inside ? probe_segment : probe_segment_both_sides;
        return any_height(most, [&](float height) {
            return crossed(probe, vector(from, height), vector(to, height));
        });
    }
    bool crossed(decltype(probe_segment) *probe, const Vector &from,
                 const Vector &to)
    {
        alignas(16) const Vector a = from, b = to;
        alignas(16) Vector point, normal;
        float distance;
        unsigned short surface;
        return !probes_.take() || probe(&units[0], &a.x, &b.x, &point, &normal,
                                        &distance, &surface);
    }
    // he can run through water with a walkable floor just under the surface
    bool deep_water(const Vector &at)
    {
        Vector top;
        const auto kind = volumes_kind_at_up_y(&at.x, nullptr, &top);
        if (kind != VOLUME_WATER && kind != VOLUME_SPLASH) {
            return false;
        }
        if (top.y > floor_step) {
            return true;
        }
        alignas(16) Vector from = at, to = at, point, normal;
        from.y += top.y + floor_step;
        to.y += top.y - floor_step;
        float distance;
        unsigned short surface;
        return !probes_.take() ||
               !probe_segment_stage(&units[0], &from.x, &to.x, &point, &normal,
                                    &distance, &surface) ||
               normal.y < floor_level;
    }
    // deep water, a way out, a room that is not ready or one of another stage
    bool barred(const Vector &at)
    {
        if (!tests_.take()) {
            return true;
        }
        for (int i = 0; i < exits_; ++i) {
            if (!tests_.take()) {
                return true;
            }
            if (in_link_box(exit_boxes[i], at)) {
                return true;
            }
        }
        return deep_water(at) || !stage_keeps(at);
    }
    bool holds(int area, const Vector &at)
    {
        return !tests_.take() ||
               (area < events_
                    ? area_holds(area, at)
                    : in_link_box(preload_boxes[area - events_], at));
    }
    // Out of a jump the game keeps him at this height, and events and exits ask
    // about that place too.
    Vector kept_over(const Place &feet) const
    {
        return {feet.x, kept_, feet.z, 1};
    }
    // Whether nothing lies between his height and a lower one over a place. An
    // event sees him where he left and where he ends, and nowhere else.
    bool clear_down(const Place &over, float low, const Vector &ends)
    {
        const auto &his = player.positions[0];
        const float height = his.y - low;
        if (!(height > 0)) {
            return true;
        }
        const int events = areas().value_or(0);
        const int points = int(std::ceil(height * place_points / sample_step));
        for (int i = 0; i <= points; ++i) {
            const Vector at = {over.x, low + height * float(i) / float(points),
                               over.z, 1};
            if (barred(at)) {
                return false;
            }
            for (int area = 0; area < events; ++area) {
                if (holds(area, at) && !holds(area, his) &&
                    !holds(area, ends)) {
                    return false;
                }
            }
        }
        return true;
    }

  public:
    LiveGround()
    {
        probes_.limit = most_probes();
    }
    // Look at the shapes of all fighters once. They give an opponent's reach
    // and the room at every place.
    void measure()
    {
        for (int i = 1; i < UNITS; ++i) {
            if (pushes(i)) {
                ++push_lists_;
                add_push_shapes(shapes_, i);
            }
        }
    }
    // The farthest he reaches to any side, since the places go around him.
    float reach_of(int foe) const
    {
        const auto &at = units[foe].positions[0];
        float reach = 0;
        for (const auto &[unit, a, b, r] : shapes_) {
            for (const auto &end : {a, b}) {
                if (unit == foe) {
                    reach =
                        (std::max)(reach,
                                   std::hypot(end.x - at.x, end.z - at.z) + r);
                }
            }
        }
        return reach;
    }
    SearchCost cost() const
    {
        return {probes_.used, tests_.used, push_lists_, 0,
                probes_.exhausted || tests_.exhausted};
    }
    // The floor below him, or none.
    std::optional<Place> start() const
    {
        return start_;
    }
    std::optional<Place> under_foe(Unit &unit, bool airborne)
    {
        const auto at = feet_of(unit);
        if (airborne) {
            // the target can move out of reach between departure and arrival
            if (std::fabs(at.y - feet_) > foe_height) {
                return {};
            }
            return under(unit.positions[0], at.y);
        }
        return Place{unit.positions[0].x, at.y, unit.positions[0].z};
    }
    // The height at which a landing off the ground keeps him.
    float kept() const
    {
        return kept_;
    }
    std::optional<float> floor(const Place &at) override
    {
        const auto height = floor_after_jump(at);
        return height && !(aloft_ && *height > kept_ - hang()) ? height
                                                               : std::nullopt;
    }
    std::optional<float> floor_after_jump(const Place &at) override
    {
        alignas(16) ColumnRest rest{};
        alignas(16) Vector normal{}, point = vector(at);
        alignas(16) const Vector up = {0, 1, 0, 0};
        if (!probes_.take() ||
            column_rest_turned(&rest, &normal, &units[0], &point.x, &up) !=
                PROBE_STAGE ||
            std::fabs(rest.position.y - at.y) > floor_step ||
            rest.normal.y < floor_level) {
            return {};
        }
        return rest.position.y;
    }
    float feet() override
    {
        return feet_;
    }
    int floors(const Place &at, float low, float high,
               float (&found)[floors_most]) override
    {
        alignas(16) Vector from = {at.x, high, at.z, 1},
                           to = {at.x, low, at.z, 1}, point, normal;
        float distance;
        unsigned short surface;
        int count = 0;
        while (count < floors_most && from.y > low) {
            if (!probes_.take() ||
                !probe_segment_stage(&units[0], &from.x, &to.x, &point, &normal,
                                     &distance, &surface)) {
                break;
            }
            if (normal.y >= floor_level) {
                found[count++] = point.y;
            }
            from.y = point.y - floors_apart;
        }
        return count;
    }
    bool open_in_air(const Place &feet) override
    {
        return body_open(feet, 0);
    }
    bool wall_in_air(const Place &from, const Place &to) override
    {
        return body_cut(from, to, 0, false);
    }
    bool shaft(const Place &feet, float top) override
    {
        const float most = top - feet.y + std::end(body_heights)[-1];
        return !crossed(probe_segment_both_sides, vector(feet, floor_step),
                        vector(feet, most + body_radius)) &&
               body_open(feet, most);
    }
    bool wet(const Place &at) override
    {
        const auto point = vector(at);
        return !tests_.take() || deep_water(point);
    }
    bool footing(const Place &at) override
    {
        alignas(16) Vector from = vector(at, floor_step),
                           to = vector(at, -floor_step), point, normal;
        float distance;
        unsigned short surface;
        return probes_.take() &&
               probe_segment_stage(&units[0], &from.x, &to.x, &point, &normal,
                                   &distance, &surface);
    }
    bool open(const Place &feet) override
    {
        return body_open(feet, body_top(feet.y));
    }
    bool wall(const Place &from, const Place &to, bool inside) override
    {
        return body_cut(from, to, body_top(to.y), inside);
    }
    bool forbidden(const Place &feet) override
    {
        return barred(vector(feet)) || (aloft_ && barred(kept_over(feet)));
    }
    // A box that has the next map loaded comes after those of the events.
    std::optional<int> areas() override
    {
        return events_ < 0 ? std::nullopt : std::optional(events_ + preloads_);
    }
    bool in_area(int area, const Place &feet) override
    {
        return holds(area, vector(feet)) ||
               (aloft_ && holds(area, kept_over(feet)));
    }
    float clearance(const Place &feet) override
    {
        float least = 100;
        for (const auto &[unit, a, b, r] : shapes_) {
            // One that is over or under him is no closer than its height.
            const float low = (std::min)(a.y, b.y) - r,
                        high = (std::max)(a.y, b.y) + r;
            if (low > feet.y + body_top(feet.y) + head_room + foe_height ||
                high < feet.y - foe_height) {
                continue;
            }
            const float x = b.x - a.x, z = b.z - a.z, l = x * x + z * z;
            const float part =
                l > 0
                    ? std::clamp(((feet.x - a.x) * x + (feet.z - a.z) * z) / l,
                                 0.F, 1.F)
                    : 0;
            least = (std::min)(least, std::hypot(feet.x - a.x - x * part,
                                                 feet.z - a.z - z * part) -
                                          r);
        }
        return least;
    }
    bool spent() override
    {
        return probes_.exhausted || tests_.exhausted;
    }
    bool jumps_spent() override
    {
        return spent() || probes_.jumps_spent() || tests_.jumps_spent();
    }
    // A wall flip can start higher than an ordinary jump. The shaft check
    // covers the full drop. Check the events along that same vertical line.
    bool comes_straight_down(const Place &to)
    {
        return clear_down(to, to.y, vector(to)) && !spent();
    }
    // Whether he may end a way that is good at both heights on its floor, and
    // whether he may end it at the height that he keeps. He could have come
    // down where he left or where he lands, so nothing may lie in between at
    // either end.
    bool comes_down(const Place &from, const Place &to)
    {
        return feet_ - to.y <= ground_below_most &&
               clear_down(from, from.y, vector(to)) &&
               clear_down(to, to.y, vector(to));
    }
    bool comes_level(const Place &from, const Place &to)
    {
        return clear_down(from, kept_, kept_over(to)) &&
               clear_down(to, kept_, kept_over(to));
    }
};

bool is_foe(int i)
{
    const auto &unit = units[i];
    if (unit.family != UNIT_CHARACTER || unit.record >= CHARACTERS ||
        unit.fresh || !unit.shown) {
        return false;
    }
    const auto &info = character_infos[unit.record];
    const auto &state = character_states[unit.record];
    return info.side != SIDE_NEUTRAL &&
           info.side != character_infos[player.record].side && info.solid &&
           info.health_total && state.defeat == DEFEAT_NONE &&
           state.action != ACTION_INACTIVE;
}

Way heading_of(const Matrix &matrix)
{
    const float length = std::hypot(matrix._31, matrix._33);
    return length > 0 ? Way{matrix._31 / length, matrix._33 / length}
                      : Way{0, 1};
}

bool can_intercept(const Unit &unit)
{
    return body_is_aloft() && unit.move_class == MOVE_CLASS_ALOFT;
}

// What speaks against this opponent, or none if he is out of reach or off the
// aim.
std::optional<float> foe_cost(int foe, const Place &from,
                              const std::optional<Way> &aim)
{
    const auto &unit = units[foe];
    const auto way = aim.value_or(facing());
    const float x = unit.positions[0].x - from.x,
                z = unit.positions[0].z - from.z;
    const float across = std::hypot(x, z);
    const float cosine = across > 0 ? (x * way.x + z * way.z) / across : 1;
    const float height = can_intercept(unit) ? feet_of(units[0]).y : from.y;
    const float over = feet_of(units[foe]).y - height;
    const bool other_floor = std::fabs(over) > foe_height;
    if (across > foe_across || over < -drop_most || over > ledge_catch ||
        (other_floor && unit.move_class != MOVE_CLASS_GROUND) ||
        (aim && cosine < foe_cone)) {
        return {};
    }
    return across + (aim ? off_aim : off_facing) * (1 - cosine) +
           (other_floor ? off_floor : 0);
}
} // namespace

std::vector<Foe> foes_choose(const std::optional<Way> &aim)
{
    if (body_wall_flip()) {
        return {};
    }
    // Out of a jump he looks on the floor below, where he can come down.
    const auto from = LiveGround().start();
    if (!from) {
        return {};
    }
    struct Choice {
        float cost;
        Foe foe;
    };
    std::vector<Choice> choices;
    for (int i = 1; i < UNITS; ++i) {
        const auto cost = is_foe(i) ? foe_cost(i, *from, aim) : std::nullopt;
        if (cost) {
            const auto &unit = units[i];
            choices.push_back(
                {*cost,
                 {i, unit.record, unit.kind, (unsigned char)unit.number}});
        }
    }
    std::ranges::stable_sort(choices, {}, &Choice::cost);
    std::vector<Foe> foes;
    for (std::size_t i = 0; i < choices.size() && i < foes_most; ++i) {
        foes.push_back(choices[i].foe);
    }
    return foes;
}

bool foe_is_same(const Foe &foe)
{
    const auto &unit = units[foe.unit];
    return is_foe(foe.unit) && unit.record == foe.record &&
           unit.kind == foe.kind && (unsigned char)unit.number == foe.number;
}

Way facing()
{
    return heading_of(player.matrices[0]);
}

namespace
{
// Back where he left.
Landing stay(const LiveGround &ground, const std::optional<Foe> &foe, Way ahead)
{
    const auto &at = player.positions[0];
    const auto to = [&](int unit) {
        const auto &there = units[unit].positions[0];
        return Way{there.x - at.x, there.z - at.z};
    };
    int faced = foe ? foe->unit : 0;
    float least = looks_across;
    for (int i = 1; !foe && i < UNITS; ++i) {
        const auto way = to(i);
        if (const float across = std::hypot(way.x, way.z);
            across <= least && is_foe(i)) {
            least = across;
            faced = i;
        }
    }
    auto way = faced ? to(faced) : ahead;
    const float length = std::hypot(way.x, way.z);
    way = length > 0 ? Way{way.x / length, way.z / length} : ahead;
    const auto floor = ground.start();
    return {.at = {at.x, ground.kept(), at.z},
            .facing = way,
            .kind = LandingKind::in_place,
            .grounded = !body_is_aloft(),
            .floor = floor ? floor->y : at.y};
}

// only an opponent in the air can carry the jump through a step
bool settle(LiveGround &ground, const Place &from, Landing &landing,
            bool airborne)
{
    if (!body_is_aloft()) {
        return !ground.spent();
    }
    if (airborne) {
        if (landing.by_jump() || !ground.comes_level(from, landing.at)) {
            return false;
        }
        landing.grounded = false;
        landing.at.y = ground.kept();
    } else if (!landing.by_jump() && !ground.comes_down(from, landing.at)) {
        return false;
    }
    // An event that the last questions did not reach could lie in between.
    return !ground.spent();
}

std::optional<Landing> find(LiveGround &ground, const std::vector<Foe> &foes,
                            Way ahead, Fallback fallback)
{
    const auto from = ground.start();
    if (!from) {
        // He jumped off over something deep. Nothing there is a place to land,
        // and nothing is lost if he falls on from where he is.
        return stay(ground, {}, ahead);
    }
    ground.measure();
    if (body_wall_flip()) {
        const auto below = way_below(ground, *from, facing());
        if (below && ground.comes_straight_down(below->at)) {
            return below;
        }
        return stay(ground, {}, facing());
    }
    std::vector<Target> targets;
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < foes.size(); ++i) {
        auto &unit = units[foes[i].unit];
        const bool airborne = can_intercept(unit);
        if (const auto at = ground.under_foe(unit, airborne)) {
            const auto front = heading_of(unit.matrices[0]);
            targets.push_back({*at,
                               {-front.x, -front.z},
                               ground.reach_of(foes[i].unit),
                               airborne});
            indices.push_back(i);
        }
    }
    auto landing = way_find(ground, *from, ahead, targets, fallback);
    if (!landing) {
        return {};
    }
    bool airborne = false;
    if (landing->at_foe()) {
        airborne = targets[landing->target].airborne;
        landing->target = indices[landing->target];
    }
    if (landing->in_place() || !settle(ground, *from, *landing, airborne)) {
        return stay(ground,
                    foes.empty() ? std::nullopt
                                 : std::optional(foes[landing->target]),
                    ahead);
    }
    return landing;
}
} // namespace

std::optional<Landing> landing_find(const std::vector<Foe> &foes, Way ahead,
                                    Fallback fallback, SearchCost *cost)
{
    if (!cost) {
        LiveGround ground;
        return find(ground, foes, ahead, fallback);
    }
    using namespace std::chrono;
    const auto start = steady_clock::now();
    LiveGround ground;
    const auto place = find(ground, foes, ahead, fallback);
    const duration<double, std::milli> time = steady_clock::now() - start;
    *cost = ground.cost();
    cost->milliseconds = time.count();
    return place;
}

Landing landing_stay(const std::optional<Foe> &foe, Way ahead)
{
    return stay(LiveGround(), foe, ahead);
}

float feet_under(float height)
{
    return height + (feet_of(units[0]).y - player.positions[0].y);
}

float landing_feet(const Landing &landing)
{
    return landing.grounded ? landing.at.y : feet_under(landing.at.y);
}
} // namespace ngb::flash
