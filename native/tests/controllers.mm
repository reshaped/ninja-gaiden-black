#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#include "mac/controllers.h"
#include "mac/motors.h"

#include <cassert>
#include <cstdio>
#include <vector>

// The motors of a controller that is not there. They write down what they are
// asked, so nothing here can shake or be heard.
@interface FakeMotor : NSObject
@property bool broken, stuck;
@property unsigned starts, players, stops;
@property float speed;
@property float first; // As its last player started.
@property(copy) CHHapticEngineStoppedHandler stoppedHandler;
@property(copy) CHHapticEngineResetHandler resetHandler;
@property BOOL playsHapticsOnly;
@end

@implementation FakeMotor
- (BOOL)startAndReturnError:(NSError **)error
{
    ++self.starts;
    return !self.broken;
}
- (void)stopWithCompletionHandler:(CHHapticCompletionHandler)handler
{
    self.speed = 0;
}
- (id)createPlayerWithPattern:(CHHapticPattern *)pattern error:(NSError **)error
{
    assert(pattern && self.playsHapticsOnly);
    ++self.players;
    self.speed = 1;
    for (NSDictionary *one in [pattern
             exportDictionaryAndReturnError:nil][CHHapticPatternKeyPattern]) {
        NSDictionary *change = one[CHHapticPatternKeyParameter];
        if (change) {
            assert([change[CHHapticPatternKeyParameterID]
                isEqual:CHHapticDynamicParameterIDHapticIntensityControl]);
            assert(![change[CHHapticPatternKeyTime] doubleValue]);
            self.speed = [change[CHHapticPatternKeyParameterValue] floatValue];
        }
    }
    return self;
}
- (BOOL)startAtTime:(NSTimeInterval)time error:(NSError **)error
{
    self.first = self.speed;
    return YES;
}
- (BOOL)stopAtTime:(NSTimeInterval)time error:(NSError **)error
{
    if (self.stuck) {
        return NO;
    }
    self.speed = 0;
    ++self.stops;
    return YES;
}
- (BOOL)sendParameters:(NSArray<CHHapticDynamicParameter *> *)parameters
                atTime:(NSTimeInterval)time
                 error:(NSError **)error
{
    assert(parameters.count == 1);
    self.speed = parameters[0].value;
    return YES;
}
@end

@interface FakeHaptics : NSObject
@property NSSet<GCHapticsLocality> *supportedLocalities;
@property NSMutableDictionary<GCHapticsLocality, FakeMotor *> *motors;
@end

@implementation FakeHaptics
- (id)createEngineWithLocality:(GCHapticsLocality)place
{
    return self.motors[place];
}
@end

using namespace ngb::mac;

namespace
{
FakeHaptics *haptics_at(NSArray<GCHapticsLocality> *places)
{
    auto *haptics = [FakeHaptics new];
    haptics.supportedLocalities = [NSSet setWithArray:places];
    haptics.motors = [NSMutableDictionary new];
    for (GCHapticsLocality place in places) {
        haptics.motors[place] = [FakeMotor new];
    }
    return haptics;
}

void check_motors(dispatch_queue_t queue)
{
    const auto settle = [&] {
        dispatch_sync(queue, ^{
                      });
    };
    auto *haptics = haptics_at(@[
        GCHapticsLocalityDefault, GCHapticsLocalityLeftHandle,
        GCHapticsLocalityRightHandle
    ]);
    auto *left = haptics.motors[GCHapticsLocalityLeftHandle];
    auto *right = haptics.motors[GCHapticsLocalityRightHandle];
    {
        Motors motors((GCDeviceHaptics *)haptics, queue);
        motors.drive(0, 0);
        settle();
        assert(!left.starts && !right.starts);
        motors.drive(65535, 0);
        settle();
        assert(left.speed == 1 && left.starts == 1 && !right.starts);
        motors.drive(0x3333, 0xcccc);
        settle();
        assert(left.speed == 0.2F && right.speed == 0.8F);
        assert(right.first == 0.8F); // It never turned faster than asked.
        // One vibration for as long as a motor turns, and one engine for all.
        assert(left.players == 1 && left.starts == 1);
        motors.drive(0, 0xcccc);
        settle();
        assert(!left.speed && left.stops == 1 && right.speed == 0.8F);
        motors.drive(0x3333, 0xcccc);
        settle();
        assert(left.speed == 0.2F && left.first == 0.2F);
        assert(left.players == 2 && left.starts == 1);
        motors.drive(65535, 0xcccc);
        settle();
        assert(left.speed == 1 && left.players == 2);

        // macOS stops an engine by itself. The speed goes on in another, once.
        const auto macos_stops = [&](bool reset) {
            left.speed = 0;
            if (reset) {
                left.resetHandler();
            } else {
                left.stoppedHandler(CHHapticEngineStoppedReasonSystemError);
            }
            settle();
            settle();
        };
        macos_stops(true);
        assert(left.speed == 1 && left.first == 1 && left.starts == 2);
        macos_stops(false);
        assert(!left.speed && left.starts == 2);
        motors.drive(0x3333, 0xcccc);
        settle();
        assert(left.speed == 0.2F && left.first == 0.2F && left.starts == 3);
        macos_stops(false);
        assert(left.speed == 0.2F && left.starts == 4);
        // One that stood still stays so.
        motors.drive(0, 0xcccc);
        settle();
        macos_stops(false);
        assert(!left.speed && left.starts == 4);

        // A vibration that cannot be ended goes with its engine.
        motors.drive(0x3333, 0xcccc);
        settle();
        left.stuck = true;
        motors.drive(0, 0xcccc);
        settle();
        assert(!left.speed && left.starts == 5);
        left.stuck = false;
        motors.drive(0x3333, 0xcccc);
        settle();
        assert(left.speed == 0.2F && left.starts == 6);
    }
    settle();
    assert(!left.speed && !right.speed);

    // Without two handles the stronger speed goes to all of it.
    haptics = haptics_at(@[ GCHapticsLocalityDefault ]);
    auto *all = haptics.motors[GCHapticsLocalityDefault];
    {
        Motors motors((GCDeviceHaptics *)haptics, queue);
        motors.drive(0x3333, 0xcccc);
        settle();
        assert(all.speed == 0.8F);
    }
    settle();
    assert(!all.speed);

    // One that does not start is left alone from then on.
    all.broken = true;
    all.starts = 0;
    Motors motors((GCDeviceHaptics *)haptics, queue);
    for (int i = 0; i < 3; ++i) {
        motors.drive(65535, 0);
        settle();
    }
    assert(all.starts == 1 && !all.speed);
}

void check_inputs(dispatch_queue_t queue)
{
    auto *device = [GCController controllerWithExtendedGamepad];
    auto *pad = device.extendedGamepad;
    assert(device.snapshot && pad);
    const auto controller = controller_for(device, queue);
    controller->rumble(65535, 65535); // It has no motors.

    // Only the make is left to tell one that comes back.
    auto *same = [GCController controllerWithExtendedGamepad];
    auto *other = [GCController controllerWithMicroGamepad];
    assert(controller_for(same, queue)->returns(*controller));
    assert(!controller_for(other, queue)->returns(*controller));

    // In the Xbox's order, from A to the right trigger. Its black and white
    // buttons are the shoulders.
    const std::vector<GCControllerButtonInput *> pressures{
        pad.buttonA,       pad.buttonB,      pad.buttonX,     pad.buttonY,
        pad.rightShoulder, pad.leftShoulder, pad.leftTrigger, pad.rightTrigger};
    const auto buttons = [&](uint16_t digital, size_t pressed) {
        const auto now = controller->sample();
        assert(now && now->digital == digital && !now->lx && !now->ly &&
               !now->rx && !now->ry);
        for (size_t i = 0; i < 8; ++i) {
            assert(now->pressure[i] == (i == pressed ? 255 : 0));
        }
    };
    buttons(0, 8);
    for (size_t i = 0; i < pressures.size(); ++i) {
        [pressures[i] setValue:1];
        buttons(0, i);
        [pressures[i] setValue:0];
    }
    const struct {
        GCControllerButtonInput *input;
        uint16_t bit;
    } digital[] = {{pad.buttonMenu, 0x10},
                   {pad.buttonOptions, 0x20},
                   {pad.leftThumbstickButton, 0x40},
                   {pad.rightThumbstickButton, 0x80}};
    for (const auto &one : digital) {
        assert(one.input);
        [one.input setValue:1];
        buttons(one.bit, 8);
        [one.input setValue:0];
    }
    const struct {
        float x, y;
        uint16_t bit;
    } ways[] = {{0, 1, 1}, {0, -1, 2}, {-1, 0, 4}, {1, 0, 8}};
    for (const auto &way : ways) {
        [pad.dpad setValueForXAxis:way.x yAxis:way.y];
        buttons(way.bit, 8);
    }
    [pad.dpad setValueForXAxis:0 yAxis:0];
    [pad.leftTrigger setValue:0.5F];
    [pad.leftThumbstick setValueForXAxis:1 yAxis:-1];
    [pad.rightThumbstick setValueForXAxis:-0.5F yAxis:0.5F];
    const auto now = controller->sample();
    assert(now && now->pressure[6] == 128 && now->lx == 32767 &&
           now->ly == -32768 && now->rx == -16384 && now->ry == 16384);
}
} // namespace

int main()
{
    @autoreleasepool {
        auto queue = dispatch_queue_create("test", DISPATCH_QUEUE_SERIAL);
        check_inputs(queue);
        std::puts("Every input of a controller has its place on the pad");
        check_motors(queue);
        std::puts("Two motors followed their speeds and stopped");
    }
}
