// What a stop shows when nobody reads stderr. Each case is a process of its
// own, which leaves in a file what the dialog would have said.
#include "app/stop_notice.h"
#include "stop.h"
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>

namespace fs = std::filesystem;

namespace
{
void (*report_over)();
const char *shown;

void keep_report(const char *report)
{
    std::ofstream(shown) << report;
}

// The first line is one of the game's own, long before the stop.
constexpr const char *said = "a line from play\nthe cause of the stop\n";

int child(const char *kind)
{
    alarm(20);
    const ngb::app::StopNotice notice(keep_report);
    std::fputs("a line from play\n", stderr);
    if (!std::strcmp(kind, "lost")) {
        // The notice made this copy of stderr before anything else.
        close(STDERR_FILENO + 1);
    }
    if (!std::strcmp(kind, "end")) {
        return 0;
    }
    std::fputs("the cause of the stop\n", stderr);
    report_over();
    _exit(ngb::stop_status);
}

std::string contents(const fs::path &file)
{
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

void check_dialog(const char *self, const fs::path &log)
{
    const int prior = dup(STDERR_FILENO);
    const int file = open(log.c_str(), O_CREAT | O_WRONLY, 0600);
    assert(prior >= 0 && file >= 0);
    assert(dup2(file, STDERR_FILENO) == STDERR_FILENO);
    close(file);
    pid_t dialog;
    {
        const ngb::app::StopNotice notice(keep_report);
        dialog = ngb::app::show_dialog("test", "wait", self);
        assert(dialog > 0);
        assert(ngb::app::show_dialog("Unsaved", "No space", "/dev/null") == -1);
    }
    // If joining the reader waited for the child, it has already died by
    // its own alarm. The session must finish first.
    int status;
    assert(waitpid(dialog, &status, WNOHANG) == 0);
    assert(!kill(dialog, SIGTERM));
    assert(waitpid(dialog, &status, 0) == dialog);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
    assert(dup2(prior, STDERR_FILENO) == STDERR_FILENO);
    close(prior);
    assert(contents(log).starts_with("Unsaved\nNo space\nCannot show dialog."));
}

// Run a child with this stderr. A negative one is none at all.
void check(const char *self, const fs::path &report, const char *name,
           int errors, const char *kind = "stop")
{
    fs::remove(report);
    const pid_t child = fork();
    if (!child) {
        if (errors < 0) {
            close(STDERR_FILENO);
        } else {
            dup2(errors, STDERR_FILENO);
        }
        for (int file = STDERR_FILENO + 1; file < 64; ++file) {
            close(file);
        }
        execl(self, self, kind, report.c_str(), nullptr);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    const bool stops = std::strcmp(kind, "end");
    std::printf("%s, %s: status %d\n", name, kind, status);
    std::fflush(stdout);
    assert(WIFEXITED(status) &&
           WEXITSTATUS(status) == (stops ? ngb::stop_status : 0));
    assert(contents(report) == (stops ? said : ""));
}
} // namespace

namespace ngb
{
// The session's own calls this at the end of its report.
void after_report(void (*then)())
{
    report_over = then;
}
} // namespace ngb

int main(int argc, char **argv)
{
    if (argc == 5 && !std::strcmp(argv[1], "-e")) {
        alarm(5);
        pause();
        return 1;
    }
    if (argc == 3) {
        shown = argv[2];
        return child(argv[1]);
    }
    std::string name = fs::temp_directory_path() / "ngb-notice-XXXXXX";
    assert(mkdtemp(name.data()));
    const fs::path folder(name), report = folder / "report";
    check_dialog(argv[0], folder / "dialog-log");
    const auto both = [&](const char *what, int errors) {
        check(argv[0], report, what, errors);
        check(argv[0], report, what, errors, "end");
    };

    const auto log = folder / "log";
    const int file = open(log.c_str(), O_CREAT | O_WRONLY, 0600);
    check(argv[0], report, "a file", file);
    assert(contents(log) == said);
    // Nothing can put stderr back, and the pipe still has to end.
    check(argv[0], report, "a lost terminal", file, "lost");
    close(file);

    both("no stderr", -1);

    int ends[2];
    assert(!pipe(ends));
    close(ends[0]);
    both("a pipe that nobody reads any more", ends[1]);
    close(ends[1]);

    int master, terminal;
    assert(!openpty(&master, &terminal, nullptr, nullptr, nullptr));
    close(master);
    both("a closed terminal", terminal);
    close(terminal);

    // Its reader waits for something else.
    assert(!pipe(ends));
    fcntl(ends[1], F_SETFL, O_NONBLOCK);
    while (write(ends[1], "x", 1) == 1) {
    }
    assert(errno == EAGAIN);
    fcntl(ends[1], F_SETFL, 0);
    both("a full pipe", ends[1]);

    fs::remove_all(folder);
}
