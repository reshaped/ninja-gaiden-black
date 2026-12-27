// A charge of the sword and a jump go on through Flash Step. In the first
// fight, from the controller alone. Only the game moves the player and his
// foes, and nothing here writes to it. Given a path for a new MP4 file, each
// also films its run, and then it goes on after what fails.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "video_recorder.h"
#include "app/picture.h"
#include "flash_step/flash_step.h"
#include "flash_step/numbers.h"
#include "mac/pads.h"
#include "character/actions.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "effect/effect.h"
#include "motion/motion.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "save/saved_game.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

namespace
{
using namespace flash_test;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::leaves_again_at;
using ngb::flash::Phase;
using ngb::flash::placed_at;
using ngb::flash::shown_at;
const Unit &player = units[0];

std::optional<VideoRecorder> film;
int filmed; // sixtieths of a second
int failures;

void open_film()
{
    if (!picture_path) {
        return;
    }
    if (!picture_device()) {
        std::exit(77);
    }
    stream_pictures = true;
    device_step({});
    film.emplace(picture_path, NGB_SHADER_DIRECTORY);
}

void close_film()
{
    if (film) {
        film->finish();
    }
    std::printf("%d checks failed\n", failures);
    assert(film || !failures);
}

// One turn of the game, and its picture.
void turn(const XINPUT_GAMEPAD &pad)
{
    const auto left = counts().left;
    device_step(pad);
    if (!film) {
        return;
    }
    film->append(latest_picture(), tasks_steps_made);
    filmed += tasks_steps_made;
    if (counts().left != left) {
        std::printf("%6.2f s  He leaves\n", filmed / 60.0);
    }
}

void expect(bool right, const char *what)
{
    if (!right) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

XINPUT_GAMEPAD with_step(XINPUT_GAMEPAD pad)
{
    pad.wButtons |= ngb::mac::flash_step_button;
    return pad;
}

bool stands()
{
    return player.move_class == MOVE_CLASS_GROUND && state().surroundings.found;
}

// On his guard, or his foes would end the test. Then let go, or he would roll.
void rest()
{
    for (int i = 0, still = 0; still < 45; still = stands() ? still + 1 : 0) {
        assert(++i < 600 && health());
        turn(still < 35 ? press(guard) : XINPUT_GAMEPAD{});
    }
}

bool opponent(const Unit &unit)
{
    return &unit != &player && unit.family == UNIT_CHARACTER &&
           unit.record < CHARACTERS && unit.shown &&
           character_infos[unit.record].side != info().side &&
           character_infos[unit.record].health_total;
}

// Walk until an opponent on his floor is well within reach of a step.
void approach()
{
    const auto &at = player.positions[0];
    for (int i = 0; i < 180; ++i) {
        const Vector *nearest = nullptr;
        float least = 1e9F;
        for (const auto &unit : units) {
            const auto &his = unit.positions[0];
            const float across = std::hypot(his.x - at.x, his.z - at.z);
            if (opponent(unit) && std::fabs(his.y - at.y) < 1 &&
                across < least) {
                least = across;
                nearest = &his;
            }
        }
        if (least < ngb::flash::foe_across - 1.5F) {
            return;
        }
        turn(nearest ? toward(nearest->x, nearest->z) : press(guard));
    }
}

bool charges()
{
    return state().action == ACTION_CHARGE;
}

// Hold the strong attack until he has charged for so many steps. A blow can
// keep him from it.
bool charge_up(int steps)
{
    for (int i = 0; i < steps + 60; ++i) {
        turn(press(strong));
        if (charges() && saved_game.charge_steps >= steps) {
            return true;
        }
    }
    return false;
}

// Charge on to the first level, through as many steps as it takes. His foes
// cannot hit him for a while after each. Return how many.
std::optional<int> charge_through()
{
    const auto left = counts().left;
    int steps = 0;
    for (int i = 0; i < 400; ++i) {
        const auto phase = departure().phase;
        if (phase == Phase::idle && saved_game.charge) {
            return int(counts().left - left);
        }
        if (phase != Phase::gone && phase != Phase::placed) {
            if (!charges()) {
                std::printf("The charge was at step %d. At age %d after %d "
                            "steps it is gone\n",
                            steps, departure().age, int(counts().left - left));
                return {};
            }
            steps = saved_game.charge_steps;
        }
        const bool again = phase == Phase::idle;
        turn(again ? with_step(press(strong)) : press(strong));
    }
    return {};
}

struct ChargeCase {
    const char *what;
    bool lets_go; // while he is away
};

// How far from him the farthest spark of his charge is, and the farthest burst
// around him, or 0 without one.
struct Sparks {
    float streak = 0, burst = 0;
};
Sparks sparks()
{
    const auto distance = [](const Vector &at) {
        const auto &his = player.positions[0];
        return std::hypot(at.x - his.x, at.y - his.y, at.z - his.z);
    };
    Sparks result;
    for (auto *spark = trail_particles->first; spark; spark = spark->next) {
        if (spark->kind == EFFECT_STREAKS && spark->visible &&
            (spark->mesh == EFFECT_STREAKS_CHARGE_RISING ||
             spark->mesh == EFFECT_STREAKS_CHARGE_FULL)) {
            result.streak =
                (std::max)(result.streak, distance(spark->position));
        }
    }
    for (const auto &effect : effects) {
        if (effect.kind == EFFECT_IMPACT && effect.unit == &player) {
            result.burst = (std::max)(result.burst, distance(effect.position));
        }
    }
    return result;
}

// Return whether he came to stand behind an opponent.
bool step_behind(const ChargeCase &charge)
{
    rest();
    approach();
    if (!charge_up(45)) {
        std::puts("A blow ended the charge");
        return false;
    }
    const auto through = charge_through();
    if (!through) {
        return false;
    }
    std::printf("%d steps while it rose to level %d\n", *through,
                saved_game.charge);
    const auto move = player.move;
    const int level = saved_game.charge, steps = saved_game.charge_steps;
    const float clock = motions[0].clock;
    const auto returned = counts().returned;
    turn(with_step(press(strong)));
    if (departure().phase != Phase::gone || !departure().foe ||
        !departure().landing->at_foe()) {
        for (int i = 0; departure().phase != Phase::idle && i < 60; ++i) {
            turn({});
        }
        std::puts("He found no way behind an opponent");
        return false;
    }
    const int foe = departure().foe->unit;
    const auto foe_health = [&] {
        return character_infos[units[foe].record].health_total;
    };
    bool same_level = saved_game.charge == level;
    while (departure().age < shown_at - 1) {
        const auto left = sparks();
        const auto from = player.positions[0];
        turn(press(charge.lets_go && departure().age >= 3 ? -1 : strong));
        same_level &= saved_game.charge == level;
        assert(all_shown(false));
        if (departure().age == placed_at) {
            const auto &to = player.positions[0];
            const auto along = sparks();
            std::printf("Put down %.2f m away. The farthest spark was %.2f m "
                        "from him and is %.2f m, and the farthest burst %.2f m "
                        "and %.2f m\n",
                        std::hypot(to.x - from.x, to.y - from.y, to.z - from.z),
                        left.streak, along.streak, left.burst, along.burst);
            // A spark flies on by 0.25 m a step at most.
            expect(along.streak < left.streak + .3F &&
                       along.burst < left.burst + .3F,
                   "The sparks of the charge come along");
        }
    }
    const int away_level = saved_game.charge;
    const auto before = foe_health();
    turn(press(charge.lets_go ? -1 : strong));
    if (counts().returned != returned + 1 || !departure().landing->at_foe()) {
        std::puts("The opponent was gone from there");
        return false;
    }
    assert(departure().age == shown_at && all_shown(true));
    const Vector &at = player.positions[0], &his = units[foe].positions[0];
    const float x = his.x - at.x, z = his.z - at.z;
    const bool faces =
        x * player.matrices[0]._31 + z * player.matrices[0]._33 > 0;
    const bool behind =
        x * units[foe].matrices[0]._31 + z * units[foe].matrices[0]._33 > 0;
    std::printf(
        "%s: he left at level %d, step %d, clock %.0f. While away level "
        "%d. Back: %s, level %d, step %d, clock %.0f, %s him\n",
        charge.what, level, steps, clock, away_level,
        charges() ? "he charges" : "no charge", saved_game.charge,
        saved_game.charge_steps, motions[0].clock,
        behind ? "behind" : "beside");
    expect(same_level, "The level stays while he is away");
    expect(faces, "He faces the opponent");
    if (charge.lets_go) {
        // The game lets him on this step, and starts what follows a charge.
        expect(player.move != MOVE_NONE && player.move != move &&
                   player.move_before_last == move &&
                   player.move_subclass == MOVE_SUBCLASS_STRIKE,
               "He releases the charge on the step that shows him");
    } else {
        expect(charges() && player.move == move, "He charges on");
        expect(!character_infos[player.record].invulnerable_steps,
               "He can be hit as soon as he charges on");
        expect(saved_game.charge == level &&
                   saved_game.charge_steps == (std::min)(steps + 1, 220),
               "The charge goes on from its step");
        expect(motions[0].clock == clock + 1 || motions[0].clock < clock,
               "The motion goes on from its point");
        // A little longer, and then let go.
        bool kept = true;
        for (int i = 0; i < 6; ++i) {
            turn(press(strong));
            kept &= charges();
        }
        expect(kept, "He never left the charge");
        expect(saved_game.charge >= level, "The level is not lower");
        turn({});
        expect(!charges() && player.move_subclass == MOVE_SUBCLASS_STRIKE,
               "He releases the charge");
    }
    int hit_after = 0;
    for (int i = 1; i <= 60 && !hit_after; ++i) {
        turn({});
        if (foe_health() < before) {
            hit_after = i;
        }
    }
    std::printf("The opponent had %u and has %u, after %d turns\n",
                unsigned(before), unsigned(foe_health()), hit_after);
    expect(hit_after, "The release hits the one he stepped behind");
    return true;
}

// The way of 16 around him on which the fewest opponents are, from one on. Then
// a step out of a jump should reach the floor in that direction.
Tilt alone(int first)
{
    const auto &at = player.positions[0];
    XINPUT_GAMEPAD best{};
    float least = 2;
    for (int i = 0; i < 16; ++i) {
        const float turned = float(first + i) * 3.14159265F / 8;
        const float x = std::sin(turned), z = std::cos(turned);
        float most = ngb::flash::foe_cone - .2F;
        for (const auto &unit : units) {
            if (!opponent(unit)) {
                continue;
            }
            const float a = unit.positions[0].x - at.x,
                        b = unit.positions[0].z - at.z;
            const float across = std::hypot(a, b);
            if (across < 2 * ngb::flash::foe_across) {
                most = (std::max)(most, (a * x + b * z) / across);
            }
        }
        if (most < least) {
            least = most;
            best = toward(at.x + x, at.z + z);
        }
    }
    return {best.sThumbLX, best.sThumbLY};
}

// aim away from the fight while rising, near the apex and while falling
bool jump_to_floor(int way, int age)
{
    rest();
    const auto run = alone(way);
    for (int i = 0; i < 12; ++i) {
        turn(sample_of(run));
    }
    if (!stands()) {
        return false;
    }
    for (int i = 0; i < age; ++i) {
        turn(sample_of(i < 3 ? run : Tilt{}, i < 3 ? jump : -1));
    }
    if (player.move_class != MOVE_CLASS_ALOFT || struck()) {
        return false;
    }
    const auto left = counts().left;
    const auto from = player.positions[0];
    turn(with_step(sample_of(alone(way))));
    if (counts().left == left || departure().landing->in_place() ||
        departure().landing->at_foe()) {
        wait_until_over();
        return false;
    }
    assert(departure().landing->grounded);
    for (int i = 1; i <= shown_at; ++i) {
        turn({});
    }
    const auto &landing = *departure().landing;
    if (landing.in_place()) {
        return false;
    }
    const auto &at = player.positions[0];
    const float across = std::hypot(at.x - from.x, at.z - from.z);
    assert(landing.grounded && !landing.at_foe() && stands());
    assert(across > .5F && std::fabs(at.y - landing.floor) < .1F);
    std::printf("Step after %d turns of a jump landed %.2f m away\n", age,
                across);
    return true;
}
} // namespace

void check_flash_charge()
{
    open_film();
    // The release at the first level ends the one it hits, and there are two.
    for (const ChargeCase &charge :
         {ChargeCase{"Held", false}, ChargeCase{"Let go while away", true}}) {
        bool done = false;
        for (int tries = 0; !done && tries < 8; ++tries) {
            done = step_behind(charge);
        }
        expect(done, charge.what);
    }
    close_film();
}

void check_flash_jump()
{
    open_film();
    for (int age : {10, 18, 28}) {
        int tries = 0;
        while (!jump_to_floor(tries * 5, age)) {
            assert(++tries < 32);
        }
    }
    close_film();
}
