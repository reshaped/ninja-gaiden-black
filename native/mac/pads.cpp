#include "mac/pads.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

namespace ngb::mac
{
namespace
{
struct ButtonKey {
    uint8_t key;
    uint16_t bit;
};
struct PressureKey {
    uint8_t key, index;
};

constexpr ButtonKey button_keys[] = {
    {17, 0x01}, // T: D-pad up
    {5, 0x02}, // G: D-pad down
    {3, 0x04}, // F: D-pad left
    {4, 0x08}, // H: D-pad right
    {36, 0x10}, // Return: Start
    {48, 0x20}, // Tab: Back
    {32, 0x40}, // U: left stick click
    {31, 0x80}, // O: right stick click
};

// In the Xbox's order.
constexpr PressureKey pressure_keys[] = {
    {49, 0}, // Space: A
    {37, 1}, {53, 1}, // L, Escape: B
    {38, 2}, // J: X
    {40, 3}, // K: Y
    {6, 4}, // Z: black
    {8, 5}, // C: white
    {12, 6}, // Q: left trigger
    {14, 7}, // E: right trigger
};

// The game reads this as 127 one way and as -127 the other.
constexpr int16_t full_tilt = 0x6f80;

// Take over with a press that pads_update can see. Its last two buttons are
// triggers, held at 0x20 after scaling (0x38 raw). Keep the pressure itself.
bool pressed(size_t index, uint8_t pressure)
{
    return pressure >= (index >= 6 ? 0x38 : 0x20);
}
bool tilted(int16_t x, int16_t y)
{
    return std::max(std::abs(int(x)), std::abs(int(y))) >= 0x3000;
}
} // namespace

RawPad lay_out(RawPad pad, Layout layout)
{
    if (layout == Layout::original) {
        return pad;
    }
    constexpr uint16_t left_click = 0x40;
    auto &black = pad.pressure[4], &white = pad.pressure[5];
    if (pressed(4, black)) {
        pad.digital |= flash_step_button;
    }
    black = white;
    // The click stays what it was, too. The game asks for it only in events.
    white = pad.digital & left_click ? 255 : 0;
    return pad;
}

RawPad keyboard_sample(const Keys &keys, Layout layout)
{
    RawPad raw;
    for (auto [key, bit] : button_keys) {
        if (keys[key]) {
            raw.digital |= bit;
        }
    }
    for (auto [key, index] : pressure_keys) {
        if (keys[key]) {
            raw.pressure[index] = 255;
        }
    }
    // opposite keys cancel on each stick independently
    const auto axis = [&](uint8_t negative, uint8_t positive) {
        return int16_t((keys[positive] - keys[negative]) * full_tilt);
    };
    raw.lx = axis(0, 2); // A, D
    raw.ly = axis(1, 13); // S, W
    raw.rx = axis(123, 124); // left, right
    raw.ry = axis(125, 126); // down, up
    if (layout == Layout::flash_step && keys[left_shift_key]) {
        raw.digital |= flash_step_button;
    }
    return raw;
}

void PadPort::Stale::add(const RawPad &pad)
{
    digital |= pad.digital;
    for (size_t i = 0; i < pressure.size(); ++i) {
        pressure[i] |= pressed(i, pad.pressure[i]);
    }
    left |= tilted(pad.lx, pad.ly);
    right |= tilted(pad.rx, pad.ry);
}

RawPad PadPort::Stale::filter(RawPad pad)
{
    digital &= pad.digital;
    pad.digital &= uint16_t(~digital);
    for (size_t i = 0; i < pressure.size(); ++i) {
        pressure[i] &= pressed(i, pad.pressure[i]);
        if (pressure[i]) {
            pad.pressure[i] = 0;
        }
    }
    left &= tilted(pad.lx, pad.ly);
    if (left) {
        pad.lx = pad.ly = 0;
    }
    right &= tilted(pad.rx, pad.ry);
    if (right) {
        pad.rx = pad.ry = 0;
    }
    return pad;
}

bool PadPort::touched(const RawPad &pad)
{
    for (size_t i = 0; i < pad.pressure.size(); ++i) {
        if (pressed(i, pad.pressure[i])) {
            return true;
        }
    }
    return pad.digital || tilted(pad.lx, pad.ly) || tilted(pad.rx, pad.ry);
}

void PadPort::lose_focus()
{
    heard = false;
    // AppKit releases every key here. A new key-down can arrive before the
    // next poll, even for the key that took the port.
    stale_keys = {};
    rumble(0, 0);
}

PortSample PadPort::poll(const Keys &keys, bool focused,
                         const Attached &attached, Layout layout)
{
    const auto here = [&](const std::shared_ptr<Controller> &controller) {
        return std::ranges::find(attached, controller) != attached.end();
    };
    std::erase_if(known,
                  [&](const Known &one) { return !here(one.controller); });
    if (!focused) {
        lose_focus();
    }
    const bool went = used && !here(used);
    if (went) {
        // It may only have left the Mac's list, and still shake.
        used->rumble(0, 0);
        given = {};
        lost = std::exchange(used, nullptr);
        ++losses;
    }
    std::shared_ptr<Controller> back;
    for (const auto &controller : attached) {
        auto one = std::ranges::find(known, controller, &Known::controller);
        const bool arrived = one == known.end();
        if (arrived) {
            one = known.insert(one, {controller, {}, {}, false});
            if (lost && !back && controller->returns(*lost)) {
                back = controller;
            }
        }
        // Wait for the first good sample in the foreground. A button may
        // have gone down since the last poll in the other app.
        one->unheard |= arrived || went || !heard;
        if (!focused) {
            one->now = {};
            continue;
        }
        const auto sample = controller->sample();
        if (!sample) {
            // The game sees neutral now. Suppress a second press on recovery
            // only for controls that were down when the sample went missing.
            one->stale.add(one->now);
            one->now = {};
            continue;
        }
        const auto raw = lay_out(*sample, layout);
        if (std::exchange(one->unheard, false)) {
            one->stale.add(raw);
        }
        one->now = one->stale.filter(raw);
    }
    heard = focused;
    Keys live{};
    for (size_t i = 0; i < keys.size(); ++i) {
        stale_keys[i] = keys[i] && (stale_keys[i] || went || !focused);
        live[i] = keys[i] && !stale_keys[i];
    }
    auto pad = keyboard_sample(live, layout);
    const auto next = std::ranges::find_if(known, touched, &Known::now);
    if (lost) {
        if (back) {
            used = back;
        } else if (next != known.end()) {
            used = next->controller;
        } else if (!touched(pad)) {
            return {{}, false, losses};
        }
        lost = nullptr;
        wary = true;
    }
    if (!used && next != known.end()) {
        used = next->controller;
    }
    if (used) {
        const auto &other =
            std::ranges::find(known, used, &Known::controller)->now;
        pad.digital |= other.digital;
        for (size_t i = 0; i < pad.pressure.size(); ++i) {
            pad.pressure[i] = std::max(pad.pressure[i], other.pressure[i]);
        }
        if (!pad.lx && !pad.ly) {
            pad.lx = other.lx;
            pad.ly = other.ly;
        }
        if (!pad.rx && !pad.ry) {
            pad.rx = other.rx;
            pad.ry = other.ry;
        }
    }
    // The press that takes over does nothing else, and neither does the first
    // one after a controller came back by itself. It could confirm a choice
    // that the player has not seen.
    if (wary && touched(pad)) {
        wary = false;
        for (auto &one : known) {
            one.stale.add(one.now);
        }
        stale_keys = keys;
        pad = {};
    }
    return {pad, true, losses};
}

void PadPort::rumble(uint16_t left, uint16_t right)
{
    const Speeds speeds = heard ? Speeds{left, right} : Speeds{};
    if (used && speeds != given) {
        given = speeds;
        used->rumble(speeds[0], speeds[1]);
    }
}
} // namespace ngb::mac
