// The game's camera while Flash Step has the player away, in the first fight.
// It measures what a player sees: where he and an opponent are in the picture,
// and how fast the view moves, for steps all around him, toward the lens, past
// it and out of a jump.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "flash_step/body.h"
#include "flash_step/flash_step.h"
#include "flash_step/landing.h"
#include "flash_step/numbers.h"
#include "flash_step/view.h"
#include "flash_step_hooks.h"
#include "mac/pads.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/move.h"
#include "character/vitals.h"
#include "collision/probe.h"
#include "game/play.h"
#include "map/link.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/transform.h"
#include "render/graphics.h"
#include "unit/part.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <optional>
#include <vector>

namespace
{
using namespace flash_test;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::Phase;
using ngb::flash::Place;
const Unit &player = units[0];

// Where a point is in the last picture. The edges are at 1.
struct Spot {
    float across, up, ahead;
    float out() const
    {
        // Behind the lens nothing is in the picture.
        return ahead > 0 ? (std::max)(std::fabs(across), std::fabs(up)) : 100;
    }
};

Spot spot(const Place &feet, float height)
{
    const Vector point = {feet.x, feet.y + height, feet.z, 1};
    Vector seen;
    matrix_transform_point(&camera_matrices.view, &seen.x, &point.x);
    const float edge =
        (std::max)(std::fabs(seen.z) * std::tan(camera.view_angle / 2), 1e-3F);
    return {seen.x / (edge * screen_aspect()), seen.y / edge, seen.z};
}

Place feet()
{
    const auto &at = player.positions[0];
    return {at.x,
            ngb::flash::body_is_aloft() ? ngb::flash::feet_under(at.y) : at.y,
            at.z};
}

constexpr float chest = 1, head = 1.8F;

// How far out the farthest of his head, chest and feet is.
float whole()
{
    const auto at = feet();
    return (std::max)({spot(at, .05F).out(), spot(at, chest).out(),
                       spot(at, head).out()});
}

const CameraRig &rig()
{
    return camera_system.rigs[camera_system.current];
}

// Which way the camera looks.
struct Sight {
    Vector eye = camera.position, target = camera.target;
    Vector way() const
    {
        Vector way;
        vector_subtract(&way, &target, &eye);
        vector_normalize(&way, &way);
        return way;
    }
};

float degrees(const Sight &from, const Sight &to)
{
    const auto a = from.way(), b = to.way();
    return std::acos((std::min)(vector_dot(&a, &b), 1.F)) / DEGREES_TO_RADIANS;
}

float apart(const Vector &a, const Vector &b)
{
    return vector_distance(&a, &b);
}

// How far in front of the eye a place is, on the level.
float ahead_of(const Sight &from, const Place &to)
{
    const auto way = from.way();
    return ((to.x - from.eye.x) * way.x + (to.z - from.eye.z) * way.z) /
           std::hypot(way.x, way.z);
}

// The stick toward one of 16 ways of the world.
struct Heading {
    float x, z;
    explicit Heading(int way)
        : x(std::sin(float(way) * HALF_TURN_RADIANS / 8)),
          z(std::cos(float(way) * HALF_TURN_RADIANS / 8))
    {
    }
    Heading(float x_, float z_)
        : x(x_ / std::hypot(x_, z_)), z(z_ / std::hypot(x_, z_))
    {
    }
    XINPUT_GAMEPAD tilt() const
    {
        const auto &at = player.positions[0];
        return toward(at.x + x * 9, at.z + z * 9);
    }
};

Heading to_lens()
{
    return {camera.position.x - player.positions[0].x,
            camera.position.z - player.positions[0].z};
}

std::optional<Heading> to_foe()
{
    const auto foes = ngb::flash::foes_choose({});
    if (foes.empty()) {
        return {};
    }
    const auto &at = units[foes[0].unit].positions[0];
    return Heading(at.x - player.positions[0].x, at.z - player.positions[0].z);
}

// One press with the stick at `aim`. Return whether a step left.
bool press_once(const Heading &aim, XINPUT_GAMEPAD &held)
{
    const auto left = counts().left;
    held = aim.tilt();
    auto pressed = held;
    pressed.wButtons |= ngb::mac::flash_step_button;
    device_step(pressed);
    return counts().left != left;
}

// The same for a step that the camera goes along with.
bool leave(const Heading &aim, XINPUT_GAMEPAD &held)
{
    if (press_once(aim, held)) {
        assert(!departure().landing->in_place());
        return true;
    }
    wait_until_over();
    return false;
}

// How an opponent stood as a step left. The place behind him goes with him and
// about him.
struct FoeStood {
    Vector at;
    float heading;
    explicit FoeStood(int unit) : at(units[unit].positions[0])
    {
        const auto &front = units[unit].matrices[0];
        heading = std::atan2(front._31, front._33);
    }
    bool changed(int unit) const
    {
        const FoeStood now(unit);
        return apart(now.at, at) > .3F ||
               std::cos(now.heading - heading) < .95F;
    }
    // Where that place is now.
    Place follow(int unit, const Place &place) const
    {
        const FoeStood now(unit);
        const float turn = now.heading - heading, sine = std::sin(turn),
                    cosine = std::cos(turn), x = place.x - at.x,
                    z = place.z - at.z;
        return {now.at.x + x * cosine + z * sine, place.y,
                now.at.z + z * cosine - x * sine};
    }
};

struct Tally {
    int landings = 0, foes = 0, framed = 0, side_by_side = 0, at_lens = 0,
        turned = 0, nearer = 0, cuts = 0;
    // Where there was no cut. How far his chest moved in the picture, if there
    // was no opponent. How far the view turned on the step that shows him,
    // without an opponent and with one. How far from the end of the shot he was
    // put down, with one.
    std::vector<float> moved, turning, turning_to_foe, missed;
    // How much more it turned on that step than on the next, without one.
    std::vector<float> jerked;
    // How far it turned from the end of the shot until he had stood for 24
    // steps, without an opponent.
    std::vector<float> settling;
    std::vector<float> easing; // on each of the last 16 of those steps
};

// Whether the stage leaves the camera this much room, and shows it its target.
bool clear_of_stage(float room)
{
    const Vector eye = {camera.position.x, camera.position.y, camera.position.z,
                        room};
    return !probe_sphere_any_sight(&eye.x) &&
           !probe_segment_any_sight(&camera.target.x, &camera.position.x);
}

float most_of(std::vector<float> all, float part)
{
    std::sort(all.begin(), all.end());
    return all[std::size_t(part * float(all.size() - 1))];
}

// Whether the stage leaves him room to run that way, on a floor.
bool open(const Heading &aim)
{
    const auto &at = player.positions[0];
    for (const float way : {.4F, .8F, 1.2F, 1.6F, 2.F}) {
        const Vector body = {at.x + aim.x * way, at.y + chest,
                             at.z + aim.z * way, .4F};
        const Vector below = {body.x, at.y - .3F, body.z, 1};
        if (probe_sphere_any(&body.x) ||
            !probe_segment_any(&body.x, &below.x)) {
            return false;
        }
    }
    return true;
}

// With the stick held on he runs the way that it pointed at the press,
// whatever the view has done since. Return whether that could be seen.
bool runs_on(const Heading &aim, const XINPUT_GAMEPAD &held)
{
    while (departure().age <= ngb::flash::held_stick_until) {
        device_step(held);
    }
    if (!open(aim)) {
        return false;
    }
    bool free = true;
    Vector from;
    for (int turn = 0; turn < 24; ++turn) {
        // He may face the other way, and turns around first.
        if (turn == 12) {
            from = player.positions[0];
        }
        device_step(held);
        // A blow or somebody in his way moves him elsewhere.
        free &= !struck() && !crowded();
    }
    if (!free) {
        return false;
    }
    const auto &at = player.positions[0];
    const float x = at.x - from.x, z = at.z - from.z, way = std::hypot(x, z);
    if (way < .25F) {
        // Something held him, so this says nothing about the stick.
        return false;
    }
    const float off =
        std::acos((std::min)((x * aim.x + z * aim.z) / way, 1.F)) /
        DEGREES_TO_RADIANS;
    const auto &choice = ngb::flash::view_shot_choice();
    std::printf("Held on after a turn of %.0f degrees%s, he ran %.2f m, %.0f "
                "degrees off\n",
                choice.turn, choice.clear ? "" : " and a cut", way, off);
    assert(off < 15);
    return true;
}

// Run on until he has been seen for 16 turns, which goes on after the step is
// over. Look at each of them.
template <class Look> void run_after_return(Look look)
{
    for (int turn = 0, seen = 0; seen < 16; ++turn) {
        assert(turn < 60);
        device_step({});
        if (departure().phase == Phase::back ||
            departure().phase == Phase::idle) {
            look(++seen);
        }
    }
}

// Press once, and watch him come back.
void land(const Heading &aim, Tally &tally, bool holds)
{
    // Elsewhere the game has it.
    if (!ngb::flash::view_follows()) {
        return;
    }
    const Sight before;
    const auto was = spot(feet(), chest);
    const float whole_was = whole();
    XINPUT_GAMEPAD held;
    if (!leave(aim, held)) {
        return;
    }
    const auto choice = ngb::flash::view_shot_choice();
    const bool foe = departure().landing->at_foe();
    const auto to = departure().landing->at;
    const FoeStood foe_was(foe ? departure().foe->unit : 0);
    // Nearer to a wall than the shot asks for, it goes on as near.
    const bool roomy = clear_of_stage(ngb::flash::shot_room);
    bool stood = true; // the opponent
    bool cut = false;
    Sight end;
    ++tally.landings;
    tally.foes += foe;
    tally.at_lens +=
        ahead_of(before, departure().landing->at) < ngb::flash::frame_ahead;
    tally.turned += choice.turn != 0;
    tally.nearer += choice.share < 1;
    for (int age = 1; age < ngb::flash::leaves_again_at; ++age) {
        const Sight last;
        const auto point = camera_system.view.point;
        device_step(holds ? held : XINPUT_GAMEPAD{});
        // The stage left it a way, so it goes that way. Only if the place was
        // taken in the meantime he comes back elsewhere, and it may cut there.
        const auto &put = departure().landing;
        cut |= rig().cut != 0;
        assert(!choice.clear || !cut ||
               (put && std::hypot(put->at.x - to.x, put->at.z - to.z) > .3F));
        if (age == ngb::flash::placed_at && foe && choice.clear) {
            tally.missed.push_back(apart(camera_system.view.point, point));
        }
        stood &= !foe ||
                 (departure().foe && !foe_was.changed(departure().foe->unit));
        if (age < ngb::flash::placed_at) {
            // What the plan promised, less what the rig's easing takes.
            assert(!choice.clear || !roomy || !stood ||
                   clear_of_stage(ngb::flash::shot_room - .05F));
            end = {};
        }
        if (age == ngb::flash::placed_at - 1 && foe && choice.clear &&
            choice.frames && stood) {
            // The end of the shot shows them side by side. An opponent who
            // turned a little has brought them closer.
            const auto &at = units[departure().foe->unit].positions[0];
            const auto its = spot({at.x, at.y, at.z}, chest),
                       his = spot(foe_was.follow(departure().foe->unit, to),
                                  chest);
            assert(its.out() < .85F && his.out() < .85F &&
                   std::fabs(its.across - his.across) > .05F);
            ++tally.side_by_side;
        }
        if (age < ngb::flash::shown_at) {
            continue;
        }
        const auto now = spot(feet(), chest);
        assert(now.out() < 1);
        tally.cuts += age == ngb::flash::shown_at && cut;
        if (!choice.clear) {
            assert(age > ngb::flash::shown_at || cut ||
                   ngb::flash::view_sees(feet()));
            continue;
        }
        if (cut) {
            continue;
        }
        // The game itself can have had its camera nearer than that.
        assert(now.ahead > (std::min)(ngb::flash::frame_ahead, was.ahead));
        // An opponent who moved can have taken the place with him.
        const auto &at = player.positions[0];
        assert(whole_was >= 1 || whole() < 1 ||
               std::hypot(at.x - to.x, at.z - to.z) > .3F);
        if (age == ngb::flash::shown_at + 1 && !foe) {
            tally.jerked.push_back(tally.turning.back() - degrees(last, {}));
        }
        if (age == ngb::flash::shown_at) {
            (foe ? tally.turning_to_foe : tally.turning)
                .push_back(degrees(last, {}));
            if (!foe) {
                tally.moved.push_back(
                    std::hypot(now.across - was.across, now.up - was.up));
            }
            if (foe && choice.frames && departure().foe) {
                const auto &at = units[departure().foe->unit].positions[0];
                const auto its = spot({at.x, at.y, at.z}, chest);
                // One who ran in the meantime can have left it.
                if (apart(at, foe_was.at) < .5F) {
                    assert(its.out() < 1);
                    ++tally.framed;
                }
            }
        }
    }
    if (holds && (choice.turn != 0 || !choice.clear)) {
        runs_on(aim, held);
    }
    if (!holds && !foe && choice.clear && !cut) {
        Sight last;
        run_after_return([&](int) {
            tally.easing.push_back(degrees(last, {}));
            last = {};
        });
        tally.settling.push_back(degrees(end, {}));
    }
}

// Where the fight began.
Vector began;

// Near one place, on his guard.
void rest(Vector &home)
{
    const auto &at = player.positions[0];
    // A held stick can have run him off an edge, and he may hang from it.
    for (int turn = 0; player.move_class == MOVE_CLASS_HOLD_TARGET; ++turn) {
        assert(turn < 300);
        device_step(press(turn % 30 < 3 ? jump : -1));
    }
    if (std::fabs(at.y - began.y) > 1) {
        // Synthetic. His opponents stay up there.
        ngb::flash::body_put({.at = {began.x, began.y, began.z},
                              .facing = {0, 1},
                              .grounded = false});
        home = began;
    }
    for (int turn = 0; turn < 60; ++turn) {
        const bool far = std::hypot(at.x - home.x, at.z - home.z) > 1.5F;
        device_step(far && turn < 40 ? toward(home.x, home.z)
                                     : press(turn < 55 ? guard : -1));
    }
    assert(health() && departure().phase == Phase::idle);
}

// The same before one try of many. The fight may have driven him into a corner
// from which none fits, so now and then go on from where the last one ended.
void rest_for(Vector &home, int tries)
{
    if (tries % 16 == 15) {
        home = player.positions[0];
    }
    rest(home);
}

// How far the game's own camera turns on each step while he runs and stops.
std::vector<float> turns_in_a_run(Vector &home)
{
    std::vector<float> turns;
    for (int i = 0; i < 16; ++i) {
        rest(home);
        const Heading way(i);
        Sight last;
        for (int step = 0; step < 60; ++step) {
            device_step(step < 35 ? way.tilt() : XINPUT_GAMEPAD{});
            turns.push_back(degrees(last, {}));
            last = {};
        }
    }
    return turns;
}

void check_ground(Vector &home)
{
    Tally tally;
    for (int i = 0; i < 80 && tally.framed < 16; ++i) {
        rest(home);
        land(to_foe().value_or(Heading(i * 3)), tally, false);
    }
    assert(tally.framed == 16);
    for (int i = 0; i < 64 || (!tally.turned && i < 200); ++i) {
        rest(home);
        // All around, and straight at the lens.
        land(i % 4 == 1 ? to_lens() : Heading(i * 3), tally, i % 4 != 0);
    }
    std::printf("%d landings, %d behind an opponent and %d at the lens. The "
                "view turned about him in %d, came nearer in %d and cut in "
                "%d\n",
                tally.landings, tally.foes, tally.at_lens, tally.turned,
                tally.nearer, tally.cuts);
    const float moved = most_of(tally.moved, .5F),
                turning = most_of(tally.turning, .5F),
                to_foe = most_of(tally.turning_to_foe, .5F),
                missed = most_of(tally.missed, .5F),
                settling = most_of(tally.settling, .9F),
                most_moved = most_of(tally.moved, .9F),
                most_turning = most_of(tally.turning, .9F),
                most_jerked = most_of(tally.jerked, .9F);
    std::printf("In half of them his chest moved %.3f of half a picture or "
                "less, and the view turned %.3f degrees or less on the step "
                "that shows him. Behind an opponent it turned %.3f, and he was "
                "put down %.2f m from the end of the shot\n",
                moved, turning, to_foe, missed);
    std::printf("In 9 of 10 without an opponent his chest moved %.3f and the "
                "view turned %.3f degrees, %.3f more than on the next step. It "
                "turned %.1f from the end of the shot until he had stood for "
                "24 steps, and %.1f at most. %d shots ended with an opponent "
                "beside him\n",
                most_moved, most_turning, most_jerked, settling,
                most_of(tally.settling, 1), tally.side_by_side);
    // While he only stands among opponents, the game's own camera turns .4
    // degrees a step and more in 1 of 10. So look for what the end of the shot
    // adds to that.
    assert(tally.side_by_side >= 8 && most_moved < .12F && most_jerked < .05F);
    // The game goes on easing its view to where it wants it at his new place.
    // It does that about as fast as it turns by itself when he runs somewhere.
    // Both change from one run to the next, by a tenth or two of a degree.
    const float easing = most_of(tally.easing, .9F),
                in_a_run = most_of(turns_in_a_run(home), .9F);
    std::printf("From when he had stood for 8 steps on, it turned %.2f degrees "
                "a step or less in 9 of 10. While he runs and stops it is "
                "%.2f\n",
                easing, in_a_run);
    assert(easing < in_a_run + .2F && settling < 14);
    // Among opponents the game's view is seldom at rest. The longer he is away,
    // the farther they go.
    assert(tally.turned && moved < .07F && turning < .3F && to_foe < .1F &&
           missed < .02F * ngb::flash::shown_at);
    assert(tally.cuts * 10 < tally.landings);
}

// Synthetic. The game asks for its first view of him in the middle of a shot,
// and cuts to it. The stick stays where it aimed.
void check_held_stick(Vector &home)
{
    int ran = 0;
    for (int i = 0; i < 240 && ran < 2; ++i) {
        rest_for(home, i);
        const Heading aim(i * 3);
        XINPUT_GAMEPAD held;
        if (!ngb::flash::view_follows() || !leave(aim, held)) {
            continue;
        }
        while (departure().age < ngb::flash::placed_at / 2) {
            device_step(held);
        }
        const Sight before;
        camera_rig_request(camera_system.current, nullptr, CAMERA_MODE_START);
        device_step(held);
        // Only another view can mislead the stick.
        ran += degrees(before, {}) > 20 && runs_on(aim, held);
        wait_until_over();
    }
    std::printf("Synthetic. The view cut to another, and %d times he ran on "
                "the way that he had aimed\n",
                ran);
    assert(ran == 2);
}

// Put the camera so close that he will land past its eye, or against it.
void stand_close()
{
    auto &rig = camera_system.rigs[camera_system.current];
    const auto at = feet();
    const Vector middle = {at.x, at.y + chest, at.z, 1};
    for (auto *pose :
         {&rig.pose, &rig.goal, &rig.pose_before, &rig.goal_before}) {
        Vector way;
        vector_subtract(&way, &pose->eye, &middle);
        vector_set_length(&way, &way, 2.2F);
        vector_add(&pose->eye, &middle, &way);
    }
    device_step({});
}

// Synthetic. The camera stands so close that he lands past its eye, or less
// than a metre in front of it. It goes along all the same.
void check_past_lens(Vector &home)
{
    int landings = 0;
    for (int tries = 0; tries < 160 && landings < 4; ++tries) {
        rest_for(home, tries);
        stand_close();
        const Sight before;
        const auto was = spot(feet(), chest);
        XINPUT_GAMEPAD held;
        if (!leave(to_lens(), held) || !ngb::flash::view_shot_choice().clear ||
            ahead_of(before, departure().landing->at) > 1) {
            wait_until_over();
            continue;
        }
        const auto to = departure().landing->at;
        const bool behind = departure().landing->at_foe();
        const int foe = behind ? departure().foe->unit : 0;
        const FoeStood foe_was(foe);
        bool cut = false;
        while (departure().age < ngb::flash::shown_at) {
            device_step({});
            cut |= rig().cut;
        }
        if (cut) {
            // From this near, an opponent who moves can take the place behind
            // him out of the picture, and so can one who turns. And whoever
            // left from out of the picture is not in it at the end of the shot.
            // Nothing else may cut.
            const auto &put = departure().landing->at;
            assert(was.out() >= 1 ||
                   std::hypot(put.x - to.x, put.z - to.z) > .3F ||
                   (behind && foe_was.changed(foe)));
            wait_until_over();
            continue;
        }
        const auto now = spot(feet(), chest);
        std::printf("Synthetic. At the lens or past it, and no cut. His chest "
                    "was %.2f, "
                    "%.2f and is %.2f, %.2f\n",
                    was.across, was.up, now.across, now.up);
        ++landings;
        wait_until_over();
    }
    assert(landings == 4);
}

// Out of a jump the game's camera looks up to him from below, so that his head
// would be over the edge. The jump goes on once he is seen, so the camera has
// to allow for the rest of his climb as well.
void check_jumps(Vector &home)
{
    int landings = 0, elsewhere = 0, stayed = 0;
    float most = 0, most_later = 0, most_stayed = 0;
    std::vector<float> risen; // how high his head is after a rise
    for (int i = 0; i < 40 && landings < 12; ++i) {
        rest_for(home, i);
        for (int turn = 0; turn < 8; ++turn) {
            device_step(press(turn < 3 ? jump : -1));
        }
        XINPUT_GAMEPAD held;
        if (!ngb::flash::view_follows() || !press_once(Heading(i * 3), held)) {
            continue;
        }
        // Back where he left he has to stay in the picture as well.
        const bool stays = departure().landing->in_place();
        const auto choice = ngb::flash::view_shot_choice();
        const auto to = departure().landing->at;
        float out = 0, up = 0, shown = 0;
        run_after_return([&](int seen) {
            const auto now = spot(feet(), head);
            if (stays || choice.clear) {
                out = (std::max)(out, now.out());
            }
            if (seen == 1) {
                up = now.up;
                shown = out;
            }
        });
        assert(out < 1);
        most_later = (std::max)(most_later, out);
        if (stays) {
            most_stayed = (std::max)(most_stayed, shown);
            ++stayed;
            continue;
        }
        const auto &put = departure().landing->at;
        if (std::hypot(put.x - to.x, put.z - to.z) > .3F) {
            // Somebody took the place in the meantime.
            ++elsewhere;
            continue;
        }
        most = (std::max)(most, shown);
        landings += choice.clear;
        if (choice.clear && choice.rise > 0) {
            risen.push_back(up);
        }
    }
    assert(landings == 12 && !risen.empty());
    const float half = most_of(risen, .5F);
    std::printf("Out of %d jumps his head was at most %.2f out as he was seen. "
                "The camera rose in %zu, and in half of them his head came to "
                "%.2f up or less. %d more ended elsewhere than planned, and %d "
                "where he left, at most %.2f out. As the jumps went on it was "
                "at most %.2f\n",
                landings, most, risen.size(), half, elsewhere, stayed,
                most_stayed, most_later);
    assert(most_stayed < ngb::flash::frame_inside);
    // The camera also has to allow for his climb on the step of the press.
    assert(most < ngb::flash::frame_inside &&
           half < ngb::flash::head_most + .02F);
}

// Ways out of the map on all four sides of him, a little off so that he is in
// none, for as long as this lives.
class Hemmed
{
    LinkBox were[LINK_BOXES];

  public:
    Hemmed()
    {
        std::copy(std::begin(exit_boxes), std::end(exit_boxes), were);
        auto *box = exit_boxes;
        while (box->key != MAP_NONE) {
            ++box;
        }
        assert(box + 4 < std::end(exit_boxes));
        const auto &at = player.positions[0];
        constexpr float off = .5F, size = 40;
        for (int side = 0; side < 4; ++side, ++box) {
            const float x = side < 2 ? float(side * 2 - 1) : 0,
                        z = side < 2 ? 0 : float(side * 2 - 5);
            // The game finds no link for this key, so he can touch it.
            *box = {};
            box->key = MAP_NONE - 1;
            matrix_identity(&box->inverse);
            box->extent.size = {size, size, size, 0};
            // Its near face is this far from him, and its middle ahead of him.
            box->extent.corner = {at.x + x * (off + size / 2) - size / 2,
                                  at.y - size / 2,
                                  at.z + z * (off + size / 2) - size / 2, 1};
        }
        box->key = MAP_NONE;
    }
    ~Hemmed()
    {
        std::copy(std::begin(were), std::end(were), exit_boxes);
    }
    Hemmed(const Hemmed &) = delete;
    Hemmed &operator=(const Hemmed &) = delete;
};

// synthetic exits block every way out of a jump
// the press must leave his motion alone, even on the next turn
void check_blocked_jumps(Vector &home)
{
    int blocked = 0;
    for (int i = 0; i < 40 && blocked < 12; ++i) {
        rest_for(home, i);
        for (int turn = 0; turn < 6 + i % 12; ++turn) {
            device_step(press(turn < 3 ? jump : -1));
        }
        if (!ngb::flash::body_is_aloft() ||
            ngb::flash::body_departure_refusal() != ngb::flash::Refusal::none) {
            continue;
        }
        const auto before = counts();
        XINPUT_GAMEPAD held;
        {
            const Hemmed hemmed;
            assert(!press_once(Heading(i * 3), held));
        }
        assert(counts().refused == before.refused + 1 &&
               counts().why == ngb::flash::Refusal::no_place);
        assert(player.shown && player.move != MOVE_NONE);
        device_step({});
        assert(counts().left == before.left && player.shown);
        ++blocked;
    }
    assert(blocked == 12);
}

// Synthetic. The world stops in the middle of a shot, and the camera's step
// goes on without it. The menu does not open while he is away, but the game can
// stop the world by itself. The camera waits where it is, and then flies on to
// the end.
void check_pause(Vector &home)
{
    XINPUT_GAMEPAD held;
    for (int i = 0;; ++i) {
        assert(i < 20);
        rest(home);
        if (ngb::flash::view_follows() && leave(Heading(i * 3), held) &&
            ngb::flash::view_shot_choice().clear) {
            break;
        }
        wait_until_over();
    }
    wait_until(ngb::flash::placed_at / 2);
    const auto stop = [] {
        world_paused = 1;
        camera_rigs_step();
        world_paused = 0;
    };
    // The game had moved it a little on from the shot, and does not now.
    const Sight before;
    stop();
    const Sight stopped;
    const float first = (std::max)(apart(stopped.eye, before.eye),
                                   apart(stopped.target, before.target));
    const auto at = rig().modes.held_target;
    float moved = 0;
    for (int step = 1; step < 30; ++step) {
        stop();
        moved = (std::max)({moved, apart(camera.position, stopped.eye),
                            apart(camera.target, stopped.target),
                            apart(rig().modes.held_target, at)});
    }
    while (departure().age < ngb::flash::shown_at) {
        device_step({});
        assert(!rig().cut);
    }
    std::printf("Synthetic. In a pause of 30 steps the camera moved %.4f m on "
                "the first and %.4f m after it\n",
                first, moved);
    assert(first < .2F && moved < .001F && spot(feet(), chest).out() < 1);
    wait_until_over();
}

// Synthetic. The events ask about so many places on the next step that he may
// cross none, so he comes back where he left. The camera has gone ahead. It may
// still see him from there, but not after a step away from a lens that was
// close, since then it has gone past him. So it has to cut back to him.
void check_lost(Vector &home)
{
    int stayed = 0, cuts = 0;
    for (int tries = 0; tries < 40 && !(cuts && stayed > cuts); ++tries) {
        rest_for(home, tries);
        const bool past = tries % 2;
        if (past) {
            stand_close();
        }
        const auto lens = to_lens();
        XINPUT_GAMEPAD held;
        if (!ngb::flash::view_follows() ||
            !leave(past ? Heading(-lens.x, -lens.z) : Heading(tries * 3),
                   held)) {
            continue;
        }
        const bool clear = ngb::flash::view_shot_choice().clear;
        wait_until(ngb::flash::placed_at - 1);
        for (int i = 0; i <= ngb::flash::areas_most; ++i) {
            ngb::flash_step->near_point({float(i), 0, 0, 1}, 1);
        }
        wait_until(ngb::flash::placed_at);
        assert(departure().landing->in_place());
        // The game itself can have cut to him just now.
        const bool sees = rig().cut || ngb::flash::view_sees(feet());
        ++stayed;
        while (departure().age < ngb::flash::leaves_again_at) {
            device_step({});
            const bool shown = departure().age == ngb::flash::shown_at;
            // Not without need, and never so that he is out of the picture.
            assert(!shown || !clear || bool(rig().cut) != sees);
            cuts += shown && clear && rig().cut;
            // After its cut the game's own camera looks for room by itself.
            assert(!shown || spot(feet(), chest).out() < 1);
        }
    }
    std::printf("Synthetic. No place was left %d times, and the camera had to "
                "cut back to him in %d\n",
                stayed, cuts);
    // At some clocks the camera sees him from wherever it went.
    assert(stayed > cuts);
}

// Synthetic. The camera stands nearer to a wall than a shot asks for, as the
// game rests it in a corridor. It has a way from there too.
void check_near_wall(Vector &home)
{
    using namespace ngb::flash;
    rest(home);
    auto &now = camera_system.rigs[camera_system.current];
    const auto kept = now.pose;
    const auto &at = player.positions[0];
    int plans = 0, clear = 0;
    for (int way = 0; way < 64; ++way) {
        const float turn = float(way) * HALF_TURN_RADIANS / 32;
        const Vector middle = {at.x, at.y + ::chest, at.z, 1};
        // Go out from him to the first place that is so near to the stage.
        for (float out = shot_least; out < 9; out += .05F) {
            Vector eye = {at.x + std::sin(turn) * out, at.y + 1.8F,
                          at.z + std::cos(turn) * out, shot_room};
            if (probe_segment_any_sight(&middle.x, &eye.x)) {
                break;
            }
            if (!probe_sphere_any_sight(&eye.x)) {
                continue;
            }
            eye.w = .2F;
            if (probe_sphere_any_sight(&eye.x)) {
                break;
            }
            vector_copy3(&now.pose.eye, &eye);
            vector_copy3(&now.pose.target, &middle);
            for (int i = 0; i < 16; ++i) {
                const Heading aim(i);
                if (!open(aim)) {
                    continue;
                }
                Landing to{};
                to.at = {at.x + aim.x * 2, at.y, at.z + aim.z * 2};
                to.grounded = true;
                ++plans;
                clear += view_shot_plan({at.x, at.y, at.z}, to, nullptr,
                                        at.y + head_height);
            }
            break;
        }
    }
    now.pose = kept;
    std::printf("Synthetic. From near a wall the camera had a way in %d of %d "
                "plans\n",
                clear, plans);
    assert(plans >= 16 && clear * 10 > plans * 9);
}

// Give him the camera back, and wait for the end of a step.
void end_step()
{
    camera_rig_request(camera_system.current, nullptr, CAMERA_MODE_START);
    wait_until_over();
}

// Press until a step leaves toward the lens. Call `ready` before each try.
template <class Ready> void leave_for_lens(Vector &home, Ready ready)
{
    for (int tries = 0; tries < 60; ++tries) {
        rest(home);
        ready();
        XINPUT_GAMEPAD held;
        if (press_once(to_lens(), held)) {
            return;
        }
        end_step();
    }
    assert(!"No such step left in 60 tries");
}

// Synthetic. A room, an event or a script can have the camera for itself. Then
// a step moves neither it nor its point, and does not frame him anew. He lands
// inside its picture, or where he left.
void check_left_alone(Vector &home)
{
    using namespace ngb::flash;
    int landed = 0, stayed = 0;
    for (int i = 0; i < 16 || (!(landed && stayed) && i < 60); ++i) {
        rest(home);
        // It stands still, as in a room with a fixed one, once it has coasted
        // to rest.
        camera_rig_request(camera_system.current, nullptr, CAMERA_MODE_IDLE);
        // Its point goes on to him for a while longer.
        auto last = camera_system.view.point;
        for (int turn = 0;
             turn < 60 || apart(camera_system.view.point, last) > .001F;
             ++turn) {
            assert(turn < 600);
            last = camera_system.view.point;
            device_step({});
        }
        const Sight before;
        XINPUT_GAMEPAD held;
        const auto refused = counts().refused;
        if (press_once(i % 2 ? to_lens() : Heading(i * 3), held)) {
            const auto landing = *departure().landing;
            const Place to = {landing.at.x, landing_feet(landing),
                              landing.at.z};
            ++landed;
            assert(!landing.in_place() &&
                   (spot(to, ::chest).out() < picture_inside &&
                    spot(to, ::head).out() < picture_inside &&
                    spot(to, ::chest).ahead > frame_ahead));
            // The game keeps the point on his middle. Its height goes with his
            // pose, as when he leaves a low stance, and a step adds nothing.
            const auto point = camera_system.view.point;
            for (int age = 0;; ++age) {
                wait_until(age);
                Vector middle;
                unit_focus_point(&middle, 0);
                const auto &now = camera_system.view.point;
                assert(apart(now, middle) < .001F);
                assert(age >= placed_at ||
                       std::hypot(now.x - point.x, now.z - point.z) < .05F);
                if (age == shown_at + 2) {
                    break;
                }
            }
            assert(rig().mode == CAMERA_MODE_IDLE && !rig().request_pending &&
                   apart(camera.position, before.eye) < .01F &&
                   apart(camera.target, before.target) < .01F);
        } else if (counts().refused != refused &&
                   counts().why == Refusal::no_place) {
            assert(player.shown && departure().phase == Phase::idle);
            ++stayed;
        }
        end_step();
    }
    assert(landed && stayed);
    // It follows somebody else.
    int other = 0;
    leave_for_lens(home, [&] {
        for (other = 1; units[other].family != UNIT_CHARACTER;) {
            ++other;
            assert(other < UNITS);
        }
        camera_subject_set(&units[other], CAMERA_SUBJECT_FOCUS_PART);
        device_step({});
    });
    wait_until(shown_at + 2);
    assert(camera_system.subject.unit == other &&
           rig().mode == CAMERA_MODE_FOLLOW && !rig().request_pending);
    end_step();
    // It is asked for something else just before he is seen.
    leave_for_lens(home, [] {});
    wait_until(placed_at);
    camera_rig_request(camera_system.current, nullptr, CAMERA_MODE_IDLE);
    wait_until(shown_at + 2);
    assert(rig().mode == CAMERA_MODE_IDLE && !rig().request_pending);
    end_step();
    std::printf("Synthetic. A camera that stood still, one that followed "
                "another and one that was asked for something else were left "
                "alone. Before the first he landed in the picture %d times, "
                "and refused %d blocked presses\n",
                landed, stayed);
}
} // namespace

void check_flash_camera()
{
    watch_costs();
    // The game's own way to keep him alive. The fight would end a longer test.
    damage_guard = DAMAGE_GUARD_RYU;
    auto home = began = player.positions[0];
    // First, from the same place at every clock.
    check_near_wall(home);
    check_held_stick(home);
    check_ground(home);
    check_past_lens(home);
    check_pause(home);
    check_lost(home);
    check_left_alone(home);
    check_jumps(home);
    check_blocked_jumps(home);
    check_costs();
}
