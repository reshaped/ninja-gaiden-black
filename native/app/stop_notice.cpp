#include "stop_notice.h"
#include "stop.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <stdexcept>
#include <unistd.h>

extern char **environ;

namespace
{
// The end of what has gone to stderr. A report has some twenty lines.
constexpr size_t kept_bytes = 3000;
char kept[kept_bytes + 1];
size_t kept_size;
int terminal = -1;
std::atomic<bool> read_all, ending;
void (*show_report)(const char *);

void keep(const char *bytes, size_t count)
{
    if (count > kept_bytes) {
        bytes += count - kept_bytes;
        count = kept_bytes;
    }
    if (kept_size + count > kept_bytes) {
        const size_t dropped = kept_size + count - kept_bytes;
        std::memmove(kept, kept + dropped, kept_size - dropped);
        kept_size -= dropped;
    }
    std::memcpy(kept + kept_size, bytes, count);
    kept_size += count;
}

// Whoever reads the old stderr may have stopped for a while. Wait as the game's
// own write would, but not once the process ends.
bool terminal_ready()
{
    pollfd out{terminal, POLLOUT, 0};
    while (!poll(&out, 1, 100)) {
        if (ending) {
            return false;
        }
    }
    return true;
}

void pass_on(const char *bytes, size_t count)
{
    while (count && terminal_ready()) {
        // A pipe that is ready takes this many without a wait.
        const auto written =
            write(terminal, bytes, std::min(count, size_t(PIPE_BUF)));
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return; // nobody reads it any more
        }
        bytes += written;
        count -= size_t(written);
    }
}

void read_errors(int from)
{
    char bytes[1024];
    for (;;) {
        const auto count = read(from, bytes, sizeof bytes);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        pass_on(bytes, size_t(count));
        keep(bytes, size_t(count));
    }
    close(from);
    read_all = true;
}

// stderr had the only way into the pipe, so the reader then finds its end.
void close_pipe()
{
    std::fflush(stderr);
    ending = true;
    while (dup2(terminal, STDERR_FILENO) < 0) {
        if (errno != EINTR) {
            close(STDERR_FILENO);
            break;
        }
    }
}

void on_stop()
{
    close_pipe();
    for (int i = 0; i < 200 && !read_all; ++i) {
        const timespec moment{0, 10'000'000};
        nanosleep(&moment, nullptr);
    }
    // Until the reader has ended, kept is its own.
    if (read_all) {
        kept[kept_size] = 0;
    }
    show_report(read_all ? kept : "Its report could not be read.");
}
} // namespace

namespace ngb::app
{
StopNotice::StopNotice(void (*show)(const char *report))
{
    kept_size = 0;
    read_all = false;
    ending = false;
    // The game goes on when whoever read its messages has gone.
    std::signal(SIGPIPE, SIG_IGN);
    // Without a stderr the next file to be opened would take its number, and
    // the messages would go into that file.
    if (fcntl(STDERR_FILENO, F_GETFD) < 0) {
        const int nowhere = open("/dev/null", O_WRONLY);
        if (nowhere >= 0 && nowhere != STDERR_FILENO) {
            dup2(nowhere, STDERR_FILENO);
            close(nowhere);
        }
    }
    int ends[2] = {-1, -1};
    terminal = dup(STDERR_FILENO);
    if (terminal < 0 || pipe(ends) || dup2(ends[1], STDERR_FILENO) < 0) {
        for (int fd : {terminal, ends[0], ends[1]}) {
            if (fd >= 0) {
                close(fd);
            }
        }
        throw std::runtime_error("cannot follow stderr");
    }
    close(ends[1]);
    show_report = show;
    try {
        reader_ = std::thread(read_errors, ends[0]);
    } catch (...) {
        close_pipe();
        close(terminal);
        close(ends[0]);
        throw;
    }
    after_report(on_stop);
}

StopNotice::~StopNotice()
{
    after_report(nullptr);
    close_pipe();
    reader_.join();
    close(terminal);
    terminal = -1;
}

const char *const stop_dialog =
    "on run argv\n"
    "display alert (item 1 of argv) message (item 2 of argv) as critical\n"
    "end run";

pid_t show_dialog(const char *title, const char *text, const char *interpreter)
{
    // A dialog may outlive the session. Inheriting even stderr would keep
    // the capture pipe open and the session waiting for the user to dismiss it.
    const char *arguments[] = {"osascript", "-e", stop_dialog,
                               title,       text, nullptr};
    pid_t child = -1;
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_t actions;
    const int setup = posix_spawnattr_init(&attributes);
    const int files = posix_spawn_file_actions_init(&actions);
    int error = setup ? setup : files;
    if (!error) {
        error =
            posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
    }
    for (int fd = 0; !error && fd <= STDERR_FILENO; ++fd) {
        error = posix_spawn_file_actions_addopen(
            &actions, fd, "/dev/null", fd == STDIN_FILENO ? O_RDONLY : O_WRONLY,
            0);
    }
    if (!error) {
        error = posix_spawn(&child, interpreter, &actions, &attributes,
                            const_cast<char **>(arguments), environ);
    }
    if (!files) {
        posix_spawn_file_actions_destroy(&actions);
    }
    if (!setup) {
        posix_spawnattr_destroy(&attributes);
    }
    if (error) {
        std::fprintf(stderr, "%s\n%s\nCannot show dialog. %s\n", title, text,
                     std::strerror(error));
        return -1;
    }
    return child;
}

void show_stop_dialog(const char *report)
{
    show_dialog("NGB stopped because of an error. Anything since the last save "
                "is lost.",
                report);
}

void show_unsaved_dialog(const char *reason)
{
    const auto text =
        std::string(
            "Some options, unlocks or mission records of this session "
            "are lost. Your saved games are kept apart from them.\n\n") +
        reason;
    show_dialog("NGB could not save all of your settings.", text.c_str());
}

void show_left_dialog()
{
    show_dialog("The game has ended here.",
                "On the Xbox, the Dashboard or another game would start now. "
                "Neither is on the Mac. Open NGB again to go on from your "
                "last save.");
}
} // namespace ngb::app
