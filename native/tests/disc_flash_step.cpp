// Flash Step in the first fight, from the controller. Only the game moves the
// player, his foes and the camera. The two ends that no route reaches in time
// are synthetic, and say so.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "flash_step/air.h"
#include "flash_step/areas.h"
#include "flash_step/body.h"
#include "flash_step/cues.h"
#include "flash_step/flash_step.h"
#include "flash_step/numbers.h"
#include "flash_step/view.h"
#include "flash_step_hooks.h"
#include "mac/pads.h"
#include "refusal_name.h"
#include "sound_output.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/actions.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "event/actions.h"
#include "event/conditions.h"
#include "event/event.h"
#include "game/frame.h"
#include "game/level.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/play.h"
#include "input/pad.h"
#include "item/hand.h"
#include "item/table.h"
#include "item/unit.h"
#include "character/hand.h"
#include "contact/mark.h"
#include "contact/strike.h"
#include "math/matrix_stack.h"
#include "motion/motion.h"
#include "unit/kinds.h"
#include "map/map.h"
#include "map/play.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "sound/play.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
using flash_test::attack, flash_test::throws, flash_test::Tilt;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::Phase;
using ngb::flash::Refusal;
constexpr Tilt level{}, forward{0, 32000};
// ages before placement and shortly after the whistle peaks
constexpr int hidden_age = ngb::flash::placed_at - 3;
constexpr int loud_age = ngb::flash::shown_at + 6;
static_assert(hidden_age > 0 && loud_age < ngb::flash::leaves_again_at);
} // namespace

namespace flash_test
{
XINPUT_GAMEPAD sample_of(Tilt tilt, int button)
{
    XINPUT_GAMEPAD sample{};
    sample.sThumbLX = tilt.x;
    sample.sThumbLY = tilt.y;
    if (button == step_button) {
        sample.wButtons = ngb::mac::flash_step_button;
    } else if (button >= 0) {
        sample.bAnalogButtons[button] = 255;
    }
    return sample;
}

XINPUT_GAMEPAD press(int button)
{
    return sample_of({}, button);
}

const CharacterState &state()
{
    return character_states[units[0].record];
}

const CharacterInfo &info()
{
    return character_infos[units[0].record];
}

unsigned health()
{
    return info().health_total;
}

// Whether he and all that hangs from him are drawn and heard, or none is.
bool all_shown(bool shown)
{
    bool same = true;
    for (int i = 0; i < UNITS; ++i) {
        int top = i;
        while (top && units[top].carrier < UNITS) {
            top = units[top].carrier;
        }
        if (!top && units[i].family != UNIT_NO_FAMILY) {
            same &= bool(units[i].shown) == shown &&
                    bool(units[i].sounds_and_effects_off) != shown;
        }
    }
    return same;
}

bool struck()
{
    bool found = info().struck_by[0].unit != UNIT_NONE;
    for (const auto &strike : units[0].contacts[0].strikes) {
        found |= strike.used != 0;
    }
    return found;
}

// Whether another unit stands in him, so that the game pushes the two apart.
bool crowded()
{
    bool found = false;
    for (const auto &pair : units[0].contacts[0].pairs) {
        found |= pair.used != 0;
    }
    return found;
}

// Whether the stage or an object pushed him on this step.
bool touching()
{
    bool found = false;
    for (const auto &point : units[0].contacts[0].points) {
        found |= point.used != 0;
    }
    return found;
}

// Whether a shape of his, or of something that he carries, can touch another
// unit.
bool solid()
{
    bool found = false;
    matrix_push(&matrix_base);
    for (int i = 0; i < UNITS; ++i) {
        int top = i;
        while (top && units[top].carrier < UNITS) {
            top = units[top].carrier;
        }
        for (int list = 0; !top && units[i].file && list < CONTACT_LISTS;
             ++list) {
            Vector point;
            found |= unit_contact_ops(&units[i], list) &&
                     unit_mark_points(list, &units[i], 1, &point, nullptr);
        }
    }
    matrix_pop(1);
    return found;
}

// The most that any search took, for each of its two moments. The numbers can
// be those of different searches.
static std::array<ngb::flash::SearchCost, 2> peaks;

static void add_cost(ngb::flash::Search when,
                     const ngb::flash::SearchCost &cost)
{
    auto &peak = peaks[when == ngb::flash::Search::arrival];
    peak.probes = (std::max)(peak.probes, cost.probes);
    peak.area_tests = (std::max)(peak.area_tests, cost.area_tests);
    peak.push_lists = (std::max)(peak.push_lists, cost.push_lists);
    peak.milliseconds = (std::max)(peak.milliseconds, cost.milliseconds);
    peak.refused |= cost.refused;
}

void watch_costs()
{
    ngb::flash::observe_searches(add_cost);
}

int probes_so_far()
{
    return (std::max)(peaks[0].probes, peaks[1].probes);
}

void check_costs()
{
    for (const auto &[when, peak] :
         {std::pair{"As he leaves", peaks[0]},
          std::pair{"As he is put down", peaks[1]}}) {
        std::printf("%s a search took %.3f ms, %d probes, %d area tests and %d "
                    "push lists at most\n",
                    when, peak.milliseconds, peak.probes, peak.area_tests,
                    peak.push_lists);
        assert(!peak.refused && peak.probes > 0 && peak.area_tests > 0 &&
               peak.push_lists < UNITS);
    }
}

void check_whole()
{
    // Events find his next press.
    assert(pads[player_pads[0]].press.steps == PAD_PRESS_STEPS);
    assert(all_shown(true) && units[0].move != MOVE_NONE && info().solid == 1);
}

// Each turn is a step of play or more, and each of those is one of its age.
void wait_until(int age, const XINPUT_GAMEPAD &pad)
{
    for (int turns = 0; departure().age < age; ++turns) {
        assert(departure().phase != Phase::idle && turns < age);
        device_step(pad);
    }
    assert(departure().phase != Phase::idle);
}

void wait_until_over()
{
    for (int turns = 0; departure().phase != Phase::idle; ++turns) {
        // A press can still have been waiting for its end.
        assert(turns < 3 * ngb::flash::leaves_again_at);
        device_step({});
    }
}

Tilt around(int way)
{
    const float turn = float(way) * 3.14159265F / 8;
    return {short(std::sin(turn) * 32000), short(std::cos(turn) * 32000)};
}
} // namespace flash_test

namespace
{
using namespace flash_test;
// Where the stick points in the picture before he leaves, by the angle
// that the game reads from the pad. The way that it keeps for the player is a
// turn old, and he may be turning.
Vector stick_read;
Vector stick_in(const Matrix &view)
{
    const float angle = float(play_pads[state().pad].stick_angle) *
                        (3.14159265F / float(ANGLE_TURN / 2));
    const float length = std::hypot(view._13, view._33),
                ahead = std::cos(angle) / length,
                side = std::sin(angle) / length;
    return {view._13 * ahead + view._33 * side, 0,
            view._33 * ahead - view._13 * side, 0};
}
// Where he was then.
Vector left_from;

// Where the test begins.
Vector began;
// Synthetic. The steps can lead him up to an edge or a wall.
void put_back()
{
    ngb::flash::body_put({.at = {began.x, began.y, began.z},
                          .facing = {0, 1},
                          .grounded = false});
}

// Synthetic. His opponents get their health back before each step, or the fight
// would be over before the test is.
void heal_foes()
{
    for (int i = 1; i < UNITS; ++i) {
        auto &foe = character_infos[units[i].record];
        if (units[i].family != UNIT_CHARACTER || foe.side == info().side ||
            !foe.health_total) {
            continue;
        }
        std::copy(std::begin(foe.health_max), std::end(foe.health_max),
                  std::begin(foe.health));
        foe.health_total = foe.health_max_total;
    }
}

// Press the button once, out of a run if asked. Return whether he left on that
// step. He cannot out of a stagger, and then the press may still have him leave
// before the next one of these.
bool tap(Tilt run, Tilt aim)
{
    // The last one may have run him off an edge.
    for (int i = 0; i < 40 || units[0].move_class != MOVE_CLASS_GROUND ||
                    departure().phase != Phase::idle;
         ++i) {
        assert(i < 300);
        device_step({});
    }
    assert(health());
    heal_foes();
    for (int i = 0; (run.x || run.y) && i < 15; ++i) {
        device_step(sample_of(run));
    }
    const auto left = counts().left;
    const auto view = camera_matrices.view;
    left_from = units[0].positions[0];
    const auto before = health();
    assert(all_shown(true));
    device_step(sample_of(aim, step_button));
    stick_read = stick_in(view);
    if (counts().left == left) {
        assert(all_shown(true));
        return false;
    }
    assert(counts().left == left + 1 && departure().phase == Phase::gone);
    assert(health() == before && units[0].move == MOVE_NONE &&
           all_shown(false));
    assert(departure().landing);
    return true;
}

// Press until a step leaves, since a blow can keep one from it. Return the tilt
// of that press.
Tilt leave(Tilt run = level)
{
    for (int tries = 0; tries < 32; ++tries) {
        const auto aim = tries ? around(tries * 5) : run;
        if (tap(run, aim)) {
            return aim;
        }
    }
    assert(!"No step left in 32 tries");
    return level;
}

float flat(const Vector &a, float x, float z)
{
    return std::hypot(a.x - x, a.z - z);
}

// How well he looks at a point, as a cosine.
float looks_at(const Vector &from, const Matrix &m, const Vector &at)
{
    const float x = at.x - from.x, z = at.z - from.z;
    return (x * m._31 + z * m._33) /
           (std::hypot(x, z) * std::hypot(m._31, m._33));
}

// An opponent as he stood before the step that puts the player behind him. He
// may turn in that step.
struct Stood {
    Vector at;
    Matrix matrix;
};

// On the step that puts him down: at the place, on its floor, and facing the
// opponent. Return whether that one has his back to him. Where nothing behind
// him is free, a place at his side or in front of him will do.
bool check_put(const Vector &from, const Stood &foe)
{
    const auto &landing = departure().landing;
    const auto &at = units[0].positions[0];
    if (landing->in_place()) {
        std::printf("No place was free. Back where he was, %.3f metres off\n",
                    flat(at, from.x, from.z));
        assert(flat(at, from.x, from.z) < (crowded() ? .5F : .05F));
        return false;
    }
    const float off = flat(at, landing->at.x, landing->at.z);
    std::printf("Put down %.2f metres away, %.3f off the place, %.3f off its "
                "floor, crowded %d, touching %d, probes %d",
                flat(at, from.x, from.z), off, at.y - landing->at.y, crowded(),
                touching(), flash_test::probes_so_far());
    // The game keeps him off a wall or a ledge that is this close, and out of a
    // corner both its walls do.
    const auto &floor = state().surroundings;
    assert(floor.found && off < 1.5F * ngb::flash::body_radius);
    // A sideways push on a slope also changes his height. Measure the
    // remaining error perpendicular to the floor he actually stands on.
    const auto &n = floor.ground_normal;
    const float rise = at.y - landing->at.y;
    assert(std::fabs(rise) < .1F ||
           (touching() && floor.ground_probed && n.y > 0 &&
            std::fabs(floor.ground_height) < .01F &&
            std::fabs(n.x * (at.x - landing->at.x) + n.y * rise +
                      n.z * (at.z - landing->at.z)) < .1F));
    // The search knows where every opponent is before this step, and one that
    // strikes or runs can still reach into the place in it. The game then
    // pushes the two apart, and he cannot be hit yet.
    for (const auto &pair : units[0].contacts[0].pairs) {
        const auto &other = units[pair.other];
        assert(!pair.used || other.move_subclass == MOVE_SUBCLASS_STRIKE ||
               flat(other.positions[0], other.positions[1].x,
                    other.positions[1].z) > .1F);
    }
    bool behind = false;
    if (landing->at_foe()) {
        const Vector place = {landing->at.x, landing->at.y, landing->at.z, 1};
        const float back = looks_at(foe.at, foe.matrix, place),
                    his = looks_at(place, units[0].matrices[0], foe.at);
        std::printf(", at an opponent who looks at him with cosine %.2f, and "
                    "he at the opponent with %.2f",
                    back, his);
        assert(his > .98F);
        behind = back < -.5F;
    }
    std::puts("");
    // Nothing of him came from where he was. The game has moved each history on
    // by one step since.
    for (int i = 0; i < UNIT_PARTS; ++i) {
        const auto &before = units[0].point_history[i].before;
        assert(flat(units[0].points[i], before.x, before.z) < .5F);
    }
    const auto &now = units[0].matrices[0], &last = units[0].matrices[1];
    assert(now._31 * last._31 + now._33 * last._33 > .99F);
    const auto &went = units[0].velocities[0];
    assert(std::hypot(went.x, went.z) < .5F);
    for (int age : {1, 2}) {
        for (const auto &point : units[0].contacts[age].points) {
            assert(!point.used);
        }
    }
    return behind;
}

struct Followed {
    int acted = 0; // the age at which he first did more than stand
    int action = ACTION_IDLE; // what he did then
    bool strikes = false; // and whether that was an attack
    bool behind = false;
};
// A button that goes down so that the step of play with this age reads it.
struct Press {
    int age, button;
};
// Follow one from the turn after he left until he can leave again.
Followed follow(std::initializer_list<Press> presses = {}, Tilt run = level)
{
    const auto took = health();
    const auto place = units[0].positions[0];
    const auto rest = unit_class_first_move(&units[0], MOVE_CLASS_GROUND);
    Followed followed;
    Stood foe{};
    assert(!departure().age);
    for (int age = 1; age < ngb::flash::leaves_again_at; ++age) {
        if (age == ngb::flash::placed_at && departure().foe) {
            const auto &unit = units[departure().foe->unit];
            foe = {unit.positions[0], unit.matrices[0]};
        }
        auto sample = sample_of(run);
        for (const auto &press : presses) {
            if (press.age == age) {
                sample.bAnalogButtons[press.button] = 255;
            }
        }
        device_step(sample);
        assert(departure().age == age && health() == took);
        // What an event asks when he can use a thing beside him.
        const bool uses = pads[player_pads[0]].pressed_lately & (PAD_A | PAD_X);
        if (age < ngb::flash::shown_at) {
            // Synthetic. An event that waits for a button goes on waiting. If
            // it ended it would take the press from the pad.
            Event waits{};
            const bool ended =
                action_pad_button_wait(ACTION_NOW, 0, BUTTON_A_OR_X, 1, &waits);
            assert(!ended);
            assert(!uses);
            const bool gone = age < ngb::flash::placed_at;
            assert(all_shown(false) && !struck());
            // Neither his moves nor an event can use a press at the old place.
            const auto &queue = play_pads[state().pad].queue;
            assert(queue.head == queue.tail &&
                   unit_action_open(&units[0]) == !gone);
            assert(units[0].move == (gone ? MOVE_NONE : rest));
            if (gone) {
                const auto &at = units[0].positions[0];
                // The game sets him on the floor anew on each step, and that
                // can round.
                assert(!solid() && !crowded() && at.x == place.x &&
                       at.z == place.z && std::fabs(at.y - place.y) < 1e-5F);
            } else {
                followed.behind = check_put(place, foe);
            }
        } else {
            check_whole();
            // An event finds a press of this step, but none from before he is
            // seen.
            bool pressed = false;
            for (const auto &press : presses) {
                pressed |= press.age == age &&
                           (press.button == jump || press.button == attack);
            }
            assert(age == ngb::flash::shown_at ? uses == pressed
                                               : uses || !pressed);
            // Near an opponent he may stand another way.
            if (!followed.acted && state().action != ACTION_IDLE) {
                followed.acted = age;
                followed.action = state().action;
                followed.strikes =
                    units[0].move_subclass == MOVE_SUBCLASS_STRIKE;
            }
        }
    }
    // What he does after that is the player's, such as a jump off a wall.
    assert(followed.acted || (units[0].move_class == MOVE_CLASS_GROUND &&
                              state().surroundings.found));
    return followed;
}

unsigned foes_health()
{
    unsigned sum = 0;
    for (int i = 1; i < UNITS; ++i) {
        if (units[i].family == UNIT_CHARACTER &&
            character_infos[units[i].record].side != info().side) {
            sum += character_infos[units[i].record].health_total;
        }
    }
    return sum;
}

// The port's own part of the mix. Whoever listened before goes on.
class Added
{
  public:
    Added() : before(ngb::listen({}))
    {
        ngb::listen([this](const ngb::BlankSound &blank) {
            if (before) {
                before(blank);
            }
            for (size_t i = 0; i < blank.added.size(); i += 2) {
                const double left = std::ldexp(double(blank.added[i]), -32),
                             right =
                                 std::ldexp(double(blank.added[i + 1]), -32);
                heard.push_back({left, right});
            }
        });
    }
    ~Added()
    {
        ngb::listen(std::move(before));
    }
    Added(const Added &) = delete;
    Added &operator=(const Added &) = delete;

    bool silent(size_t from) const
    {
        return std::all_of(heard.begin() + std::ptrdiff_t(from), heard.end(),
                           [](const Frame &frame) { return !frame.any(); });
    }
    // How many samples of a sound are not there from this frame on, where it
    // plays alone. Wherever it comes from, neither side has it upside down and
    // the two have its power together, less a little while they move.
    size_t missing(size_t from, const std::vector<int16_t> &sound, size_t first,
                   size_t last) const
    {
        size_t wrong = 0;
        for (size_t i = first; i < last; ++i) {
            const double due = sound[i] * level(), size = std::fabs(due);
            const auto &[left, right] = heard.at(from + i);
            wrong +=
                std::fabs(std::hypot(left, right) - size) > .04 * size + .01 ||
                left * due < 0 || right * due < 0;
        }
        return wrong;
    }
    struct Frame {
        double left, right;
        bool any() const
        {
            return left || right;
        }
    };
    std::vector<Frame> heard;
    // Another run takes the sounds away to compare the rest. It must play the
    // same turns.
    const bool taken = std::getenv("NGB_TEST_NO_ADDED_SOUND");

  private:
    static double level()
    {
        return effects_level / 100.0 *
               std::pow(10.0, ngb::flash::cue_decibels / 20);
    }
    ngb::Listener before;
};

// the whistle plays through the return, even across a frame rate change
void check_sounds(const Added &added, int change = -1)
{
    const auto cue = ngb::flash::make_cue(ngb::flash::shown_at);
    for (int i = 0; i < 90; ++i) {
        device_step({});
    }
    put_back();
    leave();
    const auto from = added.heard.size();
    int blanks = 0;
    for (int turn = 0; blanks < 100; ++turn) {
        if (turn == change) {
            (tasks_steps_made == 2 ? frame_rate_request_60
                                   : frame_rate_request_30)();
        }
        // He runs to one side and back, and the camera goes with him. On and on
        // that way he would go over an edge.
        const short run = blanks > 62 ? -32000 : blanks > 24 ? 32000 : 0;
        device_step(sample_of({run, 0}));
        blanks = int(double(added.heard.size() - from) / 800.8 + .5);
    }
    if (added.taken) {
        assert(added.silent(0));
        return;
    }
    // the second step of a picture starts on its second blank
    const size_t begin = added.heard.at(from + 1).any() ? from : from + 800;
    assert(begin == from || tasks_steps_made == 2);
    assert(!added.missing(begin, cue, 0, cue.size()));
    assert(added.silent(begin + cue.size()));
}

// opening the menu holds the remaining whistle
void check_held_sounds(const Added &added)
{
    XINPUT_GAMEPAD start{};
    start.wButtons = XINPUT_GAMEPAD_START;
    leave();
    wait_until(loud_age);
    device_step(start);
    for (int i = 0; i < 3; ++i) {
        device_step({});
    }
    const auto held = added.heard.size();
    for (int i = 0; i < 40; ++i) {
        device_step({});
    }
    assert(world_paused && added.silent(held));
    device_step(start);
    const auto closing = added.heard.size();
    for (int i = 0; i < 120; ++i) {
        device_step({});
    }
    assert(!world_paused && (added.taken || !added.silent(closing)));
    const auto &heard = added.heard;
    const auto rest =
        std::count_if(heard.begin() + std::ptrdiff_t(closing), heard.end(),
                      [](auto &frame) { return frame.any(); });
    std::printf("Held by the menu, and then heard for %zd frames more\n", rest);
    assert(added.taken || rest > 4000);
}

// Aim all around him. He lands that way or at an opponent who stands that way,
// or refuses a blocked press. Check that he is still on the floor a second
// later. Go around again until each has happened.
void check_ways()
{
    int landed = 0, at_foe = 0, behind = 0, stayed = 0, ways = 0;
    const auto seen = [&] { return landed > at_foe && behind && stayed; };
    for (int i = 0; i < 16 || (!seen() && i < 64); ++i) {
        ++ways;
        const auto before = counts().refused;
        if (!tap(level, around(i))) {
            stayed += counts().refused != before &&
                      counts().why == ngb::flash::Refusal::no_place;
            continue;
        }
        const auto returned = counts().returned;
        const auto stick = stick_read, from = left_from;
        const auto planned = *departure().landing;
        const float x = planned.at.x - from.x, z = planned.at.z - from.z;
        const float far = std::hypot(x, z);
        assert(!planned.in_place() && far >= ngb::flash::least_way);
        if (planned.at_foe()) {
            const auto &foe = units[departure().foe->unit].positions[0];
            const float to_x = foe.x - from.x, to_z = foe.z - from.z;
            assert(to_x * stick.x + to_z * stick.z >
                   .5F * std::hypot(to_x, to_z));
            ++at_foe;
        } else {
            // The camera can still be turning after a step to another floor.
            assert(planned.facing.x * stick.x + planned.facing.z * stick.z >
                   std::cos(10.F * 3.14159265F / 180));
            // He goes at most 15 degrees to a side of it, and on foot no
            // farther than most_ahead.
            assert(far < (planned.by_jump() ? ngb::flash::jump_across
                                            : ngb::flash::most_ahead) +
                             .01F &&
                   x * planned.facing.x + z * planned.facing.z > far * .965F);
        }
        behind += follow().behind;
        for (int step = 0; step < 60; ++step) {
            device_step({});
        }
        assert(counts().returned == returned + 1 && health());
        assert(units[0].move_class == MOVE_CLASS_GROUND &&
               state().surroundings.found);
        ++landed;
    }
    std::printf("Aimed %d ways. Landed %d times, %d at an opponent and %d of "
                "them behind him, and refused %d blocked presses\n",
                ways, landed, at_foe, behind, stayed);
    assert(seen());
}

// Press the button so that the step with one age reads it, and wait for the
// next one to leave. Return the age at which it did.
int leave_next(int pressed_at, Tilt aim)
{
    const auto left = counts().left;
    while (departure().phase != Phase::idle) {
        const int age = departure().age + 1;
        device_step(sample_of(aim, age == pressed_at ? step_button : -1));
        if (counts().left != left) {
            return age;
        }
    }
    return 0;
}

// A press at any age before he may leave again waits for that. At age 1 the
// button is still down from the press before.
void check_chain()
{
    using namespace ngb::flash;
    for (int age = 2; age <= leaves_again_at; ++age) {
        int next = 0;
        for (int attempt = 0; !next; ++attempt) {
            assert(attempt < 16);
            put_back();
            leave();
            const auto refused = counts().refused;
            next = leave_next(age, attempt ? around(attempt) : level);
            if (!next) {
                assert(counts().refused == refused + 1 &&
                       counts().why == Refusal::no_place);
            } else {
                assert(counts().refused == refused);
            }
        }
        std::printf("A press at age %d left at %d\n", age, next);
        assert(next == leaves_again_at);
    }
}

// Whether he did the same on the same step. Which attack a button gives him
// also depends on who stands near him.
bool alike(const Followed &a, const Followed &b)
{
    return a.acted == b.acted && a.strikes == b.strikes &&
           (a.strikes || a.action == b.action);
}

// A press while he is away acts as he is seen.
void check_kept_presses()
{
    using namespace ngb::flash;
    // What each does on the step that shows him.
    std::array<Followed, 4> did{};
    for (int button : {attack, strong, jump, throws}) {
        auto &shown = did[size_t(button)];
        for (int age : {shown_at, 1, hidden_age, placed_at}) {
            // The steps can lead him beside something that a press uses.
            put_back();
            leave();
            const auto got = follow({{age, button}});
            if (age == shown_at) {
                shown = got;
                assert(got.acted == shown_at);
            }
            std::printf("Button %d at age %d did %d at age %d\n", button, age,
                        got.action, got.acted);
            assert(alike(got, shown));
        }
    }
    assert(!alike(did[attack], did[jump]));
    // It is the newest one that counts, and one on the step that shows him
    // takes its place.
    for (int second : {placed_at, shown_at}) {
        for (int button : {attack, jump}) {
            put_back();
            leave();
            const auto got =
                follow({{hidden_age, button == jump ? attack : jump},
                        {second, button}});
            assert(alike(got, did[size_t(button)]));
        }
    }
    // The two buttons of the Ninpo mean neither of their own keys.
    const int ninpo =
        pad_actions[state().pad].buttons_high[PAD_KEY_NINPO - PAD_KEYS_LOW];
    const bool a_and_x = ninpo == PLAY_PAD_A_AND_X;
    assert(a_and_x || ninpo == int(PLAY_PAD_B_AND_Y));
    leave();
    const auto got = follow({{hidden_age, a_and_x ? jump : throws},
                             {hidden_age, a_and_x ? attack : strong}});
    assert(!got.acted);
    // Synthetic. Whatever takes him over did not ask for his press.
    leave();
    wait_until(hidden_age);
    device_step(press(jump));
    player_control_set(0);
    device_step({});
    player_control_set(1);
    assert(departure().phase == Phase::idle);
    for (int i = 0; i < 20; ++i) {
        device_step({});
        assert(state().action == ACTION_IDLE);
    }
}

// Whether he stands with nothing of a step or of a move left over.
bool at_rest()
{
    return departure().phase == Phase::idle &&
           units[0].move_class == MOVE_CLASS_GROUND &&
           state().action == ACTION_IDLE;
}

// Rest until he can begin something new.
void settle()
{
    for (int i = 0, still = 0; still < 20; ++i) {
        assert(i < 600 && health());
        device_step({});
        still = at_rest() ? still + 1 : 0;
    }
}

// What he has in his hands and on him.
std::vector<int> carried()
{
    std::vector<int> kinds;
    for (const auto &unit : units) {
        if (unit.family == UNIT_ITEM && unit.carrier == 0) {
            kinds.push_back(unit.kind);
        }
    }
    std::sort(kinds.begin(), kinds.end());
    return kinds;
}

// A press at each step of what he does himself has him leave on that step. No
// weapon stays out for it to hit with, and he has all of his own again later.
// Synthetic. No blow hits him here.
void check_moves()
{
    const struct {
        const char *what;
        int button;
        int turns; // up to the end of it, and a little more
        int held = 1;
        bool jumps = false;
        Tilt tilt{};
    } moves[] = {
        {"a light attack", attack, 42},
        {"a strong attack", strong, 60},
        {"a throw", throws, 40},
        {"a jump and its landing", jump, 60, 3},
        {"a guard", guard, 20, 60},
        {"a run", -1, 20, 0, false, forward},
        {"an attack out of a run", attack, 40, 1, false, forward},
        {"a light attack in the air", attack, 30, 1, true},
        {"a strong attack in the air", strong, 40, 1, true},
        {"a throw in the air", throws, 30, 1, true},
    };
    settle();
    const auto his = carried();
    for (const auto &move : moves) {
        int attempts = 0;
        for (int step = 1; step <= move.turns;) {
            wait_until_over();
            put_back();
            player_invulnerable_steps_raise(240);
            settle();
            assert(carried() == his);
            heal_foes();
            for (int turn = 0; move.jumps && turn < 14; ++turn) {
                device_step(press(turn < 3 ? jump : -1));
            }
            const auto held = [&](int turn) {
                return sample_of(move.tilt,
                                 turn < move.held ? move.button : -1);
            };
            for (int turn = 0; turn < step; ++turn) {
                device_step(held(turn));
            }
            auto pad = held(step);
            if (attempts) {
                const auto aim = around(attempts * 5);
                pad.sThumbLX = aim.x;
                pad.sThumbLY = aim.y;
            }
            pad.wButtons |= ngb::mac::flash_step_button;
            const auto left = counts().left, refused = counts().refused;
            device_step(pad);
            if (counts().left == left) {
                // A wall or fighter can block the landing. Replay this age
                // with a different aim and still require a real departure.
                assert(counts().refused == refused + 1 &&
                       counts().why == Refusal::no_place && all_shown(true));
                ++attempts;
                assert(attempts <= 16);
                continue;
            }
            attempts = 0;
            ++step;
            assert(counts().left == left + 1 && all_shown(false) && !solid());
            while (departure().age < ngb::flash::placed_at - 1) {
                device_step({});
                assert(!solid());
            }
        }
        std::printf("He left on each of the %d steps of %s\n", move.turns,
                    move.what);
    }
}

// Synthetic. Every state in which he may not leave, one at a time. Asking
// changes nothing.
void check_refusals()
{
    using ngb::flash::body_departure_refusal;
    settle();
    auto &unit = units[0];
    auto &his = character_states[unit.record];
    auto &most = character_infos[unit.record];
    const auto with = [](auto &field, auto value, Refusal why) {
        assert(body_departure_refusal() == Refusal::none);
        const auto was = field;
        field = static_cast<std::remove_cvref_t<decltype(field)>>(value);
        assert(body_departure_refusal() == why);
        field = was;
    };
    with(scene_pending, 64, Refusal::scene);
    with(map_next, 1, Refusal::map);
    with(movie_playing, 0, Refusal::request);
    with(world_paused, 1, Refusal::request);
    with(player_control, 0, Refusal::control);
    with(his.enabled, 0, Refusal::control);
    with(most.health_total, 0, Refusal::life);
    with(his.hold.state, HOLD_NONE + 1, Refusal::held);
    with(his.hang.hung, 1, Refusal::held);
    with(his.blow.pending, 1, Refusal::held);
    with(unit.start_move, 1, Refusal::held);
    with(unit.move_subclass, MOVE_SUBCLASS_STRUCK, Refusal::staggered);
    with(most.struck_by[0].unit, 1, Refusal::staggered);
    with(his.move_restart, 1, Refusal::state);
    // A hold on a wall, a pole or a ledge, and the water.
    for (int other : {MOVE_CLASS_HOLD_TARGET, MOVE_CLASS_KEPT_ON_REST,
                      MOVE_CLASS_AFLOAT, MOVE_CLASS_UNDERWATER}) {
        with(unit.move_class, other, Refusal::support);
    }
    with(his.surroundings.found, 0, Refusal::support);
    // The cast of a Ninpo, and what it sends out.
    with(motions[unit.record].key_set, MOTION_SLOT_FIRST + 2 * MOTION_SLOT_SPAN,
         Refusal::casts);
    const auto item =
        std::find_if(std::begin(units) + 1, std::end(units), [](auto &one) {
            return one.family == UNIT_ITEM &&
                   !item_unit_first_owner(int(&one - units));
        });
    assert(item != std::end(units));
    int spells = 0;
    for (int kind = 0; kind < ITEM_NONE; ++kind) {
        const auto *entry = item_for((unsigned short)kind);
        if (entry && ITEM_CATEGORY_BLOCKS_PAUSE(entry->category)) {
            with(item->kind, kind, Refusal::casts);
            ++spells;
        }
    }
    assert(spells);
    // A press at such a time waits, and is gone if that goes on.
    const auto left = counts().left, refused = counts().refused;
    for (int turn = 0; turn <= ngb::flash::waits_on_ground; ++turn) {
        his.move_restart = 1;
        assert(counts().refused == refused);
        device_step(press(turn ? -1 : step_button));
    }
    assert(counts().left == left && counts().refused == refused + 1 &&
           counts().why == Refusal::state);
    settle();
    assert(counts().left == left);
    std::puts("Synthetic. He did not leave out of any state that is not his "
              "own, and a press for that was gone after a while");
}

// Why he cannot leave now, as far as he can say it himself.
Refusal keeps_him()
{
    const auto why = ngb::flash::body_departure_refusal();
    return why == Refusal::none && ngb::flash::body_is_aloft()
               ? ngb::flash::air_allows()
               : why;
}

// The button on and on at a steady rate, in the fight and out of one jump after
// the other. He leaves as soon each time as he may. On the ground a longer gap
// can mean he was hit or had no landing. In the air he can also run out of
// steps or have no move to return to. A new press replaces a queued one,
// so a refusal accounts for every press since the last step.
void check_rates()
{
    for (const bool jumps : {false, true}) {
        for (int rate : {4, 6, 8, 10, 12, 15}) { // a second
            settle();
            put_back();
            // Of what he threw. No press of this button throws.
            auto thrown = character_hands[units[0].record].brought;
            auto left = counts().left, refused = counts().refused;
            int since = 0, steps = 0, even = 0, stood = 0;
            // The turns of the presses since the last step.
            std::vector<int> open;
            int presses = 0, longest = 0;
            // For how many turns one waited after the last step was over, and
            // how many were lost.
            std::map<Refusal, size_t> waited, lost;
            size_t on_wall = 0;
            bool was_down = false;
            // A blocked press no longer counts as a step. Keep the same
            // coverage of successful chains even when he runs into a wall.
            for (int turn = 0; turn < 600 || (jumps ? steps <= 15 : even <= 20);
                 ++turn) {
                assert(turn < 1800);
                heal_foes();
                if (turn % 150 == 149) {
                    put_back();
                }
                const bool down = turn * rate * 2 / 60 % 2 == 0;
                if (down && !was_down) {
                    open.push_back(turn);
                    ++presses;
                }
                was_down = down;
                auto pad = sample_of(turn / 40 % 3 ? around(turn / 8) : level,
                                     down ? step_button : -1);
                stood =
                    units[0].move_class == MOVE_CLASS_GROUND ? stood + 1 : 0;
                if (jumps && stood % 30 > 0 && stood % 30 < 4) {
                    pad.bAnalogButtons[jump] = 255;
                }
                const auto why = keeps_him();
                // The first frames of a kick off the wall still use the
                // ground class, with neither foot on the floor.
                const auto &s = state();
                const bool off_wall =
                    jumps && why == Refusal::support &&
                    (s.action == ACTION_ALIGN_SURFACE ||
                     ((s.action == ACTION_AIR_FACE_CONE ||
                       s.action == ACTION_AIR_FACE_CONE_WALL_AHEAD) &&
                      unit_move_action(&units[0], s.previous_move) ==
                          ACTION_ALIGN_SURFACE));
                device_step(pad);
                ++since;
                assert(character_hands[units[0].record].brought <= thrown);
                thrown = character_hands[units[0].record].brought;
                if (counts().left != left) {
                    left = counts().left;
                    if (!open.empty()) {
                        longest = (std::max)(longest, turn - open.front());
                        open.clear();
                    }
                    if (steps++) {
                        assert(since >= ngb::flash::leaves_again_at);
                        even += since == ngb::flash::leaves_again_at;
                    }
                    since = 0;
                } else if (!open.empty() && departure().phase == Phase::idle &&
                           counts().refused == refused) {
                    assert(why != Refusal::none);
                    ++(off_wall ? on_wall : waited[why]);
                }
                if (counts().refused != refused) {
                    refused = counts().refused;
                    lost[counts().why] += open.size();
                    open.clear();
                }
            }
            std::printf("%d presses a second%s: %d steps, %d of them %d after "
                        "the one before. Of %d presses %zu still waited at the "
                        "end",
                        rate, jumps ? " and jumps" : "", steps, even,
                        ngb::flash::leaves_again_at, presses, open.size());
            for (const auto &[why, count] : lost) {
                std::printf(", %zu were lost (%s)", count, refusal_name(why));
            }
            std::printf(", and the others were answered within %d steps",
                        longest);
            for (const auto &[why, turns] : waited) {
                std::printf(", %zu turns kept (%s)", turns, refusal_name(why));
            }
            if (on_wall) {
                std::printf(", %zu turns pushing off from a wall", on_wall);
            }
            std::puts("");
            const auto only = [&](const auto &counts, auto... reasons) {
                return std::all_of(counts.begin(), counts.end(), [&](auto &at) {
                    return ((at.first == reasons) || ...);
                });
            };
            // He can also run off the roof, and then he is in the air.
            assert(only(waited, Refusal::staggered, Refusal::spent,
                        Refusal::way_back) &&
                   (jumps || !waited.contains(Refusal::way_back)));
            assert(only(lost, Refusal::staggered, Refusal::spent,
                        Refusal::no_place));
            if (jumps) {
                // a blocked jump drops the press instead of restarting the
                // chain when he lands
                assert(steps > 15 && longest <= ngb::flash::waits_on_ground);
            } else {
                assert(even > 20);
            }
        }
    }
}

// A controller's own buttons, through the port that the app has.
class HeldController final : public ngb::mac::Controller
{
  public:
    std::optional<ngb::mac::RawPad> sample() const override
    {
        return down;
    }
    bool returns(const Controller &) const override
    {
        return false;
    }
    void rumble(uint16_t, uint16_t) override
    {
    }
    ngb::mac::RawPad down;
};

void check_controller()
{
    constexpr int right_shoulder = 4, left_shoulder = 5;
    constexpr uint16_t left_click = 0x40;
    settle();
    ngb::mac::PadPort port;
    const auto pad = std::make_shared<HeldController>();
    ngb::mac::Keys keys{};
    const auto turn = [&] {
        port_step({[&] {
                       return port.poll(keys, true, {pad},
                                        ngb::mac::Layout::flash_step);
                   },
                   nullptr});
    };
    turn();
    for (const bool typed : {false, true}) {
        wait_until_over();
        put_back();
        settle();
        const auto left = counts().left;
        if (typed) {
            keys[ngb::mac::left_shift_key] = true;
        } else {
            pad->down.pressure[right_shoulder] = 255;
        }
        turn();
        // The game sees no button.
        assert(counts().left == left + 1 && !pads[player_pads[0]].held);
        keys = {};
        pad->down = {};
        turn();
    }
    // Where the map is, or a page that says why there is none.
    settle();
    pad->down.pressure[left_shoulder] = 255;
    turn();
    assert(pads[player_pads[0]].held == PAD_BLACK);
    pad->down = {};
    for (int i = 0; ngb::flash::body_interruption_reason() != Refusal::request;
         ++i) {
        assert(i < 10);
        turn();
    }
    for (int i = 0; ngb::flash::body_interruption_reason() != Refusal::none;
         ++i) {
        assert(i < 600);
        pad->down.pressure[throws] = i % 60 < 3 ? 255 : 0;
        turn();
    }
    // The panel of the level's statistics, twice to leave it as it was.
    for (int i = 0; i < 2; ++i) {
        const auto shown = level_stats_shown;
        pad->down = {};
        turn();
        pad->down.digital = left_click;
        turn();
        assert(pads[player_pads[0]].held == (PAD_WHITE | PAD_LEFT_THUMB));
        assert(bool(level_stats_shown) != bool(shown));
    }
    std::puts("The right shoulder and the left Shift each took him away. The "
              "left shoulder asked for the map, and a click of the left stick "
              "for the statistics");
}

// Something takes over on one step of the hidden time. He must be whole when
// that step ends, and his own once it lets go.
void take_control(const Added &added, int age)
{
    leave();
    wait_until(age - 1);
    const auto given = counts().interrupted;
    player_control_set(0);
    device_step({});
    assert(counts().interrupted == given + 1 &&
           departure().phase == Phase::idle &&
           counts().why == Refusal::control);
    check_whole();
    player_control_set(1);
    // The cue ends with him, early in the next blank.
    const auto ended = added.heard.size() + ngb::flash::fade_frames;
    device_step({});
    assert(added.silent(ended));
    const auto rest = units[0].move;
    int turns = 0;
    while (units[0].move == rest) {
        assert(++turns < 10);
        device_step(press(attack));
        device_step({});
    }
    // The game withholds this button for a while after control returns.
    std::printf("Synthetic. Control taken at age %d gave him back, and he "
                "attacked %d turns after\n",
                age, turns * 2);
}

// What else would leave him without a turn if he were not whole. Only the guard
// sees the movie, or it would play. The other move is one of standing.
void ask_for_more()
{
    leave();
    wait_until(hidden_age);
    auto given = counts().interrupted;
    movie_playing = 0;
    ngb::flash_step->guard();
    movie_playing = MOVIE_NONE;
    assert(counts().interrupted == given + 1 &&
           counts().why == Refusal::request);
    check_whole();
    // At the end of the disappearance, before the next map request
    // takes its picture of the player. Only the guard sees the request.
    leave();
    wait_until(ngb::flash::placed_at - 1);
    given = counts().interrupted;
    const auto move_class = units[0].move_class;
    assert(!save_request.used);
    save_request.used = SAVE_REQUEST_WITH_SCREEN;
    ngb::flash_step->guard();
    save_request.used = 0;
    assert(counts().interrupted == given + 1 &&
           counts().why == Refusal::request &&
           departure().phase == Phase::idle);
    assert(units[0].move_class == move_class);
    check_whole();
    leave();
    wait_until(hidden_age);
    given = counts().interrupted;
    const auto next = unit_class_first_move(&units[0], MOVE_CLASS_GROUND);
    units[0].start_move = next;
    device_step({});
    assert(counts().interrupted == given + 1 && counts().why == Refusal::held);
    check_whole();
    int turns = 0;
    while (units[0].start_move != MOVE_NONE) {
        assert(++turns < 10);
        device_step({});
    }
    assert(units[0].move == next);
    std::printf("Synthetic. A movie, a save and another move that were asked "
                "for by age %d gave him back\n",
                ngb::flash::placed_at);
}

// Synthetic. Look between game turns, before units_play_step next copies the
// carrier's flags. Each field can have a different reason to be suppressed.
void check_part_flags(Unit &item)
{
    using namespace ngb::flash;
    auto &restart = play_pads[state().pad].queue_restart;
    const auto original = restart;
    const auto hide = [] { body_keep_hidden(false); };
    for (bool dropped : {false, true}) {
        for (unsigned char flag : {0, 1}) {
            item.shown = item.sounds_and_effects_off = flag;
            hide();
            hide();
            assert(!item.shown && item.sounds_and_effects_off);
            if (dropped) {
                item.carrier = UNIT_NONE;
                hide();
            }
            body_show();
            assert(item.shown == flag && item.sounds_and_effects_off == flag);
            item.carrier = 0;
        }
    }
    item.shown = 1;
    item.sounds_and_effects_off = 0;
    // A fresh occupant with the very same numbers must keep its own flags.
    hide();
    const auto fresh = std::exchange(item.fresh, 1);
    body_show();
    assert(!item.shown && item.sounds_and_effects_off);
    item.fresh = fresh;
    item.shown = 1;
    item.sounds_and_effects_off = 0;
    // Losing the player releases the surviving item, never slot 0.
    hide();
    assert(body_is_player());
    units[0].number ^= 1;
    assert(!body_is_player());
    body_lost();
    units[0].number ^= 1;
    assert(!units[0].shown && units[0].sounds_and_effects_off);
    assert(item.shown && !item.sounds_and_effects_off);
    units[0].shown = 1;
    units[0].sounds_and_effects_off = 0;
    restart = original;
    check_whole();
}

// Synthetic. Something that he carries comes off him while he is away, and then
// on the step before he is back. It is seen and heard on the next one.
void let_go()
{
    const auto item =
        std::find_if(std::begin(units) + 1, std::end(units), [](auto &unit) {
            return unit.family == UNIT_ITEM && unit.carrier == 0;
        });
    assert(item != std::end(units));
    // While he carries it the game itself has it follow him.
    item->shown = 0;
    item->sounds_and_effects_off = 1;
    device_step({});
    check_whole();
    check_part_flags(*item);
    for (int age : {hidden_age, ngb::flash::placed_at}) {
        leave();
        wait_until(age);
        assert(!item->shown && item->sounds_and_effects_off);
        const auto carrier = item->carrier;
        if (age == hidden_age) {
            // Another one in its place is not his to show.
            item->carrier = UNIT_NONE;
            item->number ^= 1;
            device_step({});
            assert(!item->shown && item->sounds_and_effects_off);
            item->number ^= 1;
            item->carrier = carrier;
            device_step({});
        }
        item->carrier = UNIT_NONE;
        device_step({});
        assert(item->shown && !item->sounds_and_effects_off);
        assert(all_shown(age == ngb::flash::placed_at));
        item->carrier = carrier;
        wait_until_over();
        check_whole();
    }
    std::printf(
        "Synthetic. Item %d was seen again as soon as he let go of it\n",
        item->kind);
}

// Synthetic. He is seen and stands again, so nothing is owed. A scene that is
// asked for now has its own cut, and the picture before it stays in its trail.
void ask_for_cut()
{
    for (int tries = 0; !tries || departure().landing->in_place(); ++tries) {
        assert(tries < 16);
        leave(around(tries * 5));
    }
    wait_until(ngb::flash::shown_at + 2);
    const auto given = counts().interrupted;
    auto &cut = camera_system.rigs[camera_system.current].cut;
    const auto was_cut = std::exchange(cut, 1);
    const auto alpha = std::exchange(screen_overlay.drawn_alpha, 1);
    ngb::flash_step->draw();
    assert(!screen_overlay.drawn_alpha);
    scene_pending = 64;
    ngb::flash_step->guard();
    scene_pending = SCENE_NONE;
    screen_overlay.drawn_alpha = 1;
    ngb::flash_step->draw();
    assert(screen_overlay.drawn_alpha == 1);
    assert(counts().interrupted == given && departure().phase == Phase::back);
    cut = was_cut;
    screen_overlay.drawn_alpha = alpha;
    wait_until_over();
    check_whole();
    std::puts("Synthetic. A scene that began after he was seen kept its trail");
}

// The request an event would make, before the map's step that answers it. The
// scene takes its picture of the world after the guard has made him whole.
void ask_for_scene()
{
    leave();
    wait_until(hidden_age);
    constexpr unsigned short scene = 64; // The one that led to this fight.
    const auto given = counts().interrupted;
    scene_pending = scene;
    device_step({});
    assert(counts().interrupted == given + 1 && counts().why == Refusal::scene);
    assert(units[0].shown && units[0].move != MOVE_NONE);
    int turns = 0;
    while (!scene_is_playing() || scene_current == SCENE_NONE) {
        assert(++turns < 600);
        device_step({});
    }
    std::printf("Synthetic. Scene %d asked for at age %d gave him back and "
                "began %d turns later\n",
                scene, hidden_age + 1, turns);
}

// Synthetic. A load or a movie holds play like this, over the whistle. It
// ends there, and nothing of it comes after.
void check_cut_sounds(const Added &added)
{
    leave();
    wait_until(loud_age);
    assert(added.taken || !added.silent(added.heard.size() - 800));
    tasks_hold(play_tasks);
    const auto ended = added.heard.size() + ngb::flash::fade_frames;
    for (int i = 0; i < 40; ++i) {
        device_step({});
    }
    tasks_release(play_tasks);
    for (int i = 0; i < 90; ++i) {
        device_step({});
    }
    assert(departure().phase == Phase::idle && added.silent(ended));
    std::puts("Synthetic. Play held without a menu ended the whistle");
}

// Synthetic. A new play makes a new player, and no sound of the last one may go
// on in it. Only the module sees him as new here, for one step.
void check_lost_sounds(const Added &added)
{
    leave();
    wait_until(loud_age);
    assert(added.taken || !added.silent(added.heard.size() - 800));
    const auto fresh = std::exchange(units[0].fresh, 1);
    ngb::flash_step->turn();
    units[0].fresh = fresh;
    const auto ended = added.heard.size() + ngb::flash::fade_frames;
    for (int i = 0; i < 60; ++i) {
        device_step({});
    }
    assert(added.silent(ended));
    std::puts("Synthetic. A new player ended the whistle");
}

// Synthetic. The last player was lost while he was away, and either hook can be
// the first to see it. The next one's presses are his own, and what the last
// one carried is seen again. Who is in his place now is not Flash Step's to
// show.
void check_lost_away()
{
    for (const auto look : {ngb::flash_step->turn, ngb::flash_step->guard}) {
        leave();
        wait_until(hidden_age);
        const auto fresh = std::exchange(units[0].fresh, 1);
        look();
        units[0].fresh = fresh;
        assert(departure().phase == Phase::idle);
        assert(!units[0].shown && units[0].sounds_and_effects_off);
        for (const auto &unit : units) {
            assert(unit.family != UNIT_ITEM || unit.carrier ||
                   (unit.shown && !unit.sounds_and_effects_off));
        }
        // Here he is still the one who was lost, so stand him up again.
        ngb::flash::body_rest(0);
        units[0].shown = 1;
        units[0].sounds_and_effects_off = 0;
        check_whole();
        device_step({});
    }
}

// Synthetic. Nor does a stick that was held since the last one's aim stay let
// go for a new player.
void check_lost_stick()
{
    // The run before the press could lead off an edge from anywhere else.
    put_back();
    const auto aim = leave(forward);
    wait_until(ngb::flash::shown_at + 1, sample_of(aim));
    assert(state().action == ACTION_IDLE);
    const auto fresh = std::exchange(units[0].fresh, 1);
    ngb::flash_step->turn();
    units[0].fresh = fresh;
    int turns = 0;
    while (state().action == ACTION_IDLE) {
        assert(++turns < 5);
        device_step(sample_of(aim));
    }
    std::printf("Synthetic. A new player ran on after %d turns\n", turns);
}
} // namespace

// the first steps of chapter one, using only the controller
// Replay four approaches from the start of the chapter by pad alone.
static void check_wall(int direction)
{
    using namespace ngb::flash;
    const auto aim = around(direction);
    if (direction == 2 || direction == 4) {
        const auto refused = counts().refused;
        for (int t = 0; t < 135; ++t) {
            const bool press = t == 70 || t == 90 || t == 110;
            device_step(sample_of(aim, press ? step_button : -1));
            assert(!counts().left && units[0].shown &&
                   !info().invulnerable_steps &&
                   departure().phase == Phase::idle);
        }
        assert(counts().refused == refused + 3 &&
               counts().why == Refusal::no_place);
        return;
    }
    assert(direction == 12 || direction == 14);
    for (int i = 0; i < (direction == 12 ? 200 : 110); ++i) {
        device_step(sample_of(forward));
    }
    bool wall = false;
    for (int t = 0; t < 53; ++t) {
        const bool leaps = (t >= 6 && t < 9) || (t >= 36 && t < 39);
        device_step(sample_of(t < 38 ? aim : level, leaps ? jump : -1));
        wall |= state().action == ACTION_ALIGN_SURFACE;
    }
    assert(wall && state().action == ACTION_AIR_FACE_CONE);
    assert(body_wall_flip());
    const auto from = units[0].positions[0];
    const auto yaw = [] {
        return std::atan2(camera.target.x - camera.position.x,
                          camera.target.z - camera.position.z);
    };
    const float before = yaw();
    for (int i = 0; i <= leaves_again_at; ++i) {
        // The flip goes straight down even with the stick toward the wall.
        device_step(sample_of(!i && direction == 14 ? aim : level,
                              i ? -1 : step_button));
        assert(!view_cut() && std::cos(yaw() - before) > .999F);
        if (i == 0 || i == placed_at) {
            assert(departure().landing);
            const auto &landing = *departure().landing;
            assert(landing.kind == LandingKind::below && landing.grounded);
            assert(landing.at.x == from.x && landing.at.z == from.z &&
                   landing.at.y < from.y);
        }
        if (i == shown_at) {
            assert(units[0].shown && departure().landing->grounded);
            const auto &at = units[0].positions[0];
            assert(std::hypot(at.x - from.x, at.z - from.z) < .1F);
            assert(view_holds({at.x, at.y, at.z}));
        }
    }
    assert(counts().left == 1 && counts().returned == 1);
}

void check_flash_start()
{
    if (const auto *direction = std::getenv("NGB_TEST_FLASH_WALL")) {
        check_wall(std::atoi(direction));
        return;
    }
    const auto &at = units[0].positions[0];
    const auto step = [&](Tilt aim) {
        const auto before = at;
        const auto facing = ngb::flash::facing();
        const auto left = counts().left;
        device_step(sample_of(aim, step_button));
        assert(counts().left == left + 1);
        assert(departure().landing && !departure().landing->in_place());
        if (!aim.x && !aim.y) {
            // switching off with Ryu hidden must let this step finish
            ngb::flash::turn_off();
            assert(ngb::flash_step);
        }
        wait_until(ngb::flash::placed_at);
        assert(info().invulnerable_steps == ngb::flash::protected_steps - 1);
        wait_until(ngb::flash::shown_at);
        assert(info().invulnerable_steps == 1);
        device_step({});
        assert(info().invulnerable_steps == 0);
        wait_until_over();
        assert(departure().landing->grounded && ngb::flash::body_stands());
        const float dx = at.x - before.x, dz = at.z - before.z;
        assert(std::hypot(dx, dz) > 2);
        if (!aim.x && !aim.y) {
            assert(dx * facing.x + dz * facing.z > 2);
        }
        std::printf("Flash Step moved %.2f m and climbed %.2f m\n",
                    std::hypot(dx, dz), at.y - before.y);
        return at.y - before.y;
    };
    step(level);
    ngb::flash::turn_off();
    assert(!ngb::flash_step);
    ngb::flash::turn_on();
    for (int run : {165, 80}) {
        for (int i = 0; i < run; ++i) {
            device_step(sample_of(forward));
        }
        const float rise = step(forward);
        assert(rise > ngb::flash::floor_step);
    }
}

void check_flash_step()
{
    watch_costs();
    const Added added;
    if (added.taken) {
        ngb::add_sound(nullptr);
    }
    began = units[0].positions[0];
    leave();
    auto got = follow();
    assert(!got.acted && got.behind);
    check_ways();
    check_kept_presses();
    check_chain();
    check_controller();
    check_refusals();
    check_moves();
    check_rates();
    leave();
    const auto before = foes_health();
    got = follow({{ngb::flash::shown_at, attack}});
    assert(got.acted == ngb::flash::shown_at);
    std::printf("Hidden for %d steps, unhurt, attacked at %d behind %d, and "
                "took %d\n",
                ngb::flash::shown_at, got.acted, got.behind,
                int(before - foes_health()));
    // A stick that is still held from the aim moves him only after a while. It
    // would have to be let go of if the camera cut, as it can at a wall.
    put_back();
    got = follow({}, leave(forward));
    std::printf("Ran on at %d\n", got.acted);
    assert(got.acted == ngb::flash::held_stick_until + 1);
    for (int age :
         {1, hidden_age, ngb::flash::placed_at - 1, ngb::flash::placed_at}) {
        take_control(added, age);
    }
    let_go();
    check_sounds(added);
    check_held_sounds(added);
    check_cut_sounds(added);
    check_lost_sounds(added);
    check_lost_away();
    check_lost_stick();
    // He comes back in the second step of a picture, and then in the first.
    for (int turns : {0, 1}) {
        check_sounds(added, turns);
        frame_rate_request_60();
        device_step({});
    }
    // Two steps to a picture.
    frame_rate_request_30();
    device_step({});
    leave();
    int hidden = 1;
    for (; !units[0].shown; ++hidden) {
        device_step({});
    }
    std::printf("Out of %d pictures at 30 a second\n", hidden - 1);
    assert(tasks_steps_made == 2 && hidden - 1 == ngb::flash::shown_at / 2);
    check_sounds(added);
    check_sounds(added, 3);
    device_step({});
    ask_for_more();
    ask_for_cut();
    check_costs();
    ask_for_scene();
}

void check_flash_unused()
{
    // The throw is the game's own, however fast it is pressed and in a jump,
    // too. None may leave, and none may even be refused.
    const bool on = ngb::flash_step;
    unsigned free = 0, lands = 0;
    int areas = 0;
    for (int turn = 0; turn < 420; ++turn) {
        XINPUT_GAMEPAD sample{};
        const int at = turn % 140;
        if (at == 10 || at == 40 || at == 44 || at == 64 || at == 88 ||
            at == 91 || at == 100 || at == 104) {
            sample = press(throws);
        } else if (at > 73 && at < 77) {
            sample = press(jump);
        } else if (at == 102) {
            sample = press(attack);
        } else if (at > 115) {
            sample.sThumbLY = 32000;
        }
        device_step(sample);
        // Asking must change nothing, so ask on every turn.
        if (on) {
            const auto move = [] {
                return std::tuple{units[0].move, units[0].move_class,
                                  units[0].move_subclass, state().action,
                                  state().action_next};
            };
            const auto before = move();
            const auto matrix = matrix_current;
            free += ngb::flash::body_departure_refusal() == Refusal::none;
            assert(move() == before &&
                   !std::memcmp(&matrix, &matrix_current, sizeof matrix));
            ngb::flash::areas_close(true); // They were forgotten in this turn.
            areas = (std::max)(areas, ngb::flash::areas_count());
            const auto foes = ngb::flash::foes_choose({});
            const auto way = ngb::flash::facing();
            const auto any = ngb::flash::Fallback::nearby;
            ngb::flash::SearchCost cost;
            const auto landing =
                ngb::flash::landing_find(foes, way, any, &cost);
            add_cost(ngb::flash::Search::departure, cost);
            lands += landing && !landing->in_place();
            // Synthetic. All the ground around him is another stage's.
            const auto stage = units[0].stage;
            const auto room = units[0].room;
            units[0].stage = STAGE_ID_NONE;
            units[0].room = ROOM_NONE;
            const auto strange = ngb::flash::landing_find({}, way, any, &cost);
            add_cost(ngb::flash::Search::departure, cost);
            units[0].stage = stage;
            units[0].room = room;
            assert(strange && strange->in_place());
        }
    }
    assert(!counts().left && !counts().refused && !counts().interrupted);
    assert(bool(free) == on);
    std::printf("No step from 24 throws. He was free to leave "
                "on %u turns and had a place on %u. At most %d areas, %d "
                "probes\n",
                free, lands, areas, peaks[0].probes);
    assert(!on ||
           (lands && areas > 0 && peaks[0].probes > 0 && !peaks[0].refused));
}
