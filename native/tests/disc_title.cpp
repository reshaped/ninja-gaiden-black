#include "disc_input.h"
#include "archive_device.h"
#include "display_device.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "app/utility_drive.h"
#include "app/watch.h"
#include "observed.h"
#include "profile.h"
#include "mac/window.h"
#include "sound/output_queue.h"
#include "sound/ring.h"
#include "sound_output.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include "disc_picture.h"
#include "camera/view.h"
#include "movie_device.h"
#include "movie/player.h"
#include "game/boot.h"
#include "game/play.h"
#include "movie/movie.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/screens.h"
#include "map/play.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "menu/banner.h"
#include "menu/request.h"
#include "render/draw_queue.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "sound/stream.h"
#include <cri_adxt.h>
#include "screen/screen.h"
#include "system/main.h"
#include "system/task.h"
#include "file/install.h"
#include "file/partition.h"
#include "file/read.h"
#include "game/frame.h"
#include "render/graphics.h"
#include "ui/notice.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern void check_listing(const ngb::Profile &);
extern void check_damaged_settings(const ngb::Profile &, bool answered);
extern void check_chapter_prompt();
extern void check_chapter();
extern void check_route();
extern void check_entry();
extern void check_streams();
extern int tasks_step_count;
extern char install_copy_path[0x80];
extern void run_synthetic_start();

namespace
{
// Follow the main menu into play. The menu tasks choose the available
// difficulty and player set. Then play goes on as far as route_end says.
void check_new_game()
{
    assert(!movie_running && task_state(TASK_MENUS));
    bool difficulty = false, player = false, started = false;
    for (unsigned tick = 0; game_mode != MODE_PLAY; ++tick) {
        assert(tick < 6000 && tasks[0].function == game_main_loop);
        XINPUT_GAMEPAD pad{};
        if (!tick) {
            pad.bAnalogButtons[0] = 255; // A
        }
        device_step(pad);
        if (!tick) {
            assert((pads[0].pressed & PAD_A) &&
                   next_mode == MODE_DIFFICULTY_SELECT);
        }
        difficulty |= game_mode == MODE_DIFFICULTY_SELECT;
        player |= difficulty && game_mode == MODE_PLAYER_SET_SELECT;
        if (player && game_mode == MODE_NEW_GAME && !started) {
            started = true;
            if (synthetic_difficulty) {
                write_synthetic_difficulty();
            }
        }
    }
    assert(started);
    std::fputs("A -> difficulty, player set, New Game, play\n", stderr);
    check_play_start();
    assert(saved_game.difficulty ==
           synthetic_difficulty.value_or(new_game_difficulty));
    if (saved_game.difficulty) {
        check_opening_movie();
    }
    if (route_end == RouteEnd::Stage) {
        check_chapter_prompt();
        synthetic_starts ? synthetic_starts->check() : check_stage_start();
        return;
    }
    check_chapter();
    check_route();
    if (saved_game.difficulty) {
        check_entry();
    } else {
        check_streams();
    }
    if (route_end == RouteEnd::Quit) {
        assert(game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS));
        return;
    }
    if (route_end == RouteEnd::Session) {
        return; // The player may have closed the window anywhere.
    }
    assert(tasks[0].function == game_main_loop && game_mode == MODE_PLAY &&
           task_state(MAP_TASK) && task_state(DRAW_TASK));
}

// Time for a session that nobody watches. It passes only where the test or the
// session's own waits say so.
RealTime::Point test_time;
constexpr RealTime test_clock{
    [] { return test_time; },
    [](RealTime::Point due) { test_time = (std::max)(test_time, due); }};
constexpr double blank_seconds =
    double(ngb::BlankPeriod::num) / ngb::BlankPeriod::den;

double seconds(RealTime::Point time)
{
    return std::chrono::duration<double>(time.time_since_epoch()).count();
}

// How far a session and the game in it have come.
struct Progress {
    double time = seconds(test_time);
    int blanks = system_state.vertical_blanks;
    int steps = tasks_step_count;
    int turns = system_state.frame_count;

    Progress since(const Progress &start) const
    {
        return {time - start.time, blanks - start.blanks, steps - start.steps,
                turns - start.turns};
    }
};

// Synthetic. No route here enters a place that asks for 30 frames a second. Ask
// the way those places do, while the game installs. The startup movie that
// comes next has to run at its own rate, with one step for each picture of two
// blanks, and leave the game at 30 frames again.
class MovieAtHalfRate
{
    std::optional<Progress> start;
    bool done = false;

  public:
    void after_turn()
    {
        if (done) {
            return;
        }
        if (system_state.frame_count == 60) {
            frame_rate_request_30();
        }
        if (movie_running && !start) {
            assert(display_mode == DISPLAY_MODE_60 && frame_steps == 1);
            start.emplace();
        } else if (start && !movie_running) {
            const auto span = Progress().since(*start);
            const auto &film = ngb::movie_playback();
            assert(film.ended && !film.stopped);
            const double length = film.duration / 90000.0;
            std::printf("Startup movie of %.3f s, %d turns, %d steps, %d "
                        "blanks, %.3f s of a session\n",
                        length, span.turns, span.steps, span.blanks, span.time);
            assert(span.steps == span.turns);
            assert(std::abs(span.blanks - 2 * span.turns) <= 2);
            assert(std::abs(span.time - length) < 4 * blank_seconds);
            assert(display_mode == DISPLAY_MODE_30_OR_IMMEDIATE &&
                   frame_steps == 2);
            frame_rate_request_60();
            done = true;
        }
    }
    bool seen() const
    {
        return done;
    }
};

// At the menu the game takes one step and one poll per turn. A host stall
// loses deadlines but cannot add turns to the game or blanks to its audio.
void missed_deadline()
{
    pace_blanks(test_clock);
    const Progress start;
    const auto polls = device_calls().polls;
    test_time += std::chrono::milliseconds(110);
    device_step({});
    const auto late = Progress().since(start);
    assert(late.turns == 1 && late.blanks == 1 && late.steps == 1);
    assert(device_calls().polls == polls + 1);
    assert(std::abs(late.time - .110) < 1e-6);
    device_step({});
    const auto next = Progress().since(start);
    assert(next.turns == 2 && next.blanks == 2 && next.steps == 2);
    assert(device_calls().polls == polls + 2);
    assert(std::abs(next.time - 7 * blank_seconds) < 1e-6);
}

// A request within a task affects this present and the next scheduler pass.
// Characterize opposite requests too. They both compare against the active
// interval, so the second leaves the first pending but changes the step count.
void rate_during_step()
{
    assert(display_mode == DISPLAY_MODE_60_OR_IMMEDIATE && frame_steps == 1);
    assert(!task_state(SCENE_TASK));
    task_start(SCENE_TASK, [] {
        frame_rate_request_30();
        frame_rate_request_60();
        assert(display_mode_next == DISPLAY_MODE_30_OR_IMMEDIATE);
        assert(frame_steps == 1 && tasks_steps == 1);
        frame_rate_request_30();
        assert(frame_steps == 2 && tasks_steps == 1);
    });
    const auto polls = device_calls().polls;
    device_step({});
    assert(display_mode == DISPLAY_MODE_30_OR_IMMEDIATE);
    assert(display_mode_next == DISPLAY_MODE_NONE && tasks_steps_made == 1);
    assert(device_calls().polls == polls + 1);
    device_step({});
    assert(tasks_steps_made == 2 && device_calls().polls == polls + 3);
}

// The same request at the menu. A picture then stays up for two blanks and
// holds two steps, so the world, the music and a session keep their speed. That
// also holds when a turn takes longer than one of the two blanks.
void check_frame_rate()
{
    const int turns = 30;
    // Two tracks play while the title's fades into the menu's. How long the
    // files take to load decides whether that is over by now.
    while (std::any_of(std::begin(streams), std::end(streams), [](auto &s) {
        return s.player && s.kind == STREAM_KIND_TRACK_FADING_IN;
    })) {
        device_step({});
    }
    const auto run = [=](int mode, int each, double work) {
        // The pictures already queued show first.
        for (int i = 0; i < 4; ++i) {
            device_step({});
        }
        const auto track =
            std::find_if(std::begin(streams), std::end(streams), [](auto &s) {
                return s.player && s.kind == STREAM_KIND_TRACK;
            });
        assert(track != std::end(streams));
        int from, to, rate;
        ADXT_GetTime(track->player, &from, &rate);
        const auto ticks = GetTickCount();
        const Progress start;
        for (int i = 0; i < turns; ++i) {
            test_time += std::chrono::duration_cast<RealTime::Point::duration>(
                std::chrono::duration<double>(work * blank_seconds));
            device_step({});
        }
        const auto span = Progress().since(start);
        ADXT_GetTime(track->player, &to, &rate);
        const double heard = double(to - from) / rate;
        const double ticked = (GetTickCount() - ticks) / 1000.0;
        std::printf("Display mode %d, %d turns, %d blanks, %d steps, %.4f s of "
                    "music, %.3f s of ticks, %.4f s of a session\n",
                    display_mode, span.turns, span.blanks, span.steps, heard,
                    ticked, span.time);
        assert(display_mode == mode && display_mode_next == DISPLAY_MODE_NONE);
        assert(span.turns == turns && span.blanks == each * turns &&
               span.steps == each * turns);
        const double length = span.blanks * blank_seconds;
        // The library counts what a ring has played in blocks of 16 samples.
        // The chip's pitch is within half of a 4096th of an octave of the rate.
        assert(std::abs(heard - length) < 16.0 / rate + length / 8192);
        assert(std::abs(ticked - length) < .002);
        assert(std::abs(span.time - length) < 1e-6);
    };
    run(DISPLAY_MODE_60_OR_IMMEDIATE, 1, .5);
    missed_deadline();
    rate_during_step();
    run(DISPLAY_MODE_30_OR_IMMEDIATE, 2, .5);
    run(DISPLAY_MODE_30_OR_IMMEDIATE, 2, 1.5);
    // By the Mac's own clock no turn can end before its blanks either.
    const auto start = mac_clock.now();
    const int blanks = system_state.vertical_blanks;
    pace_blanks(mac_clock);
    for (int i = 1; i <= turns; ++i) {
        device_step({});
        assert(seconds(mac_clock.now()) - seconds(start) >
               2 * i * blank_seconds - 1e-6);
    }
    const double passed = seconds(mac_clock.now()) - seconds(start);
    std::printf("%d turns of two blanks took %.4f s on the Mac\n", turns,
                passed);
    assert(system_state.vertical_blanks - blanks == 2 * turns);
    pace_blanks(test_clock);
    frame_rate_request_60();
    frame_rate_request_30();
    assert(display_mode_next == DISPLAY_MODE_60_OR_IMMEDIATE &&
           frame_steps == 2);
    frame_rate_request_60();
    run(DISPLAY_MODE_60_OR_IMMEDIATE, 1, .5);
}

// Synthetic. A read that fails for good calls this hook in its task, which then
// shows pictures of its own and never returns. The game keeps its rate and
// polls the pads, and the program around it can still end. The caller does.
void check_fatal_notice()
{
    // A slow read can still be on its way.
    while (task_state(READ_TASK)) {
        device_step({});
    }
    assert(read_failure_hook == notice_fatal_show);
    task_start(READ_TASK, read_failure_hook);
    device_step({});
    const int frame = system_state.frame_count;
    const int blanks = system_state.vertical_blanks;
    for (int i = 0; i < 30; ++i) {
        device_step({});
        assert(task_current == READ_TASK && pad_notice.text == NOTICE_FATAL);
    }
    assert(system_state.frame_count == frame &&
           system_state.vertical_blanks - blanks == 30);
    std::puts("A failed read shows its own pictures, one for each blank");
}

// Synthetic. The same while the game installs. The worker that copies the
// archives is a thread of its own on the console, and goes on beside the
// notice.
void check_failed_install()
{
    // The reads take the Mac's time and not the game's.
    const auto began = std::chrono::steady_clock::now();
    const auto step = [=] {
        assert(std::chrono::steady_clock::now() - began <
               std::chrono::minutes(5));
        device_step({});
    };
    // The played rate could finish the archive before the read fails.
    silence_drive(1 << 20);
    while (install_copy_status != INSTALL_COPYING || !copied_bytes() ||
           task_state(READ_TASK)) {
        step();
    }
    const size_t before = copied_bytes();
    check_fatal_notice();
    silence_drive(SIZE_MAX);
    while (copied_bytes() == before) {
        step();
    }
    assert(install_copy_status == INSTALL_COPYING ||
           install_copy_status == INSTALL_COPIED);
    std::printf("The install went on behind it, past %zu bytes\n", before);
}

// Synthetic. The game's commands hold the copy between two chunks. A drive that
// then stays silent has the source's five seconds before the copy gives up,
// which stops the game on the disc error in its next turn.
void check_dead_drive()
{
    assert(played_copy());
    constexpr size_t part = 1 << 20;
    const auto copy_to = [](size_t bytes) {
        silence_drive(bytes);
        for (unsigned turn = 0; copied_bytes() != bytes; ++turn) {
            assert(turn < 120);
            device_step({});
        }
    };
    copy_to(part);
    silence_drive(SIZE_MAX);
    install_copy_command = INSTALL_COPY_PAUSE;
    const unsigned worked = worker_turns();
    for (int turn = 0; turn < 30; ++turn) {
        device_step({});
        assert(copied_bytes() == part);
    }
    // A sleep of 50 ms is three blanks. The first can end early.
    assert(worker_turns() - worked <= 11);
    assert(install_copy_command == INSTALL_COPY_PAUSED);
    install_copy_command = INSTALL_COPY_RUN;
    copy_to(2 * part);
    silence_drive(SIZE_MAX);
    install_copy_command = INSTALL_COPY_STOP;
    for (unsigned turn = 0; install_copy_status != INSTALL_COPY_IDLE; ++turn) {
        assert(turn < 4);
        device_step({});
    }
    assert(ngb::utility_file(install_copy_path)->size() == 2 * part);
    // The game deletes that part and starts over.
    copy_to(part);
    const auto last = GetTickCount();
    while (install_copy_status == INSTALL_COPYING) {
        device_step({});
    }
    const auto silent = GetTickCount() - last;
    std::printf("The copy gave up after %lu ms without a chunk\n", silent);
    assert(install_copy_status == INSTALL_COPY_TIMED_OUT);
    assert(silent >= 5000 && silent < 5100);
}

// Synthetic. The first read waits for a drive to wake. Turns take next to no
// time here, so polls that only counted the game's time would soon run out.
void check_slow_drive()
{
    using Clock = std::chrono::steady_clock;
    assert(played_copy());
    constexpr std::chrono::seconds wake{2};
    ngb::delay_stream_read(wake);
    while (install_copy_status != INSTALL_COPYING) {
        device_step({});
    }
    const auto start = Clock::now();
    const unsigned worked = worker_turns();
    unsigned polls = 0;
    for (device_step({}); !copied_bytes(); device_step({})) {
        assert(install_copy_status == INSTALL_COPYING);
        polls = worker_turns() - worked;
        assert(polls <= (Clock::now() - start) / played_slow_poll + 4);
    }
    std::printf("The drive woke after %u polls\n", polls);
    assert(Clock::now() - start > wake / 2 && polls > 4);
}

// Takes the mix as a sound device would, by the Mac's clock, and drops it.
class SilentDevice
{
    std::atomic<bool> closed{};
    ngb::sound::OutputQueue &speaker;

  public:
    unsigned pulls = 0, heard = 0;

  private:
    std::thread thread{[this] {
        std::array<float, 512> left, right;
        for (auto due = mac_clock.now(); !closed; ++pulls) {
            heard += !speaker.silent();
            speaker.render(left.data(), right.data(), left.size());
            due += std::chrono::nanoseconds(1000000000LL * left.size() /
                                            ngb::sound::mix_rate);
            mac_clock.sleep_until(due);
        }
    }};

  public:
    explicit SilentDevice(ngb::sound::OutputQueue &speaker) : speaker(speaker)
    {
    }
    void close()
    {
        closed = true;
        thread.join();
    }
};

// Synthetic. The session of a window that is never shown, from the boot into
// the install. It asks for 30 frames a second on the way and closes the window.
// The Mac can be late, but the session may never be ahead of its blanks. At the
// source's own rate the first archive would need twice as many.
void check_session(ngb::mac::Window &window)
{
    // Only a window that somebody plays in opens a sound device.
    assert(!window.speaker());
    ngb::sound::OutputQueue speaker;
    SilentDevice device(speaker);
    const auto time = mac_clock.now();
    const Progress start;
    {
        const Heard session(&speaker);
        observe_turn = [] {
            if (system_state.frame_count == 120) {
                frame_rate_request_30();
            } else if (system_state.frame_count == 180) {
                presentation_window->close();
            }
        };
        run_session(window);
        observe_turn = nullptr;
    }
    const auto span = Progress().since(start);
    const double passed = seconds(mac_clock.now()) - seconds(time);
    device.close();
    auto listener = ngb::listen({});
    assert(!listener || std::getenv("NGB_TEST_SOUND"));
    ngb::listen(std::move(listener));
    std::printf("A sound device would have played in %u of its %u pulls\n",
                device.heard, device.pulls);
    assert(device.heard);
    std::printf("A session of %d turns, %d steps and %d blanks took %.3f s\n",
                span.turns, span.steps, span.blanks, passed);
    assert(span.turns == 180 && span.blanks >= 120 + 2 * 60 - 4);
    assert(passed > span.blanks * blank_seconds - 1e-6);
    assert(install_record_get(INSTALL_STARTUP_ARCHIVE));
}
} // namespace

thread_local FightSession fight_session;

void play_from_fight()
{
    // From here on it is the app's session, which no test looks into.
    unwatch_session();
    const unsigned seen = submitted().strips;
    std::fputs("The first fight. The pad is yours.\n", stderr);
    static thread_local int turns;
    turns = 0;
    if (!fight_session.shown) {
        assert(player_control);
        session_watch.turn = [](const DeviceCalls &) {
            assert(play_step_ran);
            if (++turns == 60) {
                fight_session.window->close();
            }
        };
    }
    play_in(*fight_session.window);
    assert(fight_session.shown || turns == 60);
    assert(submitted().strips == seen);
}

void check_title(const ngb::Profile &profile, BootRun run)
{
    if (run == BootRun::Unshown) {
        check_session(*presentation_window);
        return;
    }
    if (run == BootRun::Attract) {
        check_attract();
        return;
    }
    if (run == BootRun::FailedRead) {
        check_failed_install();
        return;
    }
    if (run == BootRun::DeadDrive) {
        check_dead_drive();
        return;
    }
    if (run == BootRun::SlowDrive) {
        check_slow_drive();
        return;
    }
    bool movie = false;
    bool early = false;
    bool start = false;
    bool skipped = false;
    unsigned menu_turns = 0;
    unsigned notice_turns = 0;
    std::optional<MovieAtHalfRate> half_rate;
    if (run == BootRun::Title) {
        pace_blanks(test_clock);
        half_rate.emplace();
    }
    // A run that skips the startup movie leaves these three to the title's own.
    const bool screens = pictures_enabled() && !skip_startup_movie;
    const bool damaged =
        run == BootRun::DamagedSettings || run == BootRun::DamagedOrder;
    for (unsigned frame = 0; frame < 12000; ++frame) {
        XINPUT_GAMEPAD input{};
        auto &title = menu_banner.title;
        const unsigned entrance =
            title_screen_rise_steps + title_screen_enter_steps;
        bool press = false;
        // The title writes its settings first, unless they are damaged.
        const bool settled = damaged || profile.revision() > 0;
        if (game_mode == MODE_ATTRACT && settled &&
            title.mode == TITLE_ENTERING) {
            assert(tasks[0].function == game_main_loop);
            if (!early && title.steps && title.steps < entrance) {
                early = press = true;
            } else if (early && !start && title.steps >= entrance &&
                       !(screen_flags & SCREEN_DISSOLVING)) {
                start = press = true;
            }
        }
        const bool skip = skip_startup_movie && movie_running && !skipped;
        if (skip) {
            input.bAnalogButtons[1] = 255; // B
        }
        // Damaged settings hold the game at a notice before the menu opens.
        if (damaged && game_mode == MODE_MAIN_MENU &&
            mode_files_state == MODE_FILES_LOADED && !task_state(TASK_MENUS) &&
            ++notice_turns == 40) {
            check_damaged_settings(profile, false);
            input.bAnalogButtons[0] = 255; // A
        }
        unsigned before = title.steps;
        if (press) {
            input.wButtons = XINPUT_GAMEPAD_START;
        }
        if (presentation_window && presentation_window->closing()) {
            throw std::runtime_error("window closed during startup");
        }
        if (screens) {
            if (!movie && movie_running &&
                ngb::movie_playback().converted >= 120) {
                picture_screen("startup-movie", frame);
                movie = true;
            } else if (game_mode == MODE_ATTRACT &&
                       title.mode == TITLE_ENTERING &&
                       title.steps + 1 == entrance) {
                picture_screen("title", frame);
            } else if (menu_turns == 34) {
                picture_screen("main-menu", frame);
            }
        }
        device_step(input);
        if (!frame) {
            // The game has applied its settings.
            const auto &gpu = D3D__pDevice->gpu;
            assert(!std::memcmp(&gpu.ramps[gpu.ramp], &gamma_ramp,
                                sizeof(gamma_ramp)));
        }
        if (half_rate) {
            half_rate->after_turn();
        }
        if (skip) {
            const auto &film = ngb::movie_playback();
            assert(game_mode == MODE_ATTRACT && !movie_running &&
                   film.stopped && !film.ended);
            skipped = true;
        }
        if (press) {
            assert(pads[0].pressed & PAD_START);
            if (!start) {
                assert(game_mode == MODE_ATTRACT &&
                       title.mode == TITLE_ENTERING);
            } else {
                assert(game_mode == MODE_MENU_FADE &&
                       title.mode == TITLE_LEAVING);
            }
            std::printf("Title step %u of %u, Start %s\n", before, entrance,
                        start ? "accepted" : "ignored");
        }
        if (game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS)) {
            assert(early && start && skipped == skip_startup_movie &&
                   !menu_done && menu_task_request == MENU_TASK_MAIN_MENU);
            if (++menu_turns == 35) {
                if (damaged) {
                    assert(notice_turns == 40);
                    check_damaged_settings(profile, true);
                    // The game comes back to the menu without another notice.
                    check_soft_reset();
                    check_damaged_settings(profile, true);
                    return;
                }
                const auto saved_run =
                    run == BootRun::Continue        ? check_continue
                    : run == BootRun::StaleContinue ? check_stale_continue
                    : run == BootRun::RefusedSave   ? check_refused_save
                    : run == BootRun::SaveOver      ? check_save_over
                    : run == BootRun::Link          ? link_run
                                                    : nullptr;
                if (saved_run) {
                    if (pictures_enabled()) {
                        check_screen_pictures();
                    }
                    saved_run();
                    return;
                }
                check_listing(profile);
                // Effects that face the camera take their matrix from here. The
                // game turns three rows and columns of it, and leaves the last
                // number as camera_reset copied it at the start.
                assert(camera_matrices.rotation._44 == 1);
                if (screens) {
                    check_screen_pictures();
                }
                assert(!system_save_unread && !system_save.save_order.count);
                assert(profile.revision() >= 1 && task_state(DRAW_TASK));
                std::printf("game_main_loop -> menu at frame %u, slot %d "
                            "active for %u frames, settings revision %lld\n",
                            frame, TASK_MENUS, menu_turns,
                            (long long)profile.revision());
                if (run == BootRun::Connected) {
                    // Restart from the menu, then again from play.
                    if (route_end == RouteEnd::Restart) {
                        check_soft_reset();
                    }
                    check_new_game();
                    // A restart also saves what the player has watched.
                    if (route_end == RouteEnd::Restart || kept_profile) {
                        check_soft_reset();
                    }
                } else if (run == BootRun::Options) {
                    check_options();
                } else if (run == BootRun::SyntheticStart) {
                    run_synthetic_start();
                } else if (half_rate) {
                    assert(half_rate->seen());
                    check_frame_rate();
                    check_fatal_notice();
                }
                return;
            }
        }
    }
    std::fprintf(stderr, "No menu, mode %d, files %d, title %d step %u\n",
                 game_mode, mode_files_state, menu_banner.title.mode,
                 menu_banner.title.steps);
    std::abort();
}
