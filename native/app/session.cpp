#include "session.h"
#include "archive_device.h"
#include "console.h"
#include "display_device.h"
#include "draws.h"
#include "fiber.h"
#include "file_cache.h"
#include "picture.h"
#include "profile.h"
#include "sound_device.h"
#include "sound_output.h"
#include "stream_device.h"
#include "teardown.h"
#include "utility_drive.h"
#include "watch.h"
#include "flash_step/flash_step.h"
#include "skips.h"
#include "flash_step_hooks.h"
#include "mac/window.h"
#include "sound/output_queue.h"
#include "d3d8/device.h"
#include "file/root.h"
#include "game/play.h"
#include "input/gamepad.h"
#include "sound/play.h"
#include "system/main.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstring>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

extern void xbox_main();
extern void protect_unused_devices();

XPP_DEVICE_TYPE XDEVICE_TYPE_GAMEPAD_TABLE{1, 0, 1};
XPP_DEVICE_TYPE XDEVICE_TYPE_MEMORY_UNIT_TABLE{};

namespace
{
XINPUT_STATE input;
ngb::mac::PortSample player_port;
const PortDevice *port_device;
unsigned losses_seen;
bool opened;
DeviceCalls calls;
int listener;
} // namespace

const DeviceCalls &device_calls()
{
    return calls;
}

void XInitDevices(DWORD count, XDEVICE_PREALLOC_TYPE *asked)
{
    assert(count == 2 && asked[0].DeviceType == XDEVICE_TYPE_GAMEPAD &&
           asked[0].dwPreallocCount == 4 && !asked[1].DeviceType);
}

DWORD XGetDevices(XPP_DEVICE_TYPE *type)
{
    assert(type == XDEVICE_TYPE_GAMEPAD);
    return type->CurrentConnected;
}

// The game asks this first in each of its polls, and once in each.
BOOL XGetDeviceChanges(XPP_DEVICE_TYPE *type, DWORD *added, DWORD *removed)
{
    // The ranking screen looks for the accounts on memory units.
    if (type == XDEVICE_TYPE_MEMORY_UNIT) {
        *added = *removed = 0;
        return FALSE;
    }
    assert(type == XDEVICE_TYPE_GAMEPAD);
    const auto &gpu = D3D__pDevice->gpu;
    calls.pictures_waiting = gpu.queued_count - gpu.flip_count;
    ++calls.polls;
    // Between turns, as the session ends, the port stays as it was.
    if (port_device) {
        player_port = port_device->poll();
    }
    calls.empty_ports += !player_port.connected;
    // A pad that went and came back between two polls is in both.
    *removed = player_port.losses != losses_seen;
    *added = player_port.connected && (*removed || !type->CurrentConnected);
    losses_seen = player_port.losses;
    type->CurrentConnected = player_port.connected;
    auto pad = std::bit_cast<XINPUT_GAMEPAD>(player_port.pad);
    ngb::flash::button(pad.wButtons & ngb::mac::flash_step_button);
    pad.wButtons &= ~ngb::mac::flash_step_button;
    if (std::memcmp(&pad, &input.Gamepad, sizeof(pad))) {
        input.Gamepad = pad;
        ++input.dwPacketNumber;
    }
    return *added || *removed;
}

HANDLE XInputOpen(XPP_DEVICE_TYPE *type, DWORD port, DWORD slot,
                  XINPUT_POLLING_PARAMETERS *options)
{
    assert(!opened && type == XDEVICE_TYPE_GAMEPAD);
    assert(!port && slot == XDEVICE_TOP_SLOT && !options);
    opened = true;
    return &input;
}

void XInputClose(HANDLE device)
{
    assert(opened && device == &input);
    opened = false;
}

DWORD XInputGetCapabilities(HANDLE device, XINPUT_CAPABILITIES *caps)
{
    assert(opened && device == &input);
    *caps = {};
    caps->SubType = XINPUT_DEVSUBTYPE_GC_GAMEPAD;
    std::memset(&caps->In, 0xff, sizeof(caps->In));
    std::memset(&caps->Out, 0xff, sizeof(caps->Out));
    return 0;
}

DWORD XInputGetState(HANDLE device, XINPUT_STATE *state)
{
    assert(opened && device == &input);
    *state = input;
    return 0;
}

DWORD XInputSetState(HANDLE device, XINPUT_FEEDBACK *feedback)
{
    assert(opened && device == &input && !feedback->Header.dwStatus);
    ++calls.feedbacks;
    if (port_device && port_device->rumble) {
        const auto &speeds = feedback->Rumble;
        port_device->rumble(speeds.wLeftMotorSpeed, speeds.wRightMotorSpeed);
    }
    return 0;
}

HRESULT IDirectSound_SetPosition(LPDIRECTSOUND sound, FLOAT x, FLOAT y, FLOAT z,
                                 DWORD apply)
{
    assert(!listener && sound == dsound && !x && !y && !z &&
           apply == DS3D_DEFERRED);
    ngb::place_listener(x, y, z);
    ++listener;
    return 0;
}
HRESULT IDirectSound_SetVelocity(LPDIRECTSOUND sound, FLOAT x, FLOAT y, FLOAT z,
                                 DWORD apply)
{
    assert(listener == 1 && sound == dsound && !x && !y && !z &&
           apply == DS3D_DEFERRED);
    ngb::move_listener(x, y, z);
    ++listener;
    return 0;
}
HRESULT IDirectSound_CommitDeferredSettings(LPDIRECTSOUND sound)
{
    assert(listener == 2 && sound == dsound);
    listener = 0;
    ngb::commit_sounds();
    ++calls.commits;
    return 0;
}

// Blanks come on a steady beat from the first call of pace_blanks. Without one
// the game takes each blank at once, as most tests do.
static const RealTime *real_time;
static RealTime::Point first_beat;
static int64_t beat;
static unsigned blanks_passed;
void pace_blanks(const RealTime &time)
{
    real_time = &time;
    first_beat = time.now();
    beat = blanks_passed = 0;
}

// Wait for the last blank that this turn had. A turn can take as long as all of
// its blanks. If it took longer, the blanks that went by are lost, and the game
// never hears of them.
static void wait_for_blanks()
{
    using Blank = std::chrono::duration<int64_t, ngb::BlankPeriod>;
    if (!real_time || !blanks_passed) {
        return;
    }
    const auto due = [] {
        return first_beat +
               std::chrono::duration_cast<RealTime::Point::duration>(
                   Blank(beat));
    };
    beat += blanks_passed;
    blanks_passed = 0;
    const auto late = std::chrono::floor<Blank>(real_time->now() - due());
    beat += (std::max)(late.count(), int64_t(0));
    real_time->sleep_until(due());
}

void service_audio()
{
    ngb::pass_sound_blank();
    ngb::pass_stream_blank();
    if (session_watch.blank) {
        session_watch.blank();
    }
}

// The sound clocks and the tick count advance by one interval at each blank.
static void blank_passed()
{
    service_audio();
    pass_utility_blank();
    ++blanks_passed;
}

void close_pads()
{
    if (gamepads[0].handle) {
        XInputClose(gamepads[0].handle);
    }
    assert(!opened);
}

void connect_display()
{
    ngb::display_events = {begin_device_frame, ngb::yield_game, blank_passed};
}

void boot_game()
{
    watch_frame_task_starts();
    ngb::run_game(xbox_main);
    // graphics_start shows a black picture before the game has any tasks.
    assert(D3D__pDevice->gpu.channel_memory.swap_count == 1 && !calls.polls);
}

static bool left;
bool game_left()
{
    return left;
}

// The console starts the other program and never comes back.
DWORD XLaunchNewImageA(const char *, void *)
{
    left = true;
    for (;;) {
        ngb::yield_game();
    }
}

// The game's stack is only ever started by boot_game.
static void not_booted()
{
    assert(!"No game has booted");
}

void device_step(const XINPUT_GAMEPAD &sample)
{
    port_step({[&] {
                   return ngb::mac::PortSample{
                       std::bit_cast<ngb::mac::RawPad>(sample), true,
                       losses_seen};
               },
               nullptr});
}

// Let the game go on until it swaps again.
void port_step(const PortDevice &device_on_port)
{
    port_device = &device_on_port;
    if (stream_pictures && !picture_started()) {
        picture_start();
    }
    auto *device = D3D__pDevice;
    if (!device) {
        not_booted();
    }
    const auto before = device_calls();
    const unsigned swaps = device->gpu.channel_memory.swap_count;
    ngb::run_game(not_booted);
    port_device = nullptr;
    if (left) {
        picture_drop();
        return;
    }
    count_frame_task_starts();
    assert(device->gpu.channel_memory.swap_count == swaps + 1);
    service_utility();
    picture_end();
    if (session_watch.turn) {
        session_watch.turn(before);
    }
    wait_for_blanks();
}

const RealTime mac_clock{
    std::chrono::steady_clock::now,
    [](RealTime::Point due) { std::this_thread::sleep_until(due); }};

// Whoever listened before this goes on listening beside it, and again after it.
static ngb::Listener other_listener;

Heard::Heard(ngb::sound::OutputQueue *speaker) : listens_(speaker)
{
    if (!listens_) {
        return;
    }
    other_listener = ngb::listen({});
    ngb::listen([speaker](const ngb::BlankSound &blank) {
        if (other_listener) {
            other_listener(blank);
        }
        speaker->push(blank.mix);
    });
}

Heard::~Heard()
{
    if (listens_) {
        ngb::listen(std::exchange(other_listener, {}));
    }
}

void run_session(ngb::mac::Window &window)
{
    pace_blanks(mac_clock);
    play_copy();
    ngb::flash_step_enabled = ngb::flash_step != nullptr;
    bool enabled = ngb::flash_step_enabled;
    auto layout = ngb::mac::Layout::original;
    const PortDevice device{
        [&] { return window.poll_pad(layout); },
        [&](uint16_t left, uint16_t right) { window.rumble(left, right); }};
    // The game makes its tasks on its first turn and its screens on its second.
    // release_game takes both down, so a quit has to wait for them.
    for (int turn = 0;; ++turn) {
        if (enabled != ngb::flash_step_enabled) {
            enabled = ngb::flash_step_enabled;
            ngb::Profile::save_flash_step(enabled);
        }
        if (turn >= 2 && (window.closing() || left)) {
            break;
        }
        if (enabled && layout != ngb::mac::Layout::flash_step) {
            ngb::flash::turn_on();
        } else if (!enabled && ngb::flash_step) {
            ngb::flash::turn_off();
        }
        layout =
            enabled ? ngb::mac::Layout::flash_step : ngb::mac::Layout::original;
        port_step(device);
        window.playing(!play_menu_out);
        window.settings_saved(!ngb::Profile::unsaved_settings());
    }
    window.playing(false);
    // The game cannot stop what it started any more.
    window.rumble(0, 0);
}

void play_in(ngb::mac::Window &window)
{
    uint64_t tick = 0;
    show_picture = [&](std::shared_ptr<const ngb::frame::Frame> frame) {
        window.submit(std::move(frame), ++tick);
    };
    stream_pictures = true;
    {
        const Heard heard(window.speaker());
        run_session(window);
    }
    stream_pictures = false;
    show_picture = nullptr;
}

std::string play_session(const ngb::content::Disc &disc, const char *profile,
                         ngb::mac::Window &window, const PlayOptions &options)
{
    protect_unused_devices();
    ngb::skips_unseen = true;
    ngb::skip_startup_warning = true;
    console_widescreen = options.widescreen;
    std::strcpy(game_root, "d:\\");
    std::optional<ngb::ArchiveDevice> mounted;
    std::optional<ngb::Profile> saves;
    try {
        mounted.emplace(disc);
        saves.emplace(profile);
        if (options.flash_step || saves->flash_step_enabled()) {
            ngb::flash::turn_on();
        }
    } catch (const std::runtime_error &error) {
        if (!mounted) {
            throw LaunchError(std::string("Cannot mount the disc. ") +
                              error.what());
        }
        throw LaunchError(std::string("Cannot open the save profile at ") +
                          profile + ".\n\n" + error.what());
    }
    connect_display();
    boot_game();
    play_in(window);
    release_game();
    const char *unsaved = ngb::Profile::unsaved_settings();
    return unsaved ? unsaved : "";
}
