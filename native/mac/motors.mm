#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#include "mac/motors.h"

#include <algorithm>
#include <cstdio>
#include <utility>

// One vibration without an end, as strong as its last speed. Use it on its
// queue alone.
@interface NGBMotor : NSObject
- (instancetype)initWithHaptics:(GCDeviceHaptics *)haptics
                             at:(GCHapticsLocality)place
                      sharpness:(float)sharpness
                          queue:(dispatch_queue_t)queue;
- (void)drive:(float)speed;
@end

@implementation NGBMotor {
    GCDeviceHaptics *haptics;
    GCHapticsLocality place;
    float sharpness;
    dispatch_queue_t queue;
    CHHapticEngine *engine;
    id<CHHapticPatternPlayer> player;
    float asked;
    bool restarted; // Since that speed was asked for.
    bool failed;
}

- (instancetype)initWithHaptics:(GCDeviceHaptics *)device
                             at:(GCHapticsLocality)locality
                      sharpness:(float)amount
                          queue:(dispatch_queue_t)owner
{
    if ((self = [super init])) {
        haptics = device;
        place = locality;
        sharpness = amount;
        queue = owner;
    }
    return self;
}

- (bool)start:(CHHapticDynamicParameter *)speed error:(NSError **)error
{
    if (!engine) {
        engine = [haptics createEngineWithLocality:place];
        // A controller can have a speaker, which is not for this.
        engine.playsHapticsOnly = YES;
        // macOS can stop an engine by itself.
        __weak NGBMotor *weak = self;
        __weak CHHapticEngine *stopped = engine;
        auto owner = queue;
        engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {
          dispatch_async(owner, ^{
            [weak forget:stopped];
          });
        };
        engine.resetHandler = ^{
          dispatch_async(owner, ^{
            [weak forget:stopped];
          });
        };
        if (!engine || ![engine startAndReturnError:error]) {
            return false;
        }
    }
    auto *strength = [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticIntensity
                      value:1];
    auto *edge = [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticSharpness
                      value:sharpness];
    auto *event = [[CHHapticEvent alloc]
        initWithEventType:CHHapticEventTypeHapticContinuous
               parameters:@[ strength, edge ]
             relativeTime:0
                 duration:GCHapticDurationInfinite];
    // With its speed in the pattern it does not start at full strength.
    auto *pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ]
                                                 parameters:@[ speed ]
                                                      error:error];
    player =
        pattern ? [engine createPlayerWithPattern:pattern error:error] : nil;
    return player && [player startAtTime:CHHapticTimeImmediate error:error];
}

- (void)forget:(CHHapticEngine *)stopped
{
    if (stopped != engine) {
        return;
    }
    engine = nil;
    player = nil;
    // Nobody repeats a speed that stays the same, so go on with it. Should this
    // engine stop as well, only the next speed starts another.
    if (!std::exchange(restarted, true)) {
        [self turn:asked];
    }
}

- (void)drive:(float)speed
{
    asked = speed;
    restarted = false;
    [self turn:speed];
}

- (void)turn:(float)speed
{
    if (failed) {
        return;
    }
    NSError *error = nil;
    @try {
        if (speed <= 0) {
            if (player && ![player stopAtTime:CHHapticTimeImmediate
                                        error:nil]) {
                // Its vibration has no end of its own.
                [engine stopWithCompletionHandler:nil];
                engine = nil;
            }
            player = nil;
            return;
        }
        auto *strength = [[CHHapticDynamicParameter alloc]
            initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl
                          value:speed
                   relativeTime:0];
        if (player ? [player sendParameters:@[ strength ]
                                     atTime:CHHapticTimeImmediate
                                      error:&error]
                   : [self start:strength error:&error]) {
            return;
        }
    } @catch (NSException *exception) {
        std::fprintf(stderr, "Rumble: %s\n", exception.reason.UTF8String);
    }
    // The game is no worse for a pad that stays still.
    std::fprintf(stderr, "This controller does not rumble: %s\n",
                 error.localizedDescription.UTF8String ?: "no reason given");
    [engine stopWithCompletionHandler:nil];
    engine = nil;
    player = nil;
    failed = true;
}
@end

namespace ngb::mac
{
struct Motors::State {
    dispatch_queue_t queue;
    NGBMotor *left, *right; // Without two handles the left one does for both.
};

Motors::Motors(GCDeviceHaptics *haptics, dispatch_queue_t queue)
    : state(std::make_shared<State>())
{
    state->queue = queue;
    if (!haptics) {
        return;
    }
    const auto motor = [&](GCHapticsLocality place, float sharpness) {
        return [[NGBMotor alloc] initWithHaptics:haptics
                                              at:place
                                       sharpness:sharpness
                                           queue:queue];
    };
    auto *places = haptics.supportedLocalities;
    if ([places containsObject:GCHapticsLocalityLeftHandle] &&
        [places containsObject:GCHapticsLocalityRightHandle]) {
        state->left = motor(GCHapticsLocalityLeftHandle, 0.2F);
        state->right = motor(GCHapticsLocalityRightHandle, 0.8F);
    } else {
        state->left = motor(GCHapticsLocalityDefault, 0.5F);
    }
}

Motors::~Motors()
{
    drive(0, 0);
}

void Motors::drive(uint16_t left, uint16_t right)
{
    if (!state->left) {
        return;
    }
    dispatch_async(state->queue, [state = state, left, right] {
        const bool two = state->right != nil;
        [state->left drive:(two ? left : std::max(left, right)) / 65535.0F];
        [state->right drive:right / 65535.0F];
    });
}
} // namespace ngb::mac
