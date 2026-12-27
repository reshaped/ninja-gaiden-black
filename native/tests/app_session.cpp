// The app's own session around a window that is never shown, with a disposable
// folder for its saves. Nothing here but the end of the session is a test's.
#include "app/disc_folder.h"
#include "app/picture.h"
#include "app/session.h"
#include "app/stop_notice.h"
#include "app/watch.h"
#include "mac/window.h"
#include "flash_step_hooks.h"
#include "fiber.h"
#include "profile.h"
#include "sound_output.h"
#include "stop.h"
#include "appkit_quit.h"
#include "d3d8types.h"
#include "file/install.h"
#include "game/boot.h"
#include "input/pad.h"
#include "movie/player.h"
#include "online/screen.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <malloc/malloc.h>
#include <sqlite3.h>
#include <string>
#include <sys/clonefile.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

// No header declares these two.
extern int logon_new_account(unsigned char port);
extern void menu_launch_title(int choice);

namespace fs = std::filesystem;

namespace
{
ngb::mac::Window *shown;
// The game counts its frames from 0 again after each of the title's demos.
int turns, last_turn = -1;
// the window starts in 4:3 unless the test requests widescreen
PlayOptions options{.widescreen = false};
bool saved_step, saw_movie;

void end_after_turns(const DeviceCalls &)
{
    // Every thousand turns say how much memory is in use.
    if (++turns % 1000 == 0) {
        malloc_statistics_t use{};
        malloc_zone_statistics(nullptr, &use);
        std::printf("Turn %d, %u blocks, %zu bytes in use\n", turns,
                    use.blocks_in_use, use.size_in_use);
        std::fflush(stdout);
    }
    assert(!startup_screen_loaded);
    saw_movie |= movie_running != 0;
    const bool menu =
        last_turn >= 180 && !options.widescreen && !options.flash_step;
    const bool initial = saved_step || options.flash_step;
    assert(bool(ngb::flash_step) == (initial != (menu && turns > 45)));
    if (menu && turns == 45) {
        // Simulate leaving Options. flash_step_options drives the menu by pad.
        assert(ngb::flash_step_enabled == initial);
        ngb::flash_step_enabled = !initial;
    }
    if (turns == last_turn) {
        shown->close();
    }
}

void stop_in_play(const DeviceCalls &)
{
    if (system_state.frame_count == 30) {
        assert(!"a stop for the notice");
    }
}

// Give the picture a draw that it cannot take, beside each that it can.
void lack_in_play(unsigned, unsigned count, const void *data, unsigned stride)
{
    picture_inline(D3DPT_TRIANGLELIST, count, data, stride);
}

void quit_in_play(const DeviceCalls &)
{
    // An impatient player asks again while the session has yet to end.
    if (++turns == 30) {
        for (int i = 0; i < 2; ++i) {
            quit_by_appkit();
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
}

void fault_in_play(const DeviceCalls &)
{
    if (system_state.frame_count == 30) {
        static volatile int *volatile nowhere;
        *nowhere = 1;
    }
}

// Another session stores the first settings of this profile. The game's own
// come too late then, and the game does not notice.
void lose_settings(const DeviceCalls &)
{
    if (++turns == 30) {
        sqlite3 *other;
        assert(!sqlite3_open(ngb::Profile::filename(), &other));
        assert(!sqlite3_exec(other,
                             "INSERT INTO settings VALUES(1,1,zeroblob(1288))",
                             nullptr, nullptr, nullptr));
        assert(!sqlite3_close(other));
        system_save_write();
    } else if (turns == 60) {
        shown->close();
    }
}

// Leave for another program as the game's own menus do, once from the ranking
// screen for the Dashboard and once from the code menu for another game.
void leave_for_dashboard()
{
    pads[0].pressed = PAD_A;
    logon_new_account(0);
}
void leave_for_game()
{
    menu_launch_title(0);
}
TaskFunction leave;
void leave_in_play(const DeviceCalls &)
{
    ++turns;
    assert(turns <= 31);
    if (turns == 30) {
        system_save_write();
        task_start(ONLINE_SCREEN_TASK, leave);
    }
}

std::string unsaved;
int play(const ngb::content::Disc &disc, const fs::path &saves)
{
    return ngb::mac::run_unshown(
        NGB_SHADER_DIRECTORY, [&](ngb::mac::Window &window) {
            shown = &window;
            if (!last_turn) {
                window.close();
            }
            unsaved = play_session(disc, saves.c_str(), window, options);
            std::puts("The session ended");
            std::fflush(stdout);
            return 0;
        });
}

std::string contents(const fs::path &file)
{
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

// A refusal before boot must get back to the owner of the window. The game
// has no pending work to unwind and no reason to rewrite the player's profile.
void check_refused_profile(const ngb::content::Disc &disc, const fs::path &path,
                           bool busy)
{
    sqlite3 *db;
    assert(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    const char *setup = busy ? "PRAGMA user_version=1; BEGIN EXCLUSIVE"
                             : "PRAGMA application_id=0x4e474253;"
                               "PRAGMA user_version=99";
    assert(sqlite3_exec(db, setup, nullptr, nullptr, nullptr) == SQLITE_OK);
    const auto before = contents(path);
    std::string refused;
    const int result = ngb::mac::run_unshown(
        NGB_SHADER_DIRECTORY, [&](ngb::mac::Window &window) {
            window.close();
            try {
                play_session(disc, path.c_str(), window, options);
            } catch (const LaunchError &error) {
                refused = error.what();
                return 1;
            }
            return 0;
        });
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(result == 1 && !before.empty() && contents(path) == before);
    assert(!ngb::game_thread() && !device_calls().polls);
    assert(refused.find(path.string()) != std::string::npos);
    assert(refused.find(busy ? "locked" : "version") != std::string::npos);
    std::printf("The owner received the profile refusal before boot\n");
}

void expect_incomplete(const fs::path &folder, const char *part)
{
    try {
        ngb::app::open_disc(folder);
    } catch (const ngb::app::DiscComplaint &error) {
        std::printf("%s\n", error.what());
        assert(std::strstr(error.what(), "is not complete"));
        assert(std::strstr(error.what(), part));
        return;
    }
    assert(!"An incomplete disc was taken");
}

// Copies of the disc as a broken extraction leaves it. Each file is a clone,
// which takes no space, a link where the volume has no clones, or a copy where
// the disc is on another volume.
void check_incomplete(const fs::path &root, const fs::path &folder)
{
    const auto copy = [](const fs::path &from, const fs::path &to) {
        if (clonefile(from.c_str(), to.c_str(), 0)) {
            std::error_code error;
            fs::create_hard_link(from, to, error);
            if (error) {
                fs::copy_file(from, to);
            }
        }
    };
    fs::create_directory(folder);
    copy(root / "default.xbe", folder / "default.xbe");
    expect_incomplete(folder, "Missing disc file");
    for (const auto &file : fs::directory_iterator(root)) {
        if (file.is_regular_file() &&
            !fs::exists(folder / file.path().filename())) {
            copy(file.path(), folder / file.path().filename());
        }
    }
    expect_incomplete(folder, "Missing disc file movie/");
    fs::create_directory(folder / "movie");
    for (const auto &file : fs::directory_iterator(root / "movie")) {
        std::ofstream(folder / "movie" / file.path().filename());
    }
    expect_incomplete(folder, " is empty");
}

// Where the child leaves what a dialog would have shown.
std::string shown_report;
void keep_report(const char *report)
{
    const int file = open(shown_report.c_str(), O_CREAT | O_WRONLY, 0600);
    if (file < 0 || write(file, report, std::strlen(report)) < 0) {
        _exit(1);
    }
    close(file);
}

// Compile the dialog's script. Running it would open the dialog.
void check_dialog(const fs::path &folder)
{
    const auto compiled = folder / "dialog.scpt";
    const pid_t child = fork();
    if (!child) {
        execl("/usr/bin/osacompile", "osacompile", "-o", compiled.c_str(), "-e",
              ngb::app::stop_dialog, nullptr);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && !WEXITSTATUS(status) && fs::exists(compiled));
}

// A quit that AppKit asked for ends the process from inside AppKit, after the
// session. Should the app refuse it instead, a logout would be called off.
constexpr int quit_refused = 3;
void check_quit(const char *self, const char *root, const fs::path &folder)
{
    fs::create_directory(folder);
    const auto said = folder / "said";
    const pid_t child = fork();
    if (!child) {
        const int file = open(said.c_str(), O_CREAT | O_WRONLY, 0600);
        dup2(file, STDOUT_FILENO);
        execl(self, self, root, "--quitting", folder.c_str(), nullptr);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && !WEXITSTATUS(status));
    assert(contents(said).find("The session ended") != std::string::npos);
    std::puts("A quit through AppKit waited for the session");
}

// The console would show the other program now. Here the session is over, with
// all that it stored. The child says by a status of its own that the session
// came back to it, because the process could also end from inside.
constexpr int session_over = 4;
void check_leave(const char *self, const char *root, const fs::path &folder,
                 const char *kind)
{
    fs::create_directory(folder);
    const pid_t child = fork();
    if (!child) {
        execl(self, self, root, kind, folder.c_str(), nullptr);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == session_over);
    assert(!fs::exists(folder / "report"));
    sqlite3 *saves;
    sqlite3_stmt *settings;
    assert(!sqlite3_open((folder / "saves.sqlite").c_str(), &saves));
    assert(!sqlite3_prepare_v2(saves, "SELECT count(*) FROM settings", -1,
                               &settings, nullptr));
    assert(sqlite3_step(settings) == SQLITE_ROW);
    assert(sqlite3_column_int(settings, 0) == 1);
    assert(!sqlite3_finalize(settings) && !sqlite3_close(saves));
    std::printf("The session ended by %s\n", kind);
}

void check_stop(const char *self, const char *root, const fs::path &folder,
                const char *kind, const char *cause, const char *function)
{
    fs::create_directory(folder);
    const auto report = folder / "report", errors = folder / "errors";
    const pid_t child = fork();
    if (!child) {
        const int file = open(errors.c_str(), O_CREAT | O_WRONLY, 0600);
        dup2(file, STDERR_FILENO);
        execl(self, self, root, kind, folder.c_str(), nullptr);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == ngb::stop_status);
    const auto text = contents(report), printed = contents(errors);
    std::printf("%s", text.c_str());
    // The C library prints the cause of the first before the report begins.
    assert(text.find(cause) != std::string::npos);
    assert(text.find("turn 30") != std::string::npos);
    assert(text.find(function) != std::string::npos);
    // Repeated omissions share one diagnostic with the first draw's state.
    const char *lack = "Picture omitted a draw without indices, ";
    const auto first = printed.find(lack);
    assert(first != std::string::npos);
    assert(printed.find(lack, first + 1) == std::string::npos);
    const auto line = printed.substr(first, printed.find('\n', first) - first);
    assert(line.find(" occurrences (turn ") != std::string::npos);
    assert(line.find(" task ") != std::string::npos);
    assert(line.find(" target ") != std::string::npos);
    assert(line.find(" primitive " + std::to_string(D3DPT_TRIANGLELIST)) !=
           std::string::npos);
    assert(line.find(" shader ") != std::string::npos);
    assert(line.find(" value ") != std::string::npos);
    assert(printed.size() >= text.size() &&
           printed.compare(printed.size() - text.size(), text.size(), text) ==
               0);
}
} // namespace

int main(int argc, char **argv)
{
    options.flash_step = argc == 4 && !std::strcmp(argv[3], "--flash-step");
    saved_step = argc == 4 && !std::strcmp(argv[3], "--saved-flash-step");
    options.widescreen = argc == 4 && !std::strcmp(argv[3], "--wide");
    const bool plays = options.flash_step || options.widescreen || saved_step;
    if (argc == 4 && !plays) {
        ngb::report_stops();
        const fs::path folder(argv[3]);
        shown_report = folder / "report";
        const ngb::app::StopNotice notice(keep_report);
        if (!std::strcmp(argv[2], "--quitting")) {
            session_watch.turn = quit_in_play;
            play(ngb::app::open_disc(argv[1]), folder / "saves.sqlite");
            return quit_refused;
        }
        const bool dashboard = !std::strcmp(argv[2], "--dashboard");
        if (dashboard || !std::strcmp(argv[2], "--game")) {
            leave = dashboard ? leave_for_dashboard : leave_for_game;
            session_watch.turn = leave_in_play;
            const int result =
                play(ngb::app::open_disc(argv[1]), folder / "saves.sqlite");
            assert(!result && turns == 30 && unsaved.empty());
            return session_over;
        }
        const bool fault = !std::strcmp(argv[2], "--fault");
        session_watch.turn = fault ? fault_in_play : stop_in_play;
        session_watch.vertices = lack_in_play;
        return play(ngb::app::open_disc(argv[1]), folder / "saves.sqlite");
    }
    if (argc != 3 && !plays) {
        return 2;
    }
    std::string name =
        fs::canonical(fs::temp_directory_path()) / "ngb-session-XXXXXX";
    if (!mkdtemp(name.data())) {
        return 1;
    }
    const fs::path folder(name);
    if (!std::strcmp(argv[2], "--quit")) {
        check_quit(argv[0], argv[1], folder / "quit");
    } else if (!std::strcmp(argv[2], "--leave")) {
        check_leave(argv[0], argv[1], folder / "dashboard", "--dashboard");
        check_leave(argv[0], argv[1], folder / "game", "--game");
    } else if (!std::strcmp(argv[2], "--stop")) {
        check_dialog(folder);
        check_stop(argv[0], argv[1], folder / "stop", "--stopping",
                   "a stop for the notice", "stop_in_play");
        check_stop(argv[0], argv[1], folder / "fault", "--fault",
                   "Segmentation fault", "fault_in_play");
    } else if (!std::strcmp(argv[2], "--unsaved")) {
        ngb::report_stops();
        session_watch.turn = lose_settings;
        assert(!play(ngb::app::open_disc(argv[1]), folder / "saves.sqlite"));
        std::printf("The app would say: %s\n", unsaved.c_str());
        assert(unsaved == "Another session has stored newer settings.");
    } else if (!std::strcmp(argv[2], "--profile-busy") ||
               !std::strcmp(argv[2], "--profile-newer")) {
        check_refused_profile(ngb::app::open_disc(argv[1]),
                              folder / "saves.sqlite",
                              !std::strcmp(argv[2], "--profile-busy"));
    } else {
        ngb::report_stops();
        last_turn = std::atoi(argv[2]);
        assert(last_turn >= 0);
        // Fewer turns are a quit while the game still starts.
        const bool started = last_turn >= 180;
        if (started) {
            check_incomplete(argv[1], folder / "disc");
        } else {
            // This window has no speaker, so the session leaves this in place.
            ngb::listen([](const ngb::BlankSound &) {});
        }
        session_watch.turn = end_after_turns;
        const auto saves = folder / "saves.sqlite";
        if (saved_step) {
            ngb::Profile previous(saves.c_str());
            ngb::Profile::save_flash_step(true);
        }
        const int result = play(ngb::app::open_disc(argv[1]), saves);
        assert(!result && turns == (std::max)(last_turn, 2));
        assert(unsaved.empty());
        assert(started || ngb::listen({}));
        assert(!started || install_record_get(INSTALL_STARTUP_ARCHIVE));
        assert(last_turn < 300 || saw_movie);
        // The game has read the console's setting and asked for this shape.
        const bool wide = present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN;
        assert(!started || wide == options.widescreen);
        assert(fs::exists(saves));
        // A menu change survives a cold mount. A launch argument alone does
        // not.
        ngb::Profile reopened(saves.c_str());
        assert(reopened.flash_step_enabled() == (started && !plays));
        std::printf("A session of %d turns ended\n", last_turn);
    }
    fs::remove_all(folder);
}
