// Press each control where the game first hands over the player. The recorded
// route walks from there straight to the first fight, so it never jumps, rolls
// or opens the inventory on the way.
#include "camera/view.h"
#include "character/actions.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "mac/pads.h"
#include "map/play.h"
#include "game/frame.h"
#include "game/play.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "math/float.h"
#include "render/pass_states.h"
#include "ui/notice.h"
#include "unit/unit.h"
#include <d3d8.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <set>

extern void afterimage_states_set(float amount);

namespace
{
const Unit &player = units[0];

void hold(const XINPUT_GAMEPAD &sample, unsigned turns)
{
    for (unsigned i = 0; i < turns; ++i) {
        device_step(sample);
        assert(player.family == UNIT_CHARACTER &&
               character_infos[player.record].health_total > 0);
    }
}

XINPUT_GAMEPAD button(int index)
{
    XINPUT_GAMEPAD sample{};
    sample.bAnalogButtons[index] = 255;
    return sample;
}

struct Response {
    unsigned action;
    bool strike;
    float forward, right;
    unsigned aloft;
};

// Read the action and the travel while the input is still down. A jump takes
// off later, so count its airborne turns after release as well.
Response press(const char *name, const XINPUT_GAMEPAD &sample, unsigned turns)
{
    const auto idle = player.move;
    const auto before = player.positions[0];
    const auto *view = camera_matrices.view.m;
    const float fx = view[2], fz = view[10];
    const auto points = submitted_draws(D3DPT_POINTLIST);
    hold(sample, turns);
    assert(player.move != idle);
    const auto dx = player.positions[0].x - before.x;
    const auto dz = player.positions[0].z - before.z;
    Response result{character_states[player.record].action,
                    player.move_subclass == MOVE_SUBCLASS_STRIKE,
                    dx * fx + dz * fz, dz * fx - dx * fz, 0};
    for (unsigned i = 0; i < 90; ++i) {
        hold({}, 1);
        result.aloft += player.move_class == MOVE_CLASS_ALOFT &&
                        player.positions[0].y > before.y + 1;
    }
    assert(player_control && !world_paused);
    std::printf("%s started action %u, %u point draws\n", name, result.action,
                submitted_draws(D3DPT_POINTLIST) - points);
    return result;
}

std::set<unsigned> afterimage_levels;

// The source queues an afterimage's level as a float's bits. Each copy of the
// player drawn in the afterimages' blend must leave the device with the two
// colors of a level queued this frame.
void observe_afterimage()
{
    const auto &r = D3D__RenderState;
    if (!belongs_to_player(vertex_streams[0].buffer) ||
        !r[D3DRS_ALPHABLENDENABLE] ||
        r[D3DRS_SRCBLEND] != D3DBLEND_CONSTANTCOLOR ||
        r[D3DRS_DESTBLEND] != D3DBLEND_ONE) {
        return;
    }
    bool asked = false;
    for (unsigned i = 0; i < state_command_count; ++i) {
        const auto &command = state_commands[i];
        if (command.kind == STATE_CALL &&
            command.first == (StateWord)STATE_CALLBACK(afterimage_states_set)) {
            const float amount = bits_float(unsigned(command.second));
            assert(amount >= 0 && amount <= 1);
            const auto level = unsigned(amount * 255);
            asked |= r[D3DRS_BLENDCOLOR] == (0xff000000 | level * 0x010101) &&
                     r[D3DRS_AMBIENT] == (0xff0000ff | level * 0x010100);
        }
    }
    assert(asked);
    afterimage_levels.insert(r[D3DRS_BLENDCOLOR] & 255);
}

// X and A together start a move whose own motion asks for afterimages.
void leave_afterimages()
{
    auto both = button(0);
    both.bAnalogButtons[2] = 255;
    observe_strip = observe_afterimage;
    press("X and A", both, 3);
    observe_strip = nullptr;
    assert(afterimage_levels.size() > 2 && *afterimage_levels.rbegin() > 127);
    std::printf("Afterimages drew at %zu levels from %u to %u\n",
                afterimage_levels.size(), *afterimage_levels.begin(),
                *afterimage_levels.rbegin());
}

// Start suspends play and opens the inventory. Look through it and leave.
void open_inventory()
{
    XINPUT_GAMEPAD start{};
    start.wButtons = XINPUT_GAMEPAD_START;
    const auto place = player.positions[0];
    const auto lines = submitted_draws(D3DPT_LINELIST);
    hold(start, 3);
    unsigned turns = 0;
    while (submitted_draws(D3DPT_LINELIST) == lines) {
        assert(++turns < 120);
        hold({}, 1);
    }
    assert(world_paused);
    hold({}, 60);
    for (int i = 0; i < 3; ++i) {
        hold(button(0), 3); // A
        hold({}, 40);
    }
    assert(world_paused);
    // Closing waits for the player's items to load. A second B pressed in that
    // time would reach play and throw something.
    for (int i = 0; world_paused; ++i) {
        assert(i < 8);
        hold(button(1), 3); // B
        for (int j = 0; j < 200 && world_paused; ++j) {
            hold({}, 1);
        }
    }
    hold({}, 60);
    // The idle animation sways by a few centimetres.
    assert(player_control && std::hypot(player.positions[0].x - place.x,
                                        player.positions[0].z - place.z) < .1F);
    std::printf("Start opened the inventory after %u turns, %u line draws, "
                "and B returned to play\n",
                turns, submitted_draws(D3DPT_LINELIST) - lines);
}

struct FakeController final : ngb::mac::Controller {
    explicit FakeController(int number) : number(number)
    {
    }
    std::optional<ngb::mac::RawPad> sample() const override
    {
        return unread ? std::nullopt : std::optional(down);
    }
    bool returns(const Controller &gone) const override
    {
        return static_cast<const FakeController &>(gone).number == number;
    }
    void rumble(uint16_t left, uint16_t right) override
    {
        speeds = {left, right};
    }
    int number;
    ngb::mac::RawPad down;
    bool unread = false;
    std::array<uint16_t, 2> speeds{};
};

// Two controllers that are not there, a keyboard, and the port they share.
struct Player {
    ngb::mac::PadPort port;
    ngb::mac::Keys keys{};
    ngb::mac::Attached attached;

    void step()
    {
        port_step(
            {[&] { return port.poll(keys, true, attached); },
             [&](uint16_t left, uint16_t right) { port.rumble(left, right); }});
    }
    // The game's own words for what happened to its port in this turn.
    void expect(bool removed, bool inserted)
    {
        step();
        const bool there = inserted || !(removed || pad_missing);
        assert(gamepads_removed == unsigned(removed) &&
               gamepads_inserted == unsigned(inserted) &&
               gamepads_connected == unsigned(there) &&
               !gamepads[0].handle == !there && pad_missing == !there);
        assert(!pads[0].pressed);
    }
};

void keyboard_attacks(const Response &light, const Response &heavy)
{
    constexpr unsigned key_j = 38, key_k = 40;
    Player port;
    const auto attack = [&](unsigned key, const Response &expected) {
        port.keys[key] = true;
        for (int turn = 0; turn < 3; ++turn) {
            port.step();
        }
        assert(player.move_subclass == MOVE_SUBCLASS_STRIKE);
        assert(character_states[player.record].action == expected.action);
        port.keys[key] = false;
        for (int turn = 0; turn < 90; ++turn) {
            port.step();
        }
    };
    attack(key_j, light);
    attack(key_k, heavy);
}

// Turns with a menu open until a press of B on the port closes it.
void close_menu(Player &player, const std::function<void(bool)> &hold_b)
{
    for (int i = 0; play_menu_out; ++i) {
        assert(i < 8);
        for (int turn = 0; turn < 203 && play_menu_out; ++turn) {
            hold_b(turn < 3);
            player.step();
        }
    }
    hold_b(false);
    for (int turn = 0; turn < 60; ++turn) {
        player.step();
    }
    assert(player_control && !world_paused);
}

// The pad in use goes while its trigger is down. The game itself opens its
// menu, says that the pad is gone and waits for one. Whatever takes over does
// nothing with its first press.
void lose_pads(Player &player, const std::shared_ptr<FakeController> &second)
{
    constexpr unsigned b_button = 1, x_button = 2, guard = 6;
    constexpr unsigned key_l = 37, escape = 53;
    auto first = std::make_shared<FakeController>(1);
    player.attached = {first, second};
    player.step();
    second->down.pressure[guard] = 255;
    for (int turn = 0; turn < 10; ++turn) {
        player.step();
    }
    assert(pads[0].held == PAD_LEFT_TRIGGER && !play_menu_out);
    const auto lose = [&] {
        player.expect(true, false);
        for (int turn = 0; turn < 60; ++turn) {
            player.expect(false, false);
        }
        assert(play_menu_out && world_paused && !pads[0].held);
        assert(pad_notice.shown && (pad_notice.text == NOTICE_PAD_OUT ||
                                    pad_notice.text == NOTICE_PAD_OUT_MENU));
    };

    player.attached = {first};
    lose();
    first->down.pressure[b_button] = 255;
    player.expect(false, true);
    for (int turn = 0; turn < 30; ++turn) {
        player.expect(false, false);
    }
    assert(play_menu_out && world_paused && !pad_notice.shown);
    close_menu(player, [&](bool down) {
        first->down.pressure[b_button] = down ? 255 : 0;
    });
    std::puts("The other controller took over in the menu, and B closed it");

    player.attached = {};
    lose();
    const auto back = std::make_shared<FakeController>(1);
    back->down.pressure[x_button] = 255;
    player.attached = {back};
    player.expect(false, true);
    // It is there without a press, so the first one still does nothing.
    back->down = {};
    back->down.pressure[b_button] = 255;
    player.expect(false, false);
    back->down = {};
    player.expect(false, false);
    close_menu(player, [&](bool down) {
        back->down.pressure[b_button] = down ? 255 : 0;
    });
    std::puts("The same controller came back without a press");

    // It goes and comes back between two polls. The game opens it again.
    player.attached = {std::make_shared<FakeController>(1)};
    player.step();
    assert(gamepads_removed == 1 && gamepads_inserted == 1 &&
           gamepads_connected == 1 && gamepads[0].handle && !play_menu_out);

    player.attached = {};
    lose();
    player.keys[escape] = true;
    player.expect(false, true);
    player.keys[escape] = false;
    player.expect(false, false);
    close_menu(player, [&](bool down) { player.keys[key_l] = down; });
    std::puts("The keyboard took over and L closed the menu");

    // The session can end with nothing on the port.
    second->down = {};
    player.attached = {second};
    player.expect(false, false);
    second->down.pressure[guard] = 255;
    player.step();
    player.attached = {};
    player.expect(true, false);
}

// The game's own envelope of a heavy attack reaches the controller in use, ends
// by itself, and ends at once when the controller goes.
std::shared_ptr<FakeController> feel_attacks(Player &player)
{
    constexpr unsigned y_button = 3, guard = 6;
    constexpr std::array<uint16_t, 2> still{};
    auto pad = std::make_shared<FakeController>(2);
    player.attached = {pad};
    player.step();
    pad->down.pressure[guard] = 255;
    player.step();
    pad->down = {};
    const auto wait = [&](bool shaking) {
        unsigned turns = 0;
        for (; (pad->speeds != still) != shaking; ++turns) {
            assert(turns < 90);
            player.step();
        }
        return turns;
    };
    const auto attack = [&] {
        for (int turn = 0; turn < 60; ++turn) {
            player.step();
            assert(pad->speeds == still);
        }
        pad->down.pressure[y_button] = 255;
        player.step();
        pad->down = {};
        return wait(true);
    };
    const auto before = attack();
    const auto [slow, fast] = pad->speeds;
    const auto lasted = wait(false);
    assert(slow > fast && fast && lasted > 1);
    std::printf("Y shook the controller after %u turns, for %u\n", before,
                lasted);

    assert(attack() == before);
    player.attached = {};
    player.step();
    assert(pad->speeds == still && !gamepads_connected);
    const auto back = std::make_shared<FakeController>(pad->number);
    player.attached = {back};
    for (unsigned turn = 0; turn < lasted; ++turn) {
        player.step();
    }
    assert(back->speeds == still);
    // The pad returned by itself. Its first press must still be protected,
    // even if it came back before the game had to open the menu.
    back->down.pressure[guard] = 255;
    player.step();
    assert(!pads[0].held && !pads[0].pressed);
    back->down = {};
    for (int turn = 0; turn < 60; ++turn) {
        player.step();
    }
    close_menu(player, [&](bool down) {
        back->down.pressure[1] = down ? 255 : 0; // B
    });
    return back;
}

// Inspect the first poll's result as the second begins, and the second one's
// after the swap. An unread controller remains connected throughout.
void check_recovery()
{
    using Sample = std::optional<ngb::mac::RawPad>;
    Player player;
    auto pad = std::make_shared<FakeController>(1);
    player.attached = {pad};
    const auto turn = [&](Sample first, Sample second, int pressed_first,
                          int pressed_second) {
        unsigned polls = 0;
        const auto poll = [&] {
            assert(polls < 2);
            if (polls) {
                assert(pads[0].pressed == pressed_first);
            }
            const auto &sample = polls++ ? second : first;
            pad->unread = !sample;
            if (sample) {
                pad->down = *sample;
            }
            return player.port.poll({}, true, player.attached);
        };
        port_step({poll, nullptr});
        assert(polls == 2 && pads[0].pressed == pressed_second &&
               gamepads_connected == 1 && !gamepads_removed && !pad_missing);
    };
    constexpr ngb::mac::RawPad up{};
    auto x = up, a = up;
    x.pressure[2] = 255;
    a.pressure[0] = 255;
    auto both = x;
    both.pressure[0] = 255;
    turn(up, x, 0, PAD_X);
    turn(std::nullopt, both, 0, PAD_A);
    turn(up, x, 0, PAD_X);
    turn(std::nullopt, std::nullopt, 0, 0);
    turn(std::nullopt, x, 0, 0);
    player.port.lose_focus();
    turn(std::nullopt, a, 0, 0);
    turn(up, a, 0, PAD_A);
    auto trigger = up;
    trigger.pressure[6] = 0x37;
    turn(up, trigger, 0, 0);
    assert(pads[0].analog[6] > 0 && pads[0].analog[6] < 0x20);
    trigger.pressure[6] = 0x38;
    turn(trigger, up, PAD_LEFT_TRIGGER, 0);
    std::puts("No second press after a missed poll or a return to the game");
}

// At 30 frames a second the game takes two steps in a turn and polls before
// each. What is pressed after the first poll and let go before the next turn is
// down for the second poll alone.
void press_within_a_turn()
{
    constexpr unsigned up_arrow = 126;
    frame_rate_request_30();
    hold({}, 10);
    Player player;
    const auto turn = [&](bool taps) {
        const unsigned before = device_calls().polls;
        const auto poll = [&] {
            player.keys[up_arrow] = taps && device_calls().polls - before == 2;
            return player.port.poll(player.keys, true, {});
        };
        port_step({poll, nullptr});
        assert(device_calls().polls - before == 2);
    };
    turn(false);
    turn(true);
    assert(pads[0].pressed == PAD_RIGHT_STICK_UP);
    turn(false);
    assert(!pads[0].held && !pads[0].pressed);
    check_recovery();
    frame_rate_request_60();
    hold({}, 60);
    std::puts("A press between the two polls of a turn reached the game");
}
} // namespace

void check_controls()
{
    hold({}, 60);
    const auto points = submitted_draws(D3DPT_POINTLIST);
    const auto light = press("X", button(2), 3);
    const auto heavy = press("Y", button(3), 3);
    assert(light.strike && light.action == ACTION_STRAIGHT_0B);
    assert(heavy.strike && heavy.action == ACTION_NONE); // Winds up in place.
    const auto jump = press("A", button(0), 3);
    assert(jump.action == ACTION_AIR_STICK_THRUST && jump.aloft > 5 &&
           player.move_class == MOVE_CLASS_GROUND);
    const auto back = press("Stick back", test_sample(-127, 0, false), 30);
    const auto left = press("Stick left", test_sample(0, -127, false), 30);
    const auto right = press("Stick right", test_sample(0, 127, false), 30);
    assert(back.forward < -1 && left.right < -1 && right.right > 1);
    hold(button(6), 10);
    assert(pads[0].held == PAD_LEFT_TRIGGER &&
           character_states[player.record].action == ACTION_GROUND_OPEN);
    auto roll = test_sample(0, 127, false);
    roll.bAnalogButtons[6] = 255; // left trigger, guard
    const auto rolled = press("Guard and roll", roll, 10);
    assert(rolled.action == ACTION_TURN_TO_PUSH && rolled.right > 1);
    assert(submitted_draws(D3DPT_POINTLIST) > points);
    leave_afterimages();
    open_inventory();
    const auto again = press("X after the inventory", button(2), 3);
    assert(again.strike && again.action == light.action);
    press_within_a_turn();
    keyboard_attacks(light, heavy);
    // Keep the same port after a disconnect. Resetting its loss counter
    // would tell the game the pad went away and came back a second time.
    Player port;
    auto returned = feel_attacks(port);
    lose_pads(port, returned);
}
