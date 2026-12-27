// The keyboard and the controllers as the game's one pad, without either.
#include "mac/pads.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <memory>

using namespace ngb::mac;

namespace
{
// The Mac's codes for the keys that this test holds.
enum Key : uint8_t {
    key_a = 0,
    key_s = 1,
    key_d = 2,
    key_f = 3,
    key_h = 4,
    key_g = 5,
    key_z = 6,
    key_c = 8,
    key_q = 12,
    key_w = 13,
    key_e = 14,
    key_t = 17,
    key_o = 31,
    key_u = 32,
    key_return = 36,
    key_l = 37,
    key_j = 38,
    key_k = 40,
    key_tab = 48,
    key_space = 49,
    key_escape = 53,
    key_left_shift = 56,
    key_left = 123,
    key_right = 124,
    key_down = 125,
    key_up = 126,
};

constexpr uint16_t pad_up = 1, pad_down = 2, pad_left = 4, pad_right = 8,
                   pad_start = 16, pad_back = 32, pad_left_click = 64,
                   pad_right_click = 128;
constexpr int16_t full = 0x6f80;

RawPad hold(std::initializer_list<Key> held, Layout layout = Layout::original)
{
    Keys keys{};
    for (auto key : held) {
        keys[key] = true;
    }
    return keyboard_sample(keys, layout);
}

bool same(const RawPad &a, const RawPad &b)
{
    return a.digital == b.digital && a.pressure == b.pressure && a.lx == b.lx &&
           a.ly == b.ly && a.rx == b.rx && a.ry == b.ry;
}

RawPad tilt(int16_t RawPad::*axis, int16_t by)
{
    RawPad pad;
    pad.*axis = by;
    return pad;
}

RawPad digital(uint16_t bits)
{
    RawPad pad;
    pad.digital = bits;
    return pad;
}

RawPad press(unsigned index)
{
    RawPad pad;
    pad.pressure[index] = 255;
    return pad;
}

void check_keys()
{
    // One key each, and nothing else beside it.
    const struct {
        Key key;
        RawPad pad;
    } alone[] = {
        {key_t, digital(pad_up)},
        {key_g, digital(pad_down)},
        {key_f, digital(pad_left)},
        {key_h, digital(pad_right)},
        {key_return, digital(pad_start)},
        {key_tab, digital(pad_back)},
        {key_u, digital(pad_left_click)},
        {key_o, digital(pad_right_click)},
        {key_space, press(0)},
        {key_l, press(1)},
        {key_escape, press(1)},
        {key_j, press(2)},
        {key_k, press(3)},
        {key_z, press(4)},
        {key_c, press(5)},
        {key_q, press(6)},
        {key_e, press(7)},
        {key_w, tilt(&RawPad::ly, full)},
        {key_s, tilt(&RawPad::ly, -full)},
        {key_a, tilt(&RawPad::lx, -full)},
        {key_d, tilt(&RawPad::lx, full)},
        {key_up, tilt(&RawPad::ry, full)},
        {key_down, tilt(&RawPad::ry, -full)},
        {key_left, tilt(&RawPad::rx, -full)},
        {key_right, tilt(&RawPad::rx, full)},
    };
    RawPad every;
    for (const auto &row : alone) {
        const auto pad = hold({row.key});
        assert(same(pad, row.pad));
        every.digital |= pad.digital;
        for (unsigned i = 0; i < 8; ++i) {
            every.pressure[i] |= pad.pressure[i];
        }
    }
    assert(every.digital == 0xff);
    for (auto pressure : every.pressure) {
        assert(pressure == 255);
    }

    assert(same(hold({key_return, key_tab}), digital(pad_start | pad_back)));
    assert(same(hold({key_w, key_s, key_a, key_d}), {}));
    assert(same(hold({key_up, key_down, key_left, key_right}), {}));

    // moving and looking in opposite directions use independent sticks
    RawPad both;
    both.lx = both.ry = full;
    both.ly = both.rx = -full;
    assert(same(hold({key_d, key_s, key_left, key_up}), both));

    // Every other key is free.
    unsigned used = 0;
    for (unsigned key = 0; key < 128; ++key) {
        used += !same(hold({Key(key)}), {});
    }
    assert(used == std::size(alone));

    // Flash Step has the left Shift, and leaves the others as they are.
    for (unsigned key = 0; key < 128; ++key) {
        const auto pad = hold({Key(key)}, Layout::flash_step);
        assert(same(pad, key == key_left_shift ? digital(flash_step_button)
                                               : hold({Key(key)})));
    }
}

// Every button of a controller alone and beside every other one. The game gets
// what the left shoulder and the left click give it with the right shoulder
// down or up.
void check_layout()
{
    constexpr unsigned right_shoulder = 4, left_shoulder = 5;
    constexpr unsigned buttons = 16;
    const auto down = [](unsigned bits) {
        RawPad pad;
        pad.digital = uint16_t(bits & 0xff);
        for (unsigned i = 0; i < 8; ++i) {
            pad.pressure[i] = bits & 0x100 << i ? 255 : 0;
        }
        return pad;
    };
    const auto wanted = [&](unsigned bits) {
        auto pad = down(bits);
        pad.pressure[4] = pad.pressure[5] = 0;
        if (bits & 0x100 << right_shoulder) {
            pad.digital |= flash_step_button;
        }
        if (bits & 0x100 << left_shoulder) {
            pad.pressure[4] = 255;
        }
        if (bits & pad_left_click) {
            pad.pressure[5] = 255;
        }
        return pad;
    };
    for (unsigned a = 0; a < buttons; ++a) {
        for (unsigned b = 0; b < buttons; ++b) {
            const unsigned bits = 1U << a | 1U << b;
            assert(same(lay_out(down(bits), Layout::original), down(bits)));
            assert(same(lay_out(down(bits), Layout::flash_step), wanted(bits)));
        }
    }
    RawPad sticks;
    sticks.lx = 1;
    sticks.ly = 2;
    sticks.rx = 3;
    sticks.ry = 4;
    assert(same(lay_out(sticks, Layout::flash_step), sticks));
}

// A controller with a number that it keeps, as a person knows it. The Mac makes
// a new object when it comes back, and so does again().
struct Fake final : Controller {
    explicit Fake(int number) : number(number)
    {
    }
    std::optional<RawPad> sample() const override
    {
        return unread ? std::nullopt : std::optional(down);
    }
    bool returns(const Controller &gone) const override
    {
        return static_cast<const Fake &>(gone).number == number;
    }
    std::shared_ptr<Fake> again() const
    {
        return std::make_shared<Fake>(number);
    }
    void rumble(uint16_t left, uint16_t right) override
    {
        speeds = {left, right};
        ++changes;
    }
    int number;
    RawPad down;
    bool unread = false;
    std::array<uint16_t, 2> speeds{};
    unsigned changes = 0;
};

struct Player {
    PadPort port;
    Keys keys{};
    Attached attached;
    bool focused = true;
    Layout layout = Layout::original;

    PortSample poll()
    {
        return port.poll(keys, focused, attached, layout);
    }
    // The port has a pad, with just this down.
    void expect(const RawPad &pad, unsigned losses)
    {
        const auto now = poll();
        assert(now.connected && now.losses == losses && same(now.pad, pad));
    }
    void expect_empty(unsigned losses)
    {
        const auto now = poll();
        assert(!now.connected && now.losses == losses && same(now.pad, {}));
    }
};
constexpr unsigned a_button = 0, b_button = 1, x_button = 2, guard = 6;

// Nobody has touched a controller, so the keyboard is a pad that never goes.
void check_keyboard_alone()
{
    Player player;
    player.expect({}, 0);
    const auto idle = std::make_shared<Fake>(1);
    player.attached = {idle};
    player.expect({}, 0);
    // A worn stick and trigger at rest are not somebody's hand.
    idle->down.lx = 0x2fff;
    idle->down.ry = -0x2fff;
    idle->down.pressure[guard] = 0x1f;
    player.keys[key_j] = true;
    player.expect(press(x_button), 0);
    player.attached = {};
    player.expect(press(x_button), 0);

    // guard and attack while moving, without turning the camera
    player.keys[key_w] = player.keys[key_q] = true;
    auto attack = press(x_button);
    attack.ly = full;
    attack.pressure[guard] = 255;
    player.expect(attack, 0);
    player.keys[key_j] = false;
    attack.pressure[x_button] = 0;
    player.expect(attack, 0);
}

// The shoulder and the left Shift are one button at the port. The shoulder
// alone takes the port, and one that is held as the pad arrives is no press.
void check_flash_step()
{
    constexpr unsigned right_shoulder = 4, left_shoulder = 5;
    Player player;
    player.layout = Layout::flash_step;
    const auto pad = std::make_shared<Fake>(1);
    pad->down = press(right_shoulder);
    player.attached = {pad};
    player.expect({}, 0);
    pad->down = {};
    player.expect({}, 0);
    pad->down = press(right_shoulder);
    player.expect(digital(flash_step_button), 0);
    pad->down = press(left_shoulder);
    player.expect(press(4), 0);
    pad->down = {};
    player.keys[key_left_shift] = true;
    player.expect(digital(flash_step_button), 0);
    player.keys = {};
    player.keys[key_z] = true;
    player.expect(press(4), 0);
    player.keys = {};
    player.expect({}, 0);
}

void check_lost_pad()
{
    Player player;
    auto first = std::make_shared<Fake>(1), second = std::make_shared<Fake>(2);
    player.attached = {first, second};
    player.expect({}, 0);
    // The second is the one in use, though the Mac lists it last. Its first
    // press counts, and a key counts beside it.
    second->down = press(guard);
    player.expect(press(guard), 0);
    first->down = press(a_button);
    player.keys[key_j] = true;
    auto both = press(guard);
    both.pressure[x_button] = 255;
    player.expect(both, 0);

    // It goes while its trigger, the key and a button of the other are down.
    // None of those is a new press, so nobody takes over yet.
    player.attached = {first};
    player.expect_empty(1);
    player.expect_empty(1);
    player.keys = {};
    first->down = {};
    player.expect_empty(1);

    // The other takes over with a press, which does nothing else.
    first->down = press(a_button);
    player.expect({}, 1);
    player.expect({}, 1);
    first->down.pressure[x_button] = 255;
    player.expect(press(x_button), 1);
    first->down = {};
    player.expect({}, 1);
    first->down = press(a_button);
    player.expect(press(a_button), 1);

    // It comes back at once, but not what it held on the way.
    player.attached = {};
    player.expect_empty(2);
    auto back = first->again();
    back->down = press(x_button);
    back->down.digital = pad_start;
    back->down.ly = 0x7fff;
    back->down.rx = -0x8000;
    const auto everything = back->down;
    player.attached = {back};
    player.expect({}, 2);
    player.expect({}, 2);
    // One button more is the first press since the loss.
    back->down.pressure[a_button] = 255;
    player.expect({}, 2);
    player.expect({}, 2);
    back->down = {};
    player.expect({}, 2);
    back->down = everything;
    player.expect(everything, 2);

    // One that arrives is not the one that went. It has to be touched, and a
    // button that was down when it arrived is not a touch.
    player.attached = {};
    player.expect_empty(3);
    second = second->again();
    second->down = press(b_button);
    player.attached = {second};
    player.expect_empty(3);
    second->down = {};
    player.expect_empty(3);
    second->down = press(b_button);
    player.expect({}, 3);
    second->down = {};
    player.expect({}, 3);

    // It goes and comes back between two polls. The game hears of both.
    player.attached = {second->again()};
    player.expect({}, 4);
}

// The controller that comes back fills the port without a press. The first one
// after that still does nothing, on it or on the keyboard.
void check_first_press()
{
    for (bool typed : {false, true}) {
        Player player;
        auto pad = std::make_shared<Fake>(1);
        player.attached = {pad};
        player.expect({}, 0);
        pad->down = press(guard);
        player.expect(press(guard), 0);
        player.attached = {};
        player.expect_empty(1);
        pad = pad->again();
        player.attached = {pad};
        player.expect({}, 1);
        const auto hold_a = [&](bool down) {
            if (typed) {
                player.keys[key_space] = down;
            } else {
                pad->down = down ? press(a_button) : RawPad{};
            }
        };
        hold_a(true);
        player.expect({}, 1);
        player.expect({}, 1);
        hold_a(false);
        player.expect({}, 1);
        hold_a(true);
        player.expect(press(a_button), 1);
    }
}

// A trigger can report pressure before the game counts it as held. On a
// returned controller that pressure must leave the first press protected.
void check_trigger()
{
    for (unsigned pressure : {0x1f, 0x20, 0x37, 0x38}) {
        Player player;
        auto pad = std::make_shared<Fake>(1);
        player.attached = {pad};
        player.expect({}, 0);
        pad->down.pressure[guard] = pressure;
        const bool held = pressure >= 0x38;
        player.expect(held ? pad->down : RawPad{}, 0);
        pad->down = press(x_button);
        player.expect(pad->down, 0);
        player.attached = {};
        player.expect_empty(1);
        pad = pad->again();
        player.attached = {pad};
        player.expect({}, 1);
        pad->down.pressure[guard] = pressure;
        player.expect(held ? RawPad{} : pad->down, 1);
        pad->down = press(a_button);
        player.expect(held ? pad->down : RawPad{}, 1);
        pad->down = {};
        player.expect({}, 1);
        pad->down = press(a_button);
        player.expect(pad->down, 1);
    }
}

void check_keyboard_takes_over()
{
    Player player;
    auto pad = std::make_shared<Fake>(1);
    player.attached = {pad};
    player.expect({}, 0);
    pad->down = press(guard);
    player.expect(press(guard), 0);
    player.keys[key_up] = true;
    player.poll();
    player.attached = {};
    player.expect_empty(1);
    // Neither the key that takes over nor the one from before does anything.
    player.keys[key_escape] = true;
    player.expect({}, 1);
    player.keys[key_j] = true;
    player.expect(press(x_button), 1);
    player.keys[key_j] = player.keys[key_escape] = false;
    player.expect({}, 1);
    player.keys[key_escape] = true;
    player.expect(press(b_button), 1);
    player.keys = {};
    player.expect({}, 1);
    player.keys[key_up] = true;
    player.expect(tilt(&RawPad::ry, full), 1);

    // The controller comes back beside the keyboard once it is touched.
    player.keys = {};
    pad = pad->again();
    pad->down = press(x_button);
    player.attached = {pad};
    player.expect({}, 1);
    pad->down = {};
    player.expect({}, 1);
    pad->down = press(x_button);
    player.expect(press(x_button), 1);
    player.attached = {};
    player.expect_empty(2);

    // Losing focus releases the takeover key even when the next poll sees
    // the same key down again after the return to the game.
    player.keys[key_escape] = true;
    player.expect({}, 2);
    player.keys = {};
    player.port.lose_focus();
    player.keys[key_escape] = true;
    player.expect(press(b_button), 2);
}

// A pad can go while another app has the focus, but only the one that went
// comes back unheard.
void check_lost_behind()
{
    Player player;
    auto pad = std::make_shared<Fake>(1), other = std::make_shared<Fake>(2);
    player.attached = {pad, other};
    player.expect({}, 0);
    pad->down = press(a_button);
    player.expect(press(a_button), 0);
    player.focused = false;
    player.expect({}, 0);
    player.attached = {other};
    player.expect_empty(1);
    other->down = press(a_button);
    player.keys[key_j] = true;
    player.expect_empty(1);
    player.attached = {other, pad->again()};
    player.expect({}, 1);
    // It is in use again, though nobody has touched it since.
    player.attached = {other};
    player.expect_empty(2);
}

// Whatever is down as the focus comes back has to be let go before it counts.
void check_focus()
{
    Player player;
    auto pad = std::make_shared<Fake>(1);
    player.attached = {pad};
    player.expect({}, 0);
    pad->down = press(x_button);
    pad->down.digital = pad_start;
    pad->down.lx = 0x7fff;
    const auto held = pad->down;
    player.keys[key_space] = true;
    auto both = held;
    both.pressure[a_button] = 255;
    player.expect(both, 0);
    player.focused = false;
    player.expect({}, 0);
    player.focused = true;
    player.expect({}, 0);
    player.expect({}, 0);
    // One button more is a press, and the others stay silent.
    pad->down.pressure[guard] = 255;
    player.expect(press(guard), 0);
    pad->down = {};
    player.keys = {};
    player.expect({}, 0);
    pad->down = held;
    player.keys[key_space] = true;
    player.expect(both, 0);

    // A press in the other app is not one here either.
    pad->down = {};
    player.keys = {};
    player.expect({}, 0);
    player.focused = false;
    player.expect({}, 0);
    pad->down = held;
    player.keys[key_space] = true;
    player.expect({}, 0);
    player.focused = true;
    player.expect({}, 0);

    // The last sample away was neutral. A went down before the return to
    // the game, after that last sample.
    player.focused = false;
    player.keys = {};
    pad->down = {};
    player.expect({}, 0);
    player.focused = true;
    pad->down = press(a_button);
    player.expect({}, 0);
    pad->down = {};
    player.expect({}, 0);
    pad->down = press(a_button);
    player.expect(pad->down, 0);
}

// A controller that cannot be read for a poll has nothing down in it.
// Afterwards what was stale is still no press, and neither is what was down all
// along.
void check_unread()
{
    Player player;
    auto pad = std::make_shared<Fake>(1);
    const auto skip = [&] {
        pad->unread = true;
        player.expect({}, 0);
        pad->unread = false;
    };
    const auto let_go = [&] {
        pad->down = {};
        player.expect({}, 0);
    };
    // It arrives with a button down, and is read only later.
    player.attached = {pad};
    pad->down = press(x_button);
    pad->down.ly = 0x7fff;
    skip();
    player.expect({}, 0);
    skip();
    player.expect({}, 0);
    let_go();
    pad->down = press(x_button);
    player.expect(press(x_button), 0);
    skip();
    player.expect({}, 0);
    let_go();
    pad->down = press(x_button);
    pad->down.digital = pad_start;
    pad->down.rx = 0x7fff;
    player.expect(pad->down, 0);
    skip();
    skip();
    skip();
    pad->down.pressure[a_button] = 255;
    player.expect(press(a_button), 0);
    player.expect(press(a_button), 0);
    let_go();
    pad->down = press(x_button);
    player.expect(press(x_button), 0);

    // The focus goes and comes back, with and without a sample between.
    player.focused = false;
    player.expect({}, 0);
    player.focused = true;
    skip();
    player.expect({}, 0);
    let_go();
    player.focused = false;
    pad->down = press(a_button);
    skip();
    player.focused = true;
    player.expect({}, 0);
    let_go();
    pad->down = press(a_button);
    player.expect(press(a_button), 0);
}

// The simulation was busy. By its next poll the window already has focus
// again. A fresh key is still heard, even if the pad takes longer to answer.
void check_focus_between_polls()
{
    for (bool unread : {false, true}) {
        Player player;
        auto pad = std::make_shared<Fake>(1);
        player.attached = {pad};
        player.expect({}, 0);
        pad->down = press(guard);
        player.expect(pad->down, 0);
        player.port.rumble(6000, 30);
        assert(pad->speeds[0] && pad->speeds[1]);
        player.port.lose_focus();
        assert(!pad->speeds[0] && !pad->speeds[1]);
        player.port.rumble(6000, 30);
        assert(!pad->speeds[0] && !pad->speeds[1]);
        pad->down = press(a_button);
        player.keys[key_j] = true;
        pad->unread = unread;
        player.expect(press(x_button), 0);
        pad->unread = false;
        player.keys = {};
        player.expect({}, 0);
        pad->down = {};
        player.expect({}, 0);
        pad->down = press(a_button);
        player.expect(pad->down, 0);
    }
}

void check_rumble()
{
    using Speeds = std::array<uint16_t, 2>;
    Player player;
    auto first = std::make_shared<Fake>(1), second = std::make_shared<Fake>(2);
    player.attached = {first, second};
    // Nobody has touched one, so none shakes on its table.
    player.expect({}, 0);
    player.port.rumble(65535, 65535);
    second->down = press(a_button);
    player.expect(press(a_button), 0);
    second->down = {};
    // The game sends its speeds after every poll, and a change is enough.
    for (int i = 0; i < 3; ++i) {
        player.port.rumble(40000, 7);
        player.expect({}, 0);
    }
    assert(second->speeds == Speeds({40000, 7}) && second->changes == 1);

    player.focused = false;
    player.expect({}, 0);
    assert(second->speeds == Speeds() && second->changes == 2);
    player.port.rumble(40000, 7);
    assert(second->speeds == Speeds() && second->changes == 2);
    player.focused = true;
    player.expect({}, 0);
    player.port.rumble(40000, 7);
    assert(second->speeds == Speeds({40000, 7}) && second->changes == 3);

    // The one that goes stops before anything else happens.
    player.attached = {first};
    player.expect_empty(1);
    assert(second->speeds == Speeds() && second->changes == 4);
    player.port.rumble(40000, 7);
    first->down = press(a_button);
    player.expect({}, 1);
    assert(second->changes == 4 && !first->changes);
    player.port.rumble(40000, 7);
    assert(first->speeds == Speeds({40000, 7}));
}
} // namespace

int main()
{
    check_keys();
    std::puts("Every input of the pad has a key");
    check_layout();
    check_flash_step();
    std::puts("Flash Step has the right shoulder and the left Shift");
    check_keyboard_alone();
    check_lost_pad();
    check_first_press();
    check_trigger();
    check_keyboard_takes_over();
    check_lost_behind();
    std::puts("A pad that goes leaves the port until somebody takes it");
    check_focus();
    check_unread();
    check_focus_between_polls();
    std::puts("Nothing held in another app is a press");
    check_rumble();
    std::puts("Only the controller in use rumbles, and stops as it goes");
}
