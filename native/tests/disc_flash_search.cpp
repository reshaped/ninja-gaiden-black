// Where Flash Step would take him in real rooms, all around him from many
// places. Each run is one map. The game loads it, and moves the player and all
// else in it. Where he starts and where he looks from are synthetic: the test
// puts him on each place that the search found, and searches on from there.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "disc_starts.h"
#include "flash_step/areas.h"
#include "flash_step/body.h"
#include "flash_step/flash_step.h"
#include "flash_step/landing.h"
#include "flash_step/numbers.h"
#include "flash_step/view.h"
#include "flash_step_hooks.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "character/vitals.h"
#include "collision/probe.h"
#include "contact/strike.h"
#include "map/map.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <iterator>
#include <utility>
#include <vector>

unsigned flash_search_index;

namespace
{
using namespace flash_test;
using namespace ngb::flash;
const Unit &player = units[0];

struct SearchStart {
    unsigned short map, stage;
};
// Places in towns, halls, caves and on roofs.
constexpr SearchStart search_starts[] = {{25, 106}, {20, 15}, {61, 190},
                                         {6, 73},   {7, 81},  {22, 100},
                                         {3, 65},   {9, 81},  {26, 108}};

float flat(const Place &a, const Place &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

bool near(const Place &a, const Place &b, float across, float over)
{
    return flat(a, b) < across && std::fabs(a.y - b.y) < over;
}

Place here()
{
    const auto &at = player.positions[0];
    return {at.x, at.y, at.z};
}

bool free_to_step()
{
    return body_is_player() && body_interruption_reason() == Refusal::none &&
           body_departure_refusal() == Refusal::none && body_stands();
}

// Synthetic. No opponent and no trap ends the test, or strikes him off his
// place.
void heal()
{
    unit_vitals_refill(&units[0]);
    player_invulnerable_steps_raise(200);
}

// Press what skips a scene or a page until he is the player's own.
bool enter_play()
{
    for (int turn = 0, still = 0; turn < 9000; ++turn) {
        XINPUT_GAMEPAD pad{};
        if (!free_to_step() && turn % 20 < 2) {
            pad.wButtons = turn % 40 < 20 ? XINPUT_GAMEPAD_START : 0;
            pad.bAnalogButtons[0] = turn % 40 < 20 ? 0 : 255;
        }
        device_step(pad);
        still = free_to_step() ? still + 1 : 0;
        if (still > 40) {
            return true;
        }
    }
    return false;
}

// Wait until he is on his feet, out of a fall or up from a ledge that he hangs
// on. Synthetic. Out of water he is put back over where he stood last. On a
// place as low as the water he would swim on, so he falls onto it.
bool get_free()
{
    static thread_local Place stood;
    for (int turn = 0; turn < 300 && !free_to_step(); ++turn) {
        if (turn % 30 == 0 && (player.move_class == MOVE_CLASS_AFLOAT ||
                               player.move_class == MOVE_CLASS_UNDERWATER)) {
            body_put({{stood.x, stood.y + 1.5F, stood.z}, {0, 1}});
        }
        XINPUT_GAMEPAD pad{};
        pad.bAnalogButtons[jump] = turn % 40 > 36 ? 255 : 0;
        device_step(pad);
    }
    if (!free_to_step()) {
        return false;
    }
    stood = here();
    return true;
}

// Synthetic. Nobody else moves, or an opponent would push him off his place.
void hold_others()
{
    for (int i = 1; i < UNITS; ++i) {
        if (units[i].family == UNIT_CHARACTER && units[i].record < CHARACTERS) {
            character_states[units[i].record].enabled = 0;
        }
    }
}

} // namespace

bool flash_test::stand_at(const Place &at, Way facing)
{
    if (!body_is_player() || player.move_class != MOVE_CLASS_GROUND) {
        return false;
    }
    // The end of a run would carry him on.
    for (int i = 0; i < 40; ++i) {
        device_step({});
    }
    if (!free_to_step()) {
        return false;
    }
    heal();
    hold_others();
    body_put({at, facing});
    for (int i = 0; i < 6; ++i) {
        device_step({});
    }
    return free_to_step();
}

namespace
{
Way around16(int way)
{
    const float turn = float(way) * 3.14159265F / 8;
    return {std::sin(turn), std::cos(turn)};
}

// Whether a body a little thinner than his touches no stage.
bool thin_body_free(float x, float y, float z)
{
    for (const float up : {.45F, .8F, 1.2F, 1.55F}) {
        alignas(16) const float sphere[] = {x, y + up, z, .2F};
        if (probe_sphere_stage(&units[0], sphere, nullptr, nullptr, nullptr,
                               nullptr)) {
            return false;
        }
    }
    return true;
}

// Asked with other questions than the search asks: whether that body can go up,
// over and down in much smaller steps.
bool air_free(const Place &from, const Place &to)
{
    const float across = flat(from, to);
    const int steps = int(std::ceil(across / .05F));
    for (float top = (std::max)(from.y, to.y);
         top <= from.y + ledge_catch + lane_step + .01F; top += .1F) {
        bool good = true;
        for (float y = from.y; good && y < top; y += .1F) {
            good = thin_body_free(from.x, y, from.z);
        }
        for (float y = to.y; good && y < top; y += .1F) {
            good = thin_body_free(to.x, y, to.z);
        }
        for (int i = 0; good && i <= steps; ++i) {
            const float part = float(i) / float((std::max)(steps, 1));
            good = thin_body_free(from.x + (to.x - from.x) * part, top,
                                  from.z + (to.z - from.z) * part);
        }
        for (const float up : {.45F, 1.F, 1.55F}) {
            alignas(16) const float a[] = {from.x, top + up, from.z, 1},
                                    b[] = {to.x, top + up, to.z, 1};
            good = good && !probe_segment_both_sides(&units[0], a, b, nullptr,
                                                     nullptr, nullptr, nullptr);
        }
        if (good) {
            return true;
        }
    }
    return false;
}

// The search can only be asked between the map's events and the player's turn,
// where Flash Step asks it.
const ngb::FlashStepHooks *own_hooks;
ngb::FlashStepHooks asking_hooks;
std::function<void()> question;
void ask_in_turn(std::function<void()> ask)
{
    if (!own_hooks) {
        own_hooks = ngb::flash_step;
        asking_hooks = *own_hooks;
        asking_hooks.turn = [] {
            if (question) {
                std::exchange(question, nullptr)();
            }
            own_hooks->turn();
        };
        ngb::flash_step = &asking_hooks;
    }
    question = std::move(ask);
    for (int i = 0; question; ++i) {
        assert(i < 10);
        device_step({});
    }
}

// In microseconds, without what other programs take in between.
long long thread_time()
{
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}

struct Jumped {
    float across = 0, rise = 0; // of his feet in the air, from where he left
    Place end{};
};
// What the game's own jump does, held for as long as it can be.
Jumped jump_toward(float x, float z, int run)
{
    Jumped jumped;
    for (int i = 0; i < run; ++i) {
        device_step(toward(x, z));
    }
    const auto from = here();
    bool aloft = false;
    for (int i = 0; i < 150; ++i) {
        auto pad = toward(x, z);
        pad.bAnalogButtons[jump] = i < 30 ? 255 : 0;
        device_step(pad);
        aloft |= body_is_aloft();
        auto feet = here();
        feet.y = feet_under(feet.y);
        if (body_is_aloft()) {
            jumped.across = (std::max)(jumped.across, flat(from, feet));
            jumped.rise = (std::max)(jumped.rise, feet.y - from.y);
        } else if (aloft && body_stands()) {
            break;
        }
    }
    jumped.end = here();
    return jumped;
}
// How he gets there: after a run of so many turns, with the stick let go so
// many metres before he is over the place, with this share of the way it goes,
// and with a jump or on foot. A jump with all of the stick carries him over a
// place that is close. The last is for a floor that a slope beside him leads
// down to.
struct Try {
    int run;
    float brake;
    float push;
    bool jumps = true;
};
constexpr Try tries[] = {{0, 1, 1},    {0, .3F, 1},       {0, 1, .5F},
                         {10, 1, 1},   {10, .3F, 1},      {0, 1.8F, 1},
                         {20, .3F, 1}, {0, .3F, 1, false}};
// Whether the game itself takes him from one place to another. The stick
// points at the place all the time, also when a wall has turned him aside or he
// has flown past. Where he hangs on an edge he presses again.
bool climbs(const Place &from, const Place &to, const Try &how)
{
    const float across = flat(from, to);
    const Way way{(to.x - from.x) / across, (to.z - from.z) / across};
    if (!get_free() || !stand_at(from, way)) {
        return false;
    }
    constexpr float over = .3F;
    for (int i = 0; i < how.run + 160; ++i) {
        const auto at = here();
        const bool past = (to.x - at.x) * way.x + (to.z - at.z) * way.z < 0;
        XINPUT_GAMEPAD pad{};
        if (flat(at, to) > (past || body_stands() ? over : how.brake)) {
            pad = toward(to.x, to.z);
            pad.sThumbLX = short(float(pad.sThumbLX) * how.push);
            pad.sThumbLY = short(float(pad.sThumbLY) * how.push);
        }
        const bool hangs =
            player.move_class != MOVE_CLASS_GROUND && !body_is_aloft();
        if ((how.jumps && i >= how.run && i < how.run + 30) ||
            (hangs && i % 20 < 4)) {
            pad.bAnalogButtons[jump] = 255;
        }
        device_step(pad);
        if (i > how.run + 10 && body_stands() &&
            near(here(), to, 1, floor_step)) {
            return true;
        }
    }
    return false;
}

// He stands there, and can walk and jump on from there, all by the game.
bool lives_at(const Place &to, Way facing)
{
    if (!get_free() || !stand_at(to, facing)) {
        return false;
    }
    for (int i = 0; i < 30; ++i) {
        hold_others();
        device_step({});
    }
    const auto at = here();
    const bool stays =
        free_to_step() && flat(at, to) < .5F && std::fabs(at.y - to.y) < .2F;
    float walked = 0;
    bool jumped = false;
    for (int i = 0; i < 4 && stays; ++i) {
        if (!get_free() || !stand_at(to, facing)) {
            break;
        }
        const auto way = around16(i * 4);
        for (int j = 0; j < 20; ++j) {
            device_step(toward(to.x + way.x * 9, to.z + way.z * 9));
            walked = (std::max)(walked, flat(here(), to));
        }
        for (int j = 0; j < 24; ++j) {
            device_step(press(j > 4 && j < 10 ? jump : -1));
            jumped |= body_is_aloft();
        }
    }
    return stays && walked > .5F && jumped;
}
} // namespace

void choose_search_start()
{
    assert(flash_search_index < std::size(search_starts));
    const auto &start = search_starts[flash_search_index];
    write_start(start.map, start.stage);
}

namespace
{
// What the search gave from many places of one map.
struct Tally {
    int places = 0, searches = 0;
    int on_foot = 0, up = 0, down = 0, across = 0, stays = 0;
    int walls = 0; // a direct step would hit the stage before its minimum range
    int unknown = 0; // The events of the map cannot be known.
    int unreached = 0, inside = 0, outside = 0; // All of these are wrong.
    int shots = 0, clear = 0; // of the camera to another floor
    int probes = 0, area_tests = 0, areas = 0;
    int refused = 0; // searches that wanted to ask more than they may
    int cut_short = 0; // and that looked at no more jumps for that reason
    long long longest = 0, total = 0; // microseconds
};
// Search all around him, and add what is new to the places and the leaps.
void look_around(Tally &tally, std::vector<Place> &places,
                 std::vector<Leap> &leaps)
{
    const auto from = here();
    ++tally.places;
    for (int i = 0; i < 16; ++i) {
        const auto way = around16(i);
        const auto began = thread_time();
        SearchCost cost;
        const auto landing = landing_find({}, way, Fallback::none, &cost);
        const auto took = thread_time() - began;
        ++tally.searches;
        tally.total += took;
        tally.longest = (std::max)(tally.longest, took);
        tally.refused += cost.refused;
        tally.cut_short +=
            float(cost.probes) > float(probes_most) * jumps_part ||
            float(cost.area_tests) > float(area_tests_most) * jumps_part;
        tally.probes = (std::max)(tally.probes, cost.probes);
        tally.area_tests = (std::max)(tally.area_tests, cost.area_tests);
        tally.areas = (std::max)(tally.areas, areas_count());
        if (!landing || landing->in_place()) {
            ++(landing ? tally.stays : tally.unknown);
            for (int part = 1; part <= 5; ++part) {
                const float ahead = least_ahead * float(part) / 5;
                if (!thin_body_free(from.x + way.x * ahead, from.y,
                                    from.z + way.z * ahead)) {
                    ++tally.walls;
                    break;
                }
            }
            continue;
        }
        const auto to = landing->at;
        const float forward = (to.x - from.x) * way.x + (to.z - from.z) * way.z;
        assert(forward >= .965F * flat(from, to));
        const float rise = to.y - from.y;
        tally.inside += !thin_body_free(to.x, to.y, to.z);
        tally.outside += !stage_keeps({to.x, to.y, to.z, 1});
        if (landing->by_jump()) {
            ++(rise > floor_step    ? tally.up
               : rise < -floor_step ? tally.down
                                    : tally.across);
            tally.unreached += !air_free(from, to);
            if (std::fabs(rise) > floor_step && view_follows()) {
                ++tally.shots;
                tally.clear +=
                    view_shot_plan(from, *landing, nullptr, to.y + head_height);
            }
            if (std::none_of(leaps.begin(), leaps.end(), [&](const Leap &leap) {
                    return near(leap.to, to, 1, .5F);
                })) {
                leaps.push_back({from, to, landing->facing});
            }
        } else {
            ++tally.on_foot;
        }
        if (std::none_of(places.begin(), places.end(), [&](const Place &at) {
                return near(at, to, 1.5F, 1);
            })) {
            places.push_back(to);
        }
    }
}

// Search from here and from each place that this finds.
Tally look_everywhere(std::vector<Leap> &leaps)
{
    constexpr std::size_t places_most = 30;
    std::vector<Place> places{here()};
    Tally tally;
    for (std::size_t i = 0; i < places.size() && i < places_most; ++i) {
        if (get_free() && stand_at(places[i], {0, 1})) {
            ask_in_turn([&] { look_around(tally, places, leaps); });
        }
    }
    return tally;
}

// The game itself on the highest of them. He stands there, and can walk and
// jump on. And he gets there without Flash Step. Return the highest ledge.
float check_leaps(std::vector<Leap> &leaps)
{
    std::stable_sort(leaps.begin(), leaps.end(),
                     [](const Leap &a, const Leap &b) {
                         return a.to.y - a.from.y > b.to.y - b.from.y;
                     });
    leaps.resize((std::min)(leaps.size(), std::size_t(12)));
    const auto map = map_current;
    float highest = 0;
    for (const auto &[from, to, facing] : leaps) {
        const bool lives = lives_at(to, facing);
        int took = 0;
        while (took < int(std::size(tries)) && !climbs(from, to, tries[took])) {
            ++took;
        }
        const bool same = took < int(std::size(tries));
        std::printf("%.2f m across and %.2f up: he %s there, and by himself he "
                    "%s, on try %d\n",
                    flat(from, to), to.y - from.y,
                    lives ? "can live" : "CANNOT LIVE",
                    same ? "gets there" : "WENT ELSEWHERE", took + 1);
        std::fflush(stdout);
        // His own jump can take him to another map.
        assert(map_current == map);
        assert(lives && same);
        highest = (std::max)(highest, to.y - from.y);
    }
    return highest;
}

// The farthest of a few jumps that ended as high as they began.
void check_own_jump(const Place &home)
{
    Jumped own;
    for (int i = 0; i < 8; ++i) {
        if (!get_free() || !stand_at(home, {0, 1})) {
            continue;
        }
        const auto way = around16(i * 2);
        const auto jumped = jump_toward(home.x + way.x * 20,
                                        home.z + way.z * 20, i % 2 ? 0 : 25);
        if (std::fabs(jumped.end.y - home.y) < .1F &&
            jumped.across > own.across) {
            own = jumped;
        }
    }
    std::printf("His own jump on a level floor: %.2f m across, %.2f up\n",
                own.across, own.rise);
    // The hall of this map has room for it on every side.
    assert(flash_search_index != 4 ||
           (own.across >= jump_across && own.rise >= jump_rise));
}
} // namespace

std::vector<Leap> flash_test::find_leaps()
{
    std::vector<Leap> leaps;
    look_everywhere(leaps);
    return leaps;
}

void check_flash_search()
{
    const bool entered = enter_play();
    assert(entered);
    const auto home = here();
    std::vector<Leap> leaps;
    const auto tally = look_everywhere(leaps);
    std::printf("Map %d, %d searches from %d places: %d on foot, %d up to a "
                "ledge, %d down, %d across a gap or a rail, %d in place, %d "
                "unknown\n",
                map_current, tally.searches, tally.places, tally.on_foot,
                tally.up, tally.down, tally.across, tally.stays, tally.unknown);
    std::printf("%d through something, %d inside something, %d outside of his "
                "stage. The camera can go along to %d of %d other floors\n",
                tally.unreached, tally.inside, tally.outside, tally.clear,
                tally.shots);
    std::printf("The longest search took %lld us, the mean one %lld, and at "
                "most %d probes and %d tests of a point, with %d areas\n",
                tally.longest, tally.total / (std::max)(tally.searches, 1),
                tally.probes, tally.area_tests, tally.areas);
    std::printf("%d searches had no questions left for more jumps\n",
                tally.cut_short);
    assert(!tally.unreached && !tally.inside && !tally.outside &&
           !tally.unknown);
    // The search ends by itself, and not because it may ask no more.
    assert(!tally.refused);
    // The time says little on a busy machine, but what he asks is always the
    // same. Leave room for a map with more areas than these.
    assert(tally.area_tests && tally.area_tests * 2 < area_tests_most);
    // A wall too close for even the shortest step should stop him. Keep
    // the coverage check for the other directions.
    std::printf("%d blocked presses faced a wall within reach\n", tally.walls);
    assert((tally.stays - tally.walls) * 5 < tally.searches - tally.walls);
    const float highest = check_leaps(leaps);
    // The first map has roofs all around him, some of them hardly lower than he
    // can climb.
    assert(flash_search_index ||
           (tally.up > 40 && highest > ledge_catch - .1F));
    check_own_jump(home);
}
