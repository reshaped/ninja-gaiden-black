// Flash Step out of a jump in the first fight, from the controller. Only the
// game moves the player and his foes. What no route reaches in time is
// synthetic, and says so.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "flash_step/air.h"
#include "flash_step/areas.h"
#include "flash_step/flash_step.h"
#include "flash_step/landing.h"
#include "flash_step/numbers.h"
#include "flash_step_hooks.h"
#include "sound_output.h"
#include "camera/rig.h"
#include "character/arc.h"
#include "character/current.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "character/vitals.h"
#include "game/frame.h"
#include "item/hand.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace
{
using namespace flash_test;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::Phase;
using ngb::flash::Refusal;
const Unit &player = units[0];

struct Jump {
    int turn; // of the jump, with the press
    bool runs = false; // before the jump and in it
    Tilt aim{}; // with the press
    bool intercept = false;
};

bool aloft()
{
    return player.move_class == MOVE_CLASS_ALOFT;
}

bool stands()
{
    return player.move_class == MOVE_CLASS_GROUND && state().surroundings.found;
}

// Whether a contact moved him on this step.
bool pushed()
{
    const auto &by = player.contact_travel;
    return by.x || by.y || by.z;
}

// His speed upward as the next turn will see it, if he falls.
float falling()
{
    return (std::min)({state().velocity.y, player.velocities[0].y, 0.F});
}

// Every jump starts near one place, or he would soon be off the roof. If he is,
// that is another place.
Vector home;

bool opponent(const Unit &unit)
{
    return unit.family == UNIT_CHARACTER && unit.record < CHARACTERS &&
           unit.shown && character_infos[unit.record].side != info().side &&
           character_infos[unit.record].health_total;
}

// synthetic airborne opponents for the two landing searches only
// the game owns the fight before and after each call
void (*game_turn)();
bool intercept;
void with_airborne_foes()
{
    if (!intercept || !aloft()) {
        game_turn();
        return;
    }
    std::vector<std::pair<int, float>> lifted;
    for (int i = 1; i < UNITS; ++i) {
        auto &foe = units[i];
        if (opponent(foe) && foe.move_class == MOVE_CLASS_GROUND) {
            lifted.emplace_back(i, foe.positions[0].y);
            foe.move_class = MOVE_CLASS_ALOFT;
            foe.positions[0].y = ngb::flash::feet_under(player.positions[0].y);
        }
    }
    game_turn();
    const auto &step = departure();
    if (step.phase == Phase::placed && !step.landing->grounded &&
        !step.landing->in_place()) {
        assert(step.foe && step.landing->at_foe());
        const auto &foe = units[step.foe->unit];
        const float x = player.positions[0].x - foe.positions[0].x,
                    z = player.positions[0].z - foe.positions[0].z;
        assert(foe.move_class == MOVE_CLASS_ALOFT);
        assert(x * foe.matrices[0]._31 + z * foe.matrices[0]._33 < 0);
        assert(x * step.landing->facing.x + z * step.landing->facing.z < 0);
    }
    for (const auto &[i, y] : lifted) {
        units[i].positions[0].y = y;
        units[i].move_class = MOVE_CLASS_GROUND;
    }
    if (departure().phase != Phase::gone) {
        intercept = false;
    }
}

void walk_home()
{
    const auto &at = player.positions[0];
    if (std::fabs(at.y - home.y) > 1) {
        home = at;
    }
    for (int turn = 0; turn < 150; ++turn) {
        if (std::hypot(at.x - home.x, at.z - home.z) < 2) {
            break;
        }
        device_step(toward(home.x, home.z));
    }
}

// Synthetic. He can fall off the roof to where no step has a place to land.
Vector began;
void put_back()
{
    ngb::flash::body_put({.at = {began.x, began.y, began.z},
                          .facing = {0, 1},
                          .grounded = false});
    home = began;
}

// Synthetic. He and the opponents on his roof live through all of these jumps.
void heal()
{
    for (auto &unit : units) {
        if ((&unit == &player || opponent(unit)) &&
            std::fabs(unit.positions[0].y - began.y) < 1) {
            unit_vitals_refill(&unit);
        }
    }
}

void settle()
{
    heal();
    walk_home();
    // Guard, or his foes would end the test. Then let go, or he would roll.
    int turns = 0;
    for (int still = 0; still < 30; still = stands() ? still + 1 : 0) {
        assert(++turns < 400 && health());
        device_step(still < 25 ? press(guard) : XINPUT_GAMEPAD{});
    }
}

// To the middle of the roof and his opponents again, on foot or else by hand.
void back_up()
{
    home = began;
    settle();
    const auto &at = player.positions[0];
    if (std::hypot(at.x - began.x, at.y - began.y, at.z - began.z) > 2) {
        put_back();
        settle();
    }
}

// The game's count of the steps of his jump as he left.
int left_after;
// His move as he left, how high he was, and how fast he went up.
unsigned short launch;
float left_from, rose;
// How fast he fell. Upward, so never above 0. Out of more steps than one it is
// the fastest.
float fell;

// Jump and press once. Return whether he left on that step, and then its age is
// 0.
bool leave(const Jump &jump_)
{
    settle();
    const auto left = counts().left;
    // Across the place where the fight began, to stay on the roof.
    const auto there = toward(home.x, home.z);
    const Tilt run = jump_.runs ? Tilt{there.sThumbLX, there.sThumbLY} : Tilt{};
    for (int i = 0; jump_.runs && i < 12; ++i) {
        device_step(sample_of(run));
    }
    for (int turn = 1; turn < jump_.turn; ++turn) {
        device_step(sample_of(run, turn <= 3 ? jump : -1));
        assert(all_shown(true));
        if (turn > 10 && stands()) {
            return false;
        }
    }
    // Out of a guard that a blow has just hit, the button is a parry.
    if (stands()) {
        return false;
    }
    const bool was_aloft = aloft();
    left_after = state().move_steps;
    launch = player.move;
    fell = falling();
    rose = player.velocities[0].y;
    left_from = player.positions[0].y;
    intercept = jump_.intercept;
    device_step(sample_of(jump_.aim, step_button));
    if (counts().left == left) {
        // The press waits.
        for (int i = 0; i < 40; ++i) {
            device_step({});
        }
        return false;
    }
    assert(was_aloft && aloft());
    // His jump stands still, so he comes back as high as this.
    assert(departure().landing->grounded ||
           departure().landing->at.y == left_from);
    assert(departure().phase == Phase::gone && !departure().age &&
           player.move == MOVE_NONE && all_shown(false));
    if (jump_.intercept &&
        (departure().landing->grounded || !departure().landing->at_foe())) {
        wait_until_over();
        return false;
    }
    return true;
}

struct Landed {
    int age = 0; // when he stood again
    int acted = 0; // when his jump ended in the air, if it did
    bool grounded = false;
    bool hit = false; // and whether that is a reaction to a blow
};
// From this age on his opponents can hit him again.
constexpr int protected_until =
    ngb::flash::placed_at + int(ngb::flash::protected_steps) - 1;
// The game allows no attack closer to the floor than about 1.7 metres, out of a
// jump either. Whether he comes back well above that.
bool high()
{
    const auto &to = *departure().landing;
    return to.at.y - to.floor > 1.9F;
}

// Follow him down from age 0, if he keeps his height. Press so that the turn
// with one age reads it.
Landed follow(int press_age = 0, int button = attack)
{
    const auto took = health();
    const auto place = player.positions[0];
    const auto planned = *departure().landing;
    assert(!planned.grounded);
    Landed landed;
    for (int age = 1; !stands(); ++age) {
        assert(age < 200);
        device_step(sample_of({}, age == press_age ? button : -1));
        const auto &at = player.positions[0];
        if (age <= ngb::flash::leaves_again_at) {
            assert(health() == took);
        }
        if (age < ngb::flash::placed_at) {
            assert(departure().age == age && all_shown(false) && !struck());
            assert(player.move == MOVE_NONE && at.x == place.x &&
                   at.y == place.y && at.z == place.z);
            continue;
        }
        if (age == ngb::flash::placed_at) {
            // the opponent can move out of reach during the step
            if (departure().landing->grounded) {
                assert(stands() && all_shown(false));
                landed.grounded = true;
                continue;
            }
            // Nothing moves him yet, and his jump still waits.
            const auto &to = departure().landing->at;
            assert(all_shown(false) && player.move == MOVE_NONE && aloft());
            assert(at.x == to.x && at.y == to.y && at.z == to.z);
            assert(to.y <= planned.at.y);
            continue;
        }
        check_whole();
        if (landed.acted || stands()) {
            continue;
        }
        if (player.move_subclass != MOVE_SUBCLASS_DEFAULT) {
            landed.acted = age;
            landed.hit = player.move_subclass == MOVE_SUBCLASS_STRUCK;
            assert(!landed.hit || age >= protected_until);
            continue;
        }
        // the same jump resumes as he reappears
        assert(age != ngb::flash::shown_at || player.move == launch);
    }
    landed.age = departure().phase == Phase::idle ? 0 : departure().age;
    // He is on that floor to stay. His jump can still carry him over its edge,
    // or a foe can throw him, and then it is the next one.
    for (int i = 0, still = 0; still < 60; still = stands() ? still + 1 : 0) {
        assert(++i < 400);
        device_step({});
    }
    assert(departure().phase == Phase::idle);
    return landed;
}

// After how many steps of a jump the game lets him attack.
int attacks_after(bool runs)
{
    for (int tries = 0; tries < 12; ++tries) {
        back_up();
        const auto there = toward(home.x, home.z);
        const Tilt run = runs ? Tilt{there.sThumbLX, there.sThumbLY} : Tilt{};
        for (int i = 0; runs && i < 12; ++i) {
            device_step(sample_of(run));
        }
        for (int turn = 1; turn < 40; ++turn) {
            const int steps = state().move_steps;
            device_step(sample_of(run, turn <= 3             ? jump
                                       : aloft() && turn % 2 ? attack
                                                             : -1));
            if (player.move_subclass == MOVE_SUBCLASS_STRUCK) {
                break;
            }
            if (aloft() && player.move_subclass == MOVE_SUBCLASS_STRIKE) {
                std::printf("In a jump%s he can attack after %d steps\n",
                            runs ? " from a run" : "", steps);
                return steps;
            }
        }
    }
    assert(!"No attack in a jump in 12 tries");
    return 0;
}

// The age at which an attack begins, for the one at which it is pressed. The
// jump has not gone on while he was away.
int attack_age(int pressed, int after)
{
    using ngb::flash::shown_at;
    return (std::max)({pressed, shown_at, shown_at + after - left_after});
}

// Press all through a jump. Out of a run, also attack at the reveal.
void check_starts(bool runs)
{
    int left = 0, late = 0, soon = 0, attacks = 0;
    const auto seen = [&] { return late && (runs ? attacks > 0 : left > 4); };
    const int after = runs ? attacks_after(true) : 0;
    constexpr int turns[] = {9, 15, 21, 27, 29, 31, 33, 35, 37, 39};
    // Again until each has been seen.
    for (int i = 0; i < 10 || (!seen() && i < 50); ++i) {
        const int first = turns[i % 10];
        bool gone = false;
        for (int tries = 0; !gone && tries < 6; ++tries) {
            back_up();
            gone = leave({first, runs, {}, true});
        }
        if (!gone) {
            continue;
        }
        const bool attacks_now = runs && left % 2 == 0 && high();
        const auto returned = counts().returned;
        const auto landed = follow(attacks_now ? ngb::flash::shown_at : 0);
        assert(counts().returned == returned + 1);
        if (landed.hit || landed.grounded) {
            continue;
        }
        ++left;
        late += fell < -.02F;
        attacks += attacks_now;
        assert(landed.acted ==
               (attacks_now ? attack_age(ngb::flash::shown_at, after) : 0));
        soon += landed.age != 0;
        std::printf("Jumped%s, pressed at %d: fell %.3f, stood at %d\n",
                    runs ? " from a run" : "", first, fell, landed.age);
    }
    std::printf("Out of %d jumps, %d while falling. %d stood before the step "
                "was over, %d attacked. At most %d probes\n",
                left, late, soon, attacks, flash_test::probes_so_far());
    assert(seen());
}

// Leave out of a jump in one of a few tries, high enough to attack.
void leave_somehow()
{
    for (int tries = 0; tries < 24; ++tries) {
        back_up();
        if (leave({14 + tries % 8, false, {}, true}) && high()) {
            return;
        }
        wait_until_over();
    }
    assert(!"No step left a jump in 24 tries");
}

// An attack begins on the step that shows him, if pressed there or a little
// before, and later in the jump. No jump allows one sooner than without a step.
// The game decides whether a heavy one is
// allowed.
void check_attacks()
{
    constexpr int later = ngb::flash::shown_at + 11;
    const int after = attacks_after(false);
    for (int age : {ngb::flash::shown_at - 2, ngb::flash::shown_at, later}) {
        leave_somehow();
        const auto landed = follow(age);
        assert(landed.acted == attack_age(age, after));
    }
    int heavy = 0;
    for (int tries = 0; tries < 4 && !heavy; ++tries) {
        leave_somehow();
        const auto landed = follow(ngb::flash::shown_at, strong);
        assert(!landed.acted || landed.acted >= ngb::flash::shown_at);
        heavy += landed.acted != 0;
    }
    assert(heavy);
    std::printf("A light and a heavy attack in the air began as he was seen, "
                "and a light one at %d\n",
                later);
}

// The game allows no attack in its own fall, which he gets for an attack that a
// step broke off, and still none once a step is over. Again if an opponent hits
// him.
void check_plain_fall()
{
    const auto fall = unit_class_first_move(&units[0], MOVE_CLASS_ALOFT);
    int turns = 0;
    for (int tries = 0; turns <= 8; ++tries) {
        assert(tries < 8);
        back_up();
        for (int turn = 1; turn <= 12; ++turn) {
            device_step(press(turn <= 3 ? jump : -1));
        }
        if (!aloft() || player.move_subclass != MOVE_SUBCLASS_DEFAULT) {
            continue;
        }
        assert(player.move != fall);
        unit_move_start(0, fall);
        for (turns = 0; aloft(); ++turns) {
            assert(turns < 200);
            if (player.move != fall) {
                assert(player.move_subclass == MOVE_SUBCLASS_STRUCK);
                turns = 0;
                break;
            }
            device_step(press(turns % 4 ? -1 : attack));
        }
    }
    std::puts("Synthetic. The same fall without a step had no attack");
}

// a second press during an interception must not let him fly
void check_repeat()
{
    using namespace ngb::flash;
    leave_somehow();
    const auto left = counts().left;
    wait_until(shown_at);
    assert(aloft() && departure().landing->at_foe());
    for (int turn = 0; !stands(); ++turn) {
        assert(turn < 180);
        device_step(press(turn % 2 ? -1 : step_button));
        assert(counts().left == left);
    }
    wait_until_over();
    settle();
    assert(counts().left == left);
}

// Leave while he falls. Try later and later, since he can also be hit first or
// have no place.
void leave_falling()
{
    for (int tries = 0; tries < 24; ++tries) {
        back_up();
        if (leave({28 + tries % 8, false, {}, true}) && fell < -.02F) {
            return;
        }
        wait_until_over();
    }
    assert(!"No step left a fall in 24 tries");
}

// intercept during an aerial attack, before returning to the floor
void break_off()
{
    for (int tries = 0; tries < 40; ++tries) {
        back_up();
        for (int i = 0; i < 18; ++i) {
            device_step(press(i < 3 ? jump : i >= 14 ? attack : -1));
        }
        for (int i = 0; i < 20 && aloft(); ++i) {
            if (player.move_subclass == MOVE_SUBCLASS_STRIKE &&
                falling() < -.02F) {
                fell = falling();
                intercept = true;
                const auto before = counts().left;
                device_step(press(step_button));
                if (counts().left > before && departure().landing->at_foe() &&
                    !departure().landing->grounded) {
                    return;
                }
                break;
            }
            device_step({});
        }
        wait_until_over();
    }
    assert(!"no interception during an aerial attack");
}

// A step breaks off an attack in the air. For it he gets the game's own fall,
// which goes on from the fastest that he fell as a step left this jump.
void check_broken_off()
{
    using namespace ngb::flash;
    const auto fall = unit_class_first_move(&units[0], MOVE_CLASS_ALOFT);
    int turns = 0;
    for (int tries = 0; turns < 8; ++tries) {
        assert(tries < 24);
        break_off();
        wait_until(placed_at - 1);
        device_step({});
        float height = departure().landing->at.y, speed = fell;
        assert(stands() || (player.move == fall && all_shown(false)));
        for (turns = 0; player.move == fall && !pushed() && !stands();
             ++turns) {
            speed -= unit_gravity(&units[0]);
            height += speed;
            assert(std::fabs(player.positions[0].y - height) < .001F);
            device_step({});
        }
        settle();
    }
    std::printf("An attack that a step broke off left him a fall of %.3f, for "
                "%d turns\n",
                fell, turns);
}

// His jump goes on at once from where he is.
void check_jump_on(const Vector &place)
{
    assert(stands() || player.move == launch);
    // It is one turn further, so its speed is nearly the same.
    assert(stands() || pushed() ||
           std::fabs(player.positions[0].y - place.y - rose) < .07F);
    settle();
}

// For how many frames the port's own part of the mix is not silent, from here
// on. Whoever listened before goes on.
class Heard
{
  public:
    Heard() : before(ngb::listen({}))
    {
        ngb::listen([this](const ngb::BlankSound &blank) {
            if (before) {
                before(blank);
            }
            for (size_t i = 0; i < blank.added.size(); i += 2) {
                frames += blank.added[i] || blank.added[i + 1];
            }
        });
    }
    ~Heard()
    {
        ngb::listen(std::move(before));
    }
    Heard(const Heard &) = delete;
    Heard &operator=(const Heard &) = delete;
    int frames = 0;

  private:
    ngb::Listener before;
};

// In how many of the game's lists his fall counts as the jump that he left.
int stands_in()
{
    const auto acting = std::exchange(current_unit, &units[0]);
    int lists = 0;
    for (int list = 0; list <= RYU_SKIP_NEAREST_LOOK_MOVES; ++list) {
        lists += ngb::flash_step->stands_for(list);
    }
    current_unit = acting;
    return lists;
}

// Something takes over on one step while he is away. His jump is his again at
// once, and no more is owed.
void take_control(int age)
{
    leave_falling();
    wait_until(age - 1);
    const auto place = player.positions[0];
    const auto given = counts().interrupted;
    player_control_set(0);
    device_step({});
    assert(counts().interrupted == given + 1 &&
           counts().why == Refusal::control);
    assert(departure().phase == Phase::idle);
    check_whole();
    // The cue ends with him.
    const Heard heard;
    check_jump_on(place);
    assert(heard.frames <= ngb::flash::fade_frames);
    player_control_set(1);
    std::printf("Synthetic. Control taken at age %d gave him back his jump, "
                "falling by %.3f\n",
                age, fell);
}

// The first move that throws him through the air after a hit.
unsigned short thrown()
{
    for (int move = 0; move < 2000; ++move) {
        unsigned char number, subclass;
        if (unit_move_class_find(&units[0], (unsigned short)move, &number,
                                 &subclass) &&
            number == MOVE_CLASS_ALOFT && subclass == MOVE_SUBCLASS_STRUCK) {
            return (unsigned short)move;
        }
    }
    assert(!"No such move");
    return MOVE_NONE;
}

// The game gives him another move. It keeps it, and its own speed.
void take_move(int age)
{
    leave_falling();
    wait_until(age - 1);
    const auto given = counts().interrupted;
    const auto move = thrown();
    unit_move_start(0, move);
    const float speed = .05F;
    // As if it had begun on the last step.
    units[0].motion_request = 0;
    units[0].motion_state = UNIT_MOTION_PLAYING;
    character_states[player.record].velocity.y = speed;
    device_step({});
    assert(player.move == move && all_shown(true));
    assert(counts().interrupted == given + (age <= ngb::flash::shown_at));
    assert(info().solid);
    const float now = state().velocity.y;
    std::printf("Synthetic. A hit at age %d kept its own speed, %.3f of %.3f\n",
                age, now, speed);
    assert(now != 0 && std::fabs(now - speed) < .02F);
    settle();
}

// He is about to start another move, as when something of the game's asks for
// one. He takes it on his next turn, and it is not lost with his own.
void ask_for_move(int age)
{
    leave_falling();
    wait_until(age - 1);
    const auto given = counts().interrupted;
    const auto move = thrown();
    units[0].start_move = move;
    device_step({});
    assert(counts().interrupted == given + 1 && counts().why == Refusal::held);
    check_whole();
    int turns = 0;
    while (player.move != move) {
        assert(++turns < 3);
        device_step({});
    }
    std::printf("Synthetic. A move asked for at age %d began %d turns later\n",
                age, turns);
    settle();
}

// Synthetic. The events ask about so many places on the step before he is put
// down that he may cross none. He comes back where he left.
void check_lost()
{
    using ngb::flash::placed_at;
    for (int tries = 0;; ++tries) {
        assert(tries < 24);
        back_up();
        if (!leave({12 + tries % 6, false, {}, true}) ||
            departure().landing->in_place()) {
            wait_until_over();
            continue;
        }
        const auto place = player.positions[0];
        wait_until(placed_at - 1);
        for (int i = 0; i <= ngb::flash::areas_most; ++i) {
            ngb::flash_step->near_point({float(i), 0, 0, 1}, 1);
        }
        wait_until(placed_at);
        const auto &at = player.positions[0];
        assert(departure().landing->in_place() && at.x == place.x &&
               at.y == left_from && at.z == place.z);
        break;
    }
    wait_until_over();
    std::puts("Synthetic. With no place left he came back where he left");
    settle();
}

// From the top of a jump he comes down behind an opponent on the floor, or
// beside him where nothing behind him is free. He stands there before he is
// seen, and can attack at once.
void check_down()
{
    constexpr int watched_until = 45;
    static_assert(protected_until < watched_until);
    int below = 0, stood = 0, behind = 0, attacks = 0, unhurt = 0;
    float lowest = 100;
    for (int tries = 0; below < 20; ++tries) {
        assert(tries < 60);
        back_up();
        if (!leave({12 + tries % 6}) || !departure().foe) {
            wait_until_over();
            continue;
        }
        ++below;
        const auto took = health();
        const auto foe = departure().foe->unit;
        wait_until(ngb::flash::placed_at);
        assert(all_shown(false));
        const auto landing = departure().landing;
        const bool down = landing->grounded;
        assert(down == landing->at_foe());
        const auto &at = player.positions[0];
        if (down) {
            assert(stands());
            assert(std::fabs(at.y - landing->floor) < .05F &&
                   std::hypot(at.x - landing->at.x, at.z - landing->at.z) <
                       .3F);
            // With his face to him, as the game has the two.
            const auto &other = units[foe];
            const float x = at.x - other.positions[0].x,
                        z = at.z - other.positions[0].z;
            assert(x * player.matrices[0]._31 + z * player.matrices[0]._33 < 0);
            behind += x * other.matrices[0]._31 + z * other.matrices[0]._33 < 0;
            lowest = (std::min)(lowest, left_from - at.y);
            ++stood;
        } else {
            assert(!landing || landing->at.y <= left_from);
        }
        const bool attacks_now = down && stood % 2;
        device_step(press(attacks_now ? attack : -1));
        check_whole();
        if (attacks_now) {
            assert(player.move_class == MOVE_CLASS_GROUND &&
                   player.move_subclass == MOVE_SUBCLASS_STRIKE);
            ++attacks;
        }
        int hurt = 0;
        for (int age = ngb::flash::shown_at; age < watched_until; ++age) {
            // Nothing can hit him yet.
            assert(age >= protected_until || health() == took);
            hurt = !hurt && health() != took ? age : hurt;
            device_step({});
        }
        unhurt += !hurt;
        std::printf("Out of a jump at an opponent on the floor: %s, hurt at "
                    "%d\n",
                    down ? attacks_now ? "stood at him, attacked"
                                       : "stood at him"
                         : "kept his height",
                    hurt);
    }
    std::printf("Down to an opponent: %d of %d stood at him, %d of them behind "
                "his back, from %.2f m up or more, %d attacked, %d unhurt at "
                "age %d\n",
                stood, below, behind, lowest, attacks, unhurt, watched_until);
    // For the others there was no way to a place at him, as on the ground.
    assert(stood >= 17);
}

// The opponent that he was to come down behind is lost while he is away. He
// comes back safely.
void check_foe_lost()
{
    for (int tries = 0, done = 0; done < 6; ++tries) {
        assert(tries < 60);
        back_up();
        // Early in a jump, while it still climbs.
        if (!leave({8 + tries % 8}) || !departure().foe ||
            !departure().landing->grounded) {
            wait_until_over();
            continue;
        }
        auto &foe = units[departure().foe->unit];
        wait_until(ngb::flash::placed_at - 1);
        const auto shown = std::exchange(foe.shown, 0);
        device_step({});
        foe.shown = shown;
        assert(departure().phase == Phase::placed && !departure().foe);
        if (departure().landing->in_place()) {
            assert(aloft() && player.positions[0].y == left_from);
        } else {
            assert(departure().landing->grounded && stands());
        }
        ++done;
        wait_until_over();
    }
    std::puts("Synthetic. His opponent was lost while he was away, and he came "
              "back safely");
}

// Something takes over on the way down to an opponent. Before he is put down
// there his jump goes on from where he left, and after it he stands.
void take_down(int age)
{
    for (int tries = 0;; ++tries) {
        assert(tries < 24);
        back_up();
        if (!leave({12 + tries % 6}) || !departure().landing->grounded) {
            wait_until_over();
            continue;
        }
        wait_until(age - 1);
        const bool down = age > ngb::flash::placed_at;
        if (down && !departure().landing->grounded) {
            wait_until_over();
            continue;
        }
        const auto place = player.positions[0];
        const auto given = counts().interrupted;
        player_control_set(0);
        device_step({});
        assert(counts().interrupted == given + 1 &&
               counts().why == Refusal::control);
        check_whole();
        assert(down ? stands() : aloft());
        if (!down) {
            check_jump_on(place);
        }
        player_control_set(1);
        break;
    }
    std::printf("Synthetic. Control taken at age %d on the way to a floor left "
                "him %s\n",
                age, age > ngb::flash::placed_at ? "standing" : "in his jump");
}

// A ball in the world that an event asks about, until the next step of play.
void watch_ball(const Vector &centre, float radius)
{
    Vector at;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &at.x, &centre.x);
    matrix_pop(1);
    ngb::flash::area_near_point(at, radius * radius);
    ngb::flash::areas_close(true);
}

// A small way out of the map in the world, for as long as this lives.
class WayOut
{
    LinkBox *box = exit_boxes;
    LinkBox was, next;

  public:
    explicit WayOut(const Vector &at)
    {
        while (box->key != MAP_NONE) {
            ++box;
        }
        assert(box + 1 < std::end(exit_boxes));
        was = box[0];
        next = box[1];
        constexpr float size = .2F;
        *box = {};
        matrix_identity(&box->inverse);
        box->extent.size = {size, size, size, 0};
        box->extent.corner = {at.x - size / 2, at.y - size / 2, at.z - size / 2,
                              1};
        box[1].key = MAP_NONE;
    }
    ~WayOut()
    {
        box[0] = was;
        box[1] = next;
    }
    WayOut(const WayOut &) = delete;
    WayOut &operator=(const WayOut &) = delete;
};

// synthetic triggers between the jump and the floor block the drop
// one at either endpoint still lets him land
void check_drop()
{
    using namespace ngb::flash;
    std::optional<Landing> down;
    std::vector<Foe> foes;
    const auto &his = player.positions[0];
    const auto look = [&] {
        return landing_find(foes, facing(), Fallback::none);
    };
    for (int tries = 0; !down; ++tries) {
        assert(tries < 24);
        back_up();
        for (int turn = 1; turn <= 14; ++turn) {
            device_step(press(turn <= 3 ? jump : -1));
        }
        // The places that the events asked about last are known again, and no
        // step has left this jump.
        areas_close(true);
        air_stands();
        foes = foes_choose({});
        down = foes.empty() ? std::nullopt : look();
        if (down && !(aloft() && down->grounded)) {
            down.reset();
        }
    }
    assert(down->at_foe() && down->at.y == down->floor);
    const auto same_place = [&](const std::optional<Landing> &found) {
        return found && found->at_foe() && found->at.x == down->at.x &&
               found->at.z == down->at.z;
    };
    const auto goes_down = [&] {
        const auto found = look();
        if (found && found->in_place()) {
            assert(!found->grounded && found->at.y == his.y);
            return false;
        }
        assert(same_place(found));
        assert(found->at.y == (found->grounded ? down->floor : his.y));
        return found->grounded;
    };
    const Vector left{his.x, down->floor, his.z, 1},
        lands{down->at.x, down->floor, down->at.z, 1};
    const float up = his.y - down->floor;
    const auto over = [](Vector at, float height) {
        at.y += height;
        return at;
    };
    const float half = up / 2;
    const auto known = areas_count();
    // Each new ball stays, so those that allow it come first.
    watch_ball(over(left, up), .3F);
    watch_ball(lands, .3F);
    assert(areas_count() == known + 2 && goes_down());
    const auto blocked = [&](const Vector &at) {
        watch_ball(at, .1F);
        const bool kept = !goes_down();
        // As when the map's next events ask about no place.
        areas_close(false);
        return kept && goes_down();
    };
    assert(blocked(over(left, half)) && blocked(over(lands, half)));
    // The floor under him holds one that he is jumping over.
    assert(blocked(left));
    // Over the landing this one just reaches his height, where he would not be.
    assert(blocked(over(lands, up + .08F)));
    for (const auto &column : {left, lands}) {
        const WayOut out(over(column, half));
        assert(!goes_down());
    }
    assert(goes_down());
    // reject a floor beyond his reach
    const float height = his.y;
    units[0].positions[0].y = height + ground_below_most;
    assert(!goes_down());
    units[0].positions[0].y = height + most_above;
    const auto over_nothing = look();
    assert(over_nothing && over_nothing->in_place() &&
           !over_nothing->grounded && foes_choose({}).empty());
    units[0].positions[0].y = height;
    assert(goes_down());
    std::printf("Synthetic. An event's place or a way out %.2f m over the "
                "floor kept him at his height\n",
                half);
    areas_forget();
    settle();
}

// Synthetic. High over the floor there is more of him to ask about on the way
// to an opponent. The search may ask more there, and so it still finds places
// that lie as far off as on the ground.
void check_high()
{
    using namespace ngb::flash;
    constexpr float high = 2.8F, across = 5, apart = .5F; // metres
    auto &his = units[0].positions[0];
    std::vector<Foe> foes;
    for (int tries = 0; foes.empty(); ++tries) {
        assert(tries < 24);
        back_up();
        for (int turn = 1; turn <= 14; ++turn) {
            device_step(press(turn <= 3 ? jump : -1));
        }
        areas_close(true);
        air_stands();
        foes = aloft() ? foes_choose({}) : std::vector<Foe>{};
    }
    const auto was = his;
    const auto &at = units[foes[0].unit].positions[0];
    const auto below = landing_stay({}, facing());
    const float up = his.y - landing_feet(below) + below.floor + high;
    int places = 0, far = 0, most = 0;
    for (float x = -across; x <= across; x += apart) {
        for (float z = -across; z <= across; z += apart) {
            his = {at.x + x, up, at.z + z, 1};
            SearchCost cost;
            const auto landing =
                landing_find(foes, facing(), Fallback::none, &cost);
            if (landing && !landing->in_place()) {
                ++places;
                far += cost.probes > probes_most;
                most = (std::max)(most, cost.probes);
            }
        }
    }
    his = was;
    std::printf("Synthetic. From %.1f m over the floor around an opponent he "
                "had %d places, %d of them after more than %d probes and at "
                "most %d\n",
                high, places, far, probes_most, most);
    assert(far);
    areas_forget();
    settle();
}

// the fall stops borrowing the jump's moves when a scene takes over
void check_taken_fall()
{
    for (int tries = 0;; ++tries) {
        assert(tries < 24);
        break_off();
        wait_until(ngb::flash::shown_at);
        if (aloft()) {
            break;
        }
        wait_until_over();
    }
    assert(stands_in());
    const auto given = counts().interrupted;
    scene_pending = 64;
    ngb::flash_step->guard();
    scene_pending = SCENE_NONE;
    assert(counts().interrupted == given && !stands_in());
    settle();
    std::puts("Synthetic. A scene took over the rest of his fall");
}

// The request an event would make just after he is seen. He is whole, and from
// then on a cut of the camera is not for Flash Step to answer.
void ask_for_scene()
{
    leave_falling();
    wait_until(ngb::flash::shown_at + 1);
    constexpr unsigned short scene = 64; // The one that led to this fight.
    const auto given = counts().interrupted;
    scene_pending = scene;
    device_step({});
    assert(counts().interrupted == given);
    assert(player.shown && player.move != MOVE_NONE);
    camera_system.rigs[camera_system.current].cut = 1;
    screen_overlay.drawn_alpha = 1;
    ngb::flash_step->draw();
    assert(screen_overlay.drawn_alpha == 1);
    std::printf("Synthetic. A scene asked for at age %d had the camera\n",
                ngb::flash::shown_at + 2);
}
} // namespace

void check_flash_air()
{
    watch_costs();
    began = home = player.positions[0];
    // While his opponents are near.
    check_drop();
    check_high();
    check_down();
    check_foe_lost();
    for (int age : {ngb::flash::placed_at, ngb::flash::shown_at}) {
        take_down(age);
    }
    const auto *original = ngb::flash_step;
    auto hooks = *original;
    game_turn = hooks.turn;
    hooks.turn = with_airborne_foes;
    ngb::flash_step = &hooks;
    std::puts("Synthetic airborne opponents during the search");
    check_lost();
    check_attacks();
    check_plain_fall();
    check_repeat();
    check_broken_off();
    using ngb::flash::placed_at, ngb::flash::shown_at;
    constexpr int hidden = placed_at - 2;
    for (int age : {1, hidden, placed_at - 1, placed_at, shown_at}) {
        take_control(age);
    }
    for (int age : {hidden, shown_at, shown_at + 2}) {
        take_move(age);
    }
    for (int age : {hidden, shown_at}) {
        ask_for_move(age);
    }
    check_starts(false);
    check_starts(true);
    check_taken_fall();
    check_costs();
    ask_for_scene();
    ngb::flash_step = original;
}
