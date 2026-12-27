#include "mac/controllers.h"
#include "mac/motors.h"
#import <GameController/GameController.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace ngb::mac
{
namespace
{
constexpr uint16_t pad_up = 1, pad_down = 2, pad_left = 4, pad_right = 8,
                   pad_start = 16;

std::optional<uint8_t> pad_pressure(float value)
{
    if (!std::isfinite(value)) {
        return {};
    }
    return uint8_t(std::lround(std::clamp(value, 0.0F, 1.0F) * 255));
}

std::optional<int16_t> pad_axis(float value)
{
    if (!std::isfinite(value)) {
        return {};
    }
    value = std::clamp(value, -1.0F, 1.0F);
    return int16_t(std::lround(value * (value < 0 ? 32768 : 32767)));
}

std::optional<RawPad> read_pad(GCExtendedGamepad *profile)
{
    RawPad raw;
    auto lx = pad_axis(profile.leftThumbstick.xAxis.value);
    auto ly = pad_axis(profile.leftThumbstick.yAxis.value);
    auto rx = pad_axis(profile.rightThumbstick.xAxis.value);
    auto ry = pad_axis(profile.rightThumbstick.yAxis.value);
    if (!lx || !ly || !rx || !ry) {
        return {};
    }
    raw.lx = *lx;
    raw.ly = *ly;
    raw.rx = *rx;
    raw.ry = *ry;
    auto pad = profile.dpad;
    raw.digital =
        (pad.up.pressed ? pad_up : 0) | (pad.down.pressed ? pad_down : 0) |
        (pad.left.pressed ? pad_left : 0) | (pad.right.pressed ? pad_right : 0);
    // The Xbox's eight pressures followed by Start, Back and the stick clicks.
    GCControllerButtonInput *buttons[] = {profile.buttonA,
                                          profile.buttonB,
                                          profile.buttonX,
                                          profile.buttonY,
                                          profile.rightShoulder,
                                          profile.leftShoulder,
                                          profile.leftTrigger,
                                          profile.rightTrigger,
                                          profile.buttonMenu,
                                          profile.buttonOptions,
                                          profile.leftThumbstickButton,
                                          profile.rightThumbstickButton};
    for (size_t i = 0; i < std::size(buttons); ++i) {
        auto input = buttons[i];
        if (i < raw.pressure.size()) {
            auto pressure = pad_pressure(input.value);
            if (!pressure) {
                return {};
            }
            bool shoulder = i == 4 || i == 5;
            raw.pressure[i] = input.analog && !shoulder
                                  ? *pressure
                                  : (input.pressed ? 255 : 0);
        } else if (input.pressed) {
            raw.digital |= uint16_t(pad_start << (i - raw.pressure.size()));
        }
    }
    return raw;
}

class MacController final : public Controller
{
  public:
    MacController(GCController *device, dispatch_queue_t queue)
        : device(device), motors(device.haptics, queue)
    {
    }
    std::optional<RawPad> sample() const override
    {
        auto *profile = device.extendedGamepad;
        return profile ? read_pad(profile) : std::nullopt;
    }
    // macOS gives no serial number, and a controller that comes back is a new
    // object. All that is left to compare is the make.
    bool returns(const Controller &gone) const override
    {
        auto *other = static_cast<const MacController &>(gone).device;
        return [device.productCategory isEqual:other.productCategory] &&
               (device.vendorName == other.vendorName ||
                [device.vendorName isEqual:other.vendorName]);
    }

    void rumble(uint16_t left, uint16_t right) override
    {
        motors.drive(left, right);
    }

    GCController *const device;

  private:
    Motors motors;
};
} // namespace

std::shared_ptr<Controller> controller_for(GCController *device,
                                           dispatch_queue_t motors)
{
    return std::make_shared<MacController>(device, motors);
}

Controllers::Controllers()
    : motors(dispatch_queue_create("ngb.motors", DISPATCH_QUEUE_SERIAL))
{
    // Keep the device state current for the first sample back in the game.
    GCController.shouldMonitorBackgroundEvents = YES;
}

Controllers::~Controllers()
{
    for (auto &controller : known) {
        controller->rumble(0, 0);
    }
    dispatch_sync(motors, ^{
                  });
}

const Attached &Controllers::attached()
{
    auto *now = GCController.controllers;
    const auto device = [](const std::shared_ptr<Controller> &controller) {
        return static_cast<const MacController &>(*controller).device;
    };
    std::erase_if(known, [&](const auto &controller) {
        return ![now containsObject:device(controller)];
    });
    for (GCController *one in now) {
        const auto is_one = [&](const auto &controller) {
            return device(controller) == one;
        };
        if (one.extendedGamepad && std::ranges::none_of(known, is_one)) {
            known.push_back(controller_for(one, motors));
        }
    }
    return known;
}
} // namespace ngb::mac
