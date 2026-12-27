#include "mac/window.h"
#include "mac/audio.h"
#include "mac/controllers.h"
#include "mac/display_wake.h"
#include "metal/renderer.h"
#import <AppKit/AppKit.h>
#import <IOKit/hidsystem/IOLLEvent.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

using namespace ngb::mac;

@interface GameView : NSView
- (PortSample)poll:(PadPort &)port
            beside:(const Attached &)controllers
            layout:(Layout)layout;
- (void)releaseKeys;
@end

@implementation GameView {
    Keys keys;
}
- (BOOL)acceptsFirstResponder
{
    return YES;
}
- (CALayer *)makeBackingLayer
{
    return [CAMetalLayer layer];
}
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [self updateLayerSize];
}
- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    [self updateLayerSize];
}
- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    [self updateLayerSize];
}
- (void)updateLayerSize
{
    if (!self.window || !self.layer) {
        return;
    }
    auto *layer = (CAMetalLayer *)self.layer;
    auto size = [self convertSizeToBacking:self.bounds.size];
    layer.contentsScale = self.window.backingScaleFactor;
    layer.drawableSize =
        CGSizeMake(MAX(1, round(size.width)), MAX(1, round(size.height)));
}

- (void)keyDown:(NSEvent *)event
{
    if (!(event.modifierFlags &
          (NSEventModifierFlagCommand | NSEventModifierFlagControl)) &&
        event.keyCode < keys.size() && !event.isARepeat) {
        keys[event.keyCode] = true;
    }
}
- (void)keyUp:(NSEvent *)event
{
    if (event.keyCode < keys.size()) {
        keys[event.keyCode] = false;
    }
}
- (void)flagsChanged:(NSEvent *)event
{
    if (event.modifierFlags &
        (NSEventModifierFlagCommand | NSEventModifierFlagControl)) {
        [self releaseKeys];
    } else if (event.keyCode == left_shift_key) {
        // A modifier has no keyDown. The flag for either Shift stays while the
        // right one is held.
        keys[left_shift_key] = event.modifierFlags & NX_DEVICELSHIFTKEYMASK;
    }
    [super flagsChanged:event];
}
- (void)releaseKeys
{
    keys.fill(false);
}
- (PortSample)poll:(PadPort &)port
            beside:(const Attached &)controllers
            layout:(Layout)layout
{
    const bool focused = self.window.isKeyWindow && NSApp.isActive;
    return port.poll(keys, focused, controllers, layout);
}
@end

@interface GameDelegate : NSObject <NSWindowDelegate, NSApplicationDelegate>
@property(copy) void (^stop)(void);
@property(copy) void (^seen)(void); // Null for a test's window.
@property(copy) void (^lostFocus)(void);
@property bool over; // The session has ended.
@property bool leaving; // AppKit waits to hear that it has.
@end

@implementation GameDelegate
- (void)windowDidResignKey:(NSNotification *)notification
{
    if (self.lostFocus) {
        self.lostFocus();
    }
}
- (void)applicationWillResignActive:(NSNotification *)notification
{
    if (self.lostFocus) {
        self.lostFocus();
    }
}
- (void)windowDidChangeOcclusionState:(NSNotification *)notification
{
    if (self.seen) {
        self.seen();
    }
}
- (void)windowWillClose:(NSNotification *)notification
{
    self.stop();
}
- (NSApplicationTerminateReply)applicationShouldTerminate:
    (NSApplication *)sender
{
    if (self.over) {
        return NSTerminateNow;
    }
    // A refusal here would call off a logout, a restart or a shutdown.
    self.leaving = true;
    self.stop();
    return NSTerminateLater;
}
@end

// AppKit asks its delegate about the first request to quit only. A second one,
// as from an impatient player, would exit while the session still saves.
@interface GameApplication : NSApplication
@end

@implementation GameApplication
- (void)terminate:(id)sender
{
    GameDelegate *game = (GameDelegate *)self.delegate;
    while (game.leaving && !game.over) {
        [NSRunLoop.mainRunLoop
               runMode:NSModalPanelRunLoopMode
            beforeDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
    }
    [super terminate:sender];
}
@end

namespace ngb::mac
{
namespace
{
struct Status {
    std::atomic<bool> closed{false};
    std::mutex lock;
    std::condition_variable changed;
    uint64_t shown = 0;

    void stop()
    {
        std::lock_guard guard(lock);
        closed = true;
        changed.notify_all();
    }
};

struct Submission {
    dispatch_semaphore_t free;
    ~Submission()
    {
        dispatch_semaphore_signal(free);
    }
};
} // namespace

struct Window::State {
    GameView *view;
    CAMetalLayer *surface;
    std::shared_ptr<Status> status = std::make_shared<Status>();
    dispatch_queue_t metal =
        dispatch_queue_create("ngb.metal", DISPATCH_QUEUE_SERIAL);
    // Pictures that wait for the renderer. picture_samples in app/picture.cpp
    // relies on this number.
    static constexpr unsigned queued = 2;
    static_assert(picture_delay == queued + Renderer::in_flight + 1);
    dispatch_semaphore_t free = dispatch_semaphore_create(queued);
    Renderer renderer;
    std::unique_ptr<sound::OutputQueue> speaker;
    PadPort port;
    // Null unless somebody plays in the window. A test hears no controller.
    std::unique_ptr<Controllers> controllers;
    DisplayWake wake;
    bool playing = false; // These two as the session last said.
    bool settings_saved = true;

    State(GameView *view, NSString *directory, RenderQuality quality = {})
        : view(view), surface((CAMetalLayer *)view.layer), renderer(directory)
    {
        renderer.quality(quality);
        surface.device = renderer.device();
        surface.pixelFormat = MTLPixelFormatBGRA8Unorm;
        surface.framebufferOnly = YES;
        surface.displaySyncEnabled = YES;
        surface.allowsNextDrawableTimeout = YES;
        // A failed game command invalidates later frames. Keep the diagnostic
        // from the thread that noticed the failure.
        renderer.on_picture_error(^(NSString *message) {
          try {
              throw std::runtime_error(std::string("Metal: ") +
                                       message.UTF8String);
          } catch (...) {
              std::terminate();
          }
        });
        auto log = status;
        // Display copies only read a finished picture. Ask the session owner
        // to close, then report the failure on the main thread after cleanup.
        renderer.on_presentation_error(^(NSString *) {
          log->stop();
        });
        renderer.on_presented(^(Presentation event) {
          if (event.presented > 0) {
              std::lock_guard guard(log->lock);
              log->shown = std::max(log->shown, event.tick);
              log->changed.notify_all();
          }
        });
    }
};

Window &Window::unshown(const char *shaders)
{
    auto *view = [[GameView alloc] initWithFrame:NSMakeRect(0, 0, 64, 64)];
    view.wantsLayer = YES;
    return *new Window(
        *new State(view, [NSString stringWithUTF8String:shaders]));
}

bool Window::closing() const
{
    return state_.status->closed.load();
}

void Window::close()
{
    state_.status->stop();
}

PortSample Window::poll_pad(Layout layout)
{
    __block PortSample sample;
    auto *state = &state_;
    dispatch_sync(dispatch_get_main_queue(), ^{
      const Attached none;
      const auto &attached =
          state->controllers ? state->controllers->attached() : none;
      sample = [state->view poll:state->port beside:attached layout:layout];
    });
    return sample;
}

void Window::rumble(uint16_t left, uint16_t right)
{
    auto *state = &state_;
    dispatch_async(dispatch_get_main_queue(), ^{
      state->port.rumble(left, right);
    });
}

void Window::playing(bool now)
{
    auto *state = &state_;
    if (std::exchange(state->playing, now) != now) {
        dispatch_async(dispatch_get_main_queue(), ^{
          state->wake.playing(now);
        });
    }
}

static NSString *const game_name = @"Ninja Gaiden Black";

void Window::settings_saved(bool now)
{
    auto *state = &state_;
    if (std::exchange(state->settings_saved, now) != now) {
        auto *title =
            now ? game_name
                : [game_name stringByAppendingString:
                                 @" (some settings and unlocks are not saved)"];
        dispatch_async(dispatch_get_main_queue(), ^{
          state->view.window.title = title;
        });
    }
}

void Window::submit(std::shared_ptr<const frame::Frame> picture, uint64_t tick)
{
    auto *state = &state_;
    dispatch_semaphore_wait(state->free, DISPATCH_TIME_FOREVER);
    dispatch_async(state->metal, ^{
      @autoreleasepool {
          try {
              Submission permit{state->free};
              if (!state->status->closed) {
                  state->renderer.submit(*picture, state->surface, tick);
              }
          } catch (...) {
              // Release the permit before reporting a rejected game picture.
              std::terminate();
          }
      }
    });
}

void Window::wait_for_display(uint64_t tick)
{
    auto &status = *state_.status;
    std::unique_lock guard(status.lock);
    // AppKit can expose a new window after the first drawable retires
    // with zero presentedTime. Refit the existing picture without another
    // game step, upload, or advance of the renderer's history.
    auto *state = &state_;
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + std::chrono::seconds(10);
    while (!status.changed.wait_for(guard, std::chrono::milliseconds(200), [&] {
        return status.shown >= tick || status.closed;
    })) {
        if (Clock::now() >= deadline) {
            break;
        }
        dispatch_async(state->metal, ^{
          @autoreleasepool {
              state->renderer.redisplay(state->surface);
          }
        });
    }
    if (status.closed && state->renderer.presentation_error()) {
        return;
    }
    if (status.shown != tick) {
        throw std::runtime_error("Metal display not confirmed");
    }
    std::printf("Confirmed onscreen presentation of frame %llu\n",
                (unsigned long long)tick);
}

sound::OutputQueue *Window::speaker()
{
    return state_.speaker.get();
}

void Window::finish()
{
    dispatch_sync(state_.metal, ^{
                  });
    state_.renderer.cancel_presentation();
    state_.renderer.drain();
    state_.renderer.on_presented(nil);
    state_.renderer.on_presentation_error(nil);
    state_.renderer.on_picture_error(nil);
}

void start_appkit()
{
    [GameApplication sharedApplication];
}

// Play on a thread of its own while AppKit has this one. release then takes
// down what the session used. A quit through AppKit exits here, without a
// return.
static int run_beside_appkit(GameDelegate *delegate,
                             const std::function<int()> &play,
                             const std::function<void()> &release)
{
    int result = 1;
    std::thread owner;
    const std::function<void()> end = [&] {
        owner.join();
        release();
        delegate.over = true;
        if (delegate.leaving) {
            [NSApp replyToApplicationShouldTerminate:YES];
            return;
        }
        [NSApp stop:nil];
        [NSApp
            postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                         location:NSZeroPoint
                                    modifierFlags:0
                                        timestamp:0
                                     windowNumber:0
                                          context:nil
                                          subtype:0
                                            data1:0
                                            data2:0]
              atStart:NO];
    };
    owner = std::thread([&] {
        @autoreleasepool {
            result = play();
            auto *ended = &end;
            dispatch_async(dispatch_get_main_queue(), ^{
              (*ended)();
            });
        }
    });
    [NSApp run];
    return result;
}

int run_window(const char *shaders, bool interactive, RenderQuality quality,
               const std::function<int(Window &)> &play)
{
    @autoreleasepool {
        start_appkit();
        auto app = NSApp;
        [app setActivationPolicy:interactive
                                     ? NSApplicationActivationPolicyRegular
                                     : NSApplicationActivationPolicyAccessory];
        // The application and the window hold it weakly.
        __attribute__((objc_precise_lifetime)) GameDelegate *delegate =
            [GameDelegate new];
        app.delegate = delegate;
        auto frame = NSMakeRect(0, 0, 1280, 720);
        auto style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                     NSWindowStyleMaskMiniaturizable |
                     NSWindowStyleMaskResizable;
        auto *window =
            [[NSWindow alloc] initWithContentRect:frame
                                        styleMask:style
                                          backing:NSBackingStoreBuffered
                                            defer:NO];
        window.title = game_name;
        window.releasedWhenClosed = NO;
        window.delegate = delegate;
        window.contentAspectRatio = frame.size;
        auto *view = [[GameView alloc] initWithFrame:frame];
        view.wantsLayer = YES;
        window.contentView = view;
        [window makeFirstResponder:view];
        Window::State state(view, [NSString stringWithUTF8String:shaders],
                            quality);
        Window display(state);
        auto log = state.status;
        delegate.stop = ^{
          log->stop();
        };
        [window center];
        std::optional<Audio> audio;
        if (interactive) {
            state.speaker = std::make_unique<sound::OutputQueue>();
            audio.emplace(*state.speaker);
            state.controllers = std::make_unique<Controllers>();
            auto *port = &state.port;
            delegate.lostFocus = ^{
              [view releaseKeys];
              port->lose_focus();
            };
            auto *wake = &state.wake;
            delegate.seen = ^{
              wake->visible(window.occlusionState &
                            NSWindowOcclusionStateVisible);
            };
            [window makeKeyAndOrderFront:nil];
            delegate.seen();
            [app activate];
        } else {
            [window orderFront:nil];
        }
        const int result = run_beside_appkit(
            delegate, [&] { return play(display); },
            [&] {
                display.finish();
                [window orderOut:nil];
                delegate.lostFocus = nil;
                audio.reset();
                state.controllers.reset();
            });
        [window close];
        app.delegate = nil;
        if (auto error = state.renderer.presentation_error()) {
            throw PresentationError(error.UTF8String);
        }
        return result;
    }
}

int run_unshown(const char *shaders, const std::function<int(Window &)> &play)
{
    @autoreleasepool {
        start_appkit();
        auto app = NSApp;
        [app setActivationPolicy:NSApplicationActivationPolicyProhibited];
        __attribute__((objc_precise_lifetime)) GameDelegate *delegate =
            [GameDelegate new];
        app.delegate = delegate;
        auto *view = [[GameView alloc] initWithFrame:NSMakeRect(0, 0, 64, 64)];
        view.wantsLayer = YES;
        Window::State state(view, [NSString stringWithUTF8String:shaders]);
        Window window(state);
        auto log = state.status;
        delegate.stop = ^{
          log->stop();
        };
        const int result = run_beside_appkit(
            delegate, [&] { return play(window); }, [&] { window.finish(); });
        app.delegate = nil;
        if (auto error = state.renderer.presentation_error()) {
            throw PresentationError(error.UTF8String);
        }
        return result;
    }
}
} // namespace ngb::mac
