#include "stop.h"
#include "fiber.h"
#include "file/block.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/file.h"
#include "map/map.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <dlfcn.h>
#include <exception>
#include <iterator>
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <pthread.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include <utility>

extern void task_entry(void *task);
extern int tasks_step_count;
extern unsigned short *scene_command_at;

namespace
{
std::terminate_handler print_exception;
// The game thread publishes only complete operations. A fault can interrupt
// the copy or arrive on a worker before it can hold the game.
std::atomic<char> operations[2][96];
std::atomic<unsigned> latest;
static_assert(std::atomic<char>::is_always_lock_free &&
              std::atomic<unsigned>::is_always_lock_free);

char *copy_operation(char *out)
{
    for (const auto &byte : operations[latest.load()]) {
        const char c = byte.load(std::memory_order_relaxed);
        if (!c) {
            break;
        }
        *out++ = c;
    }
    *out = 0;
    return out;
}

bool held; // the game's thread, by another that stopped
void (*report_over)();

void print_function(const Dl_info &function)
{
    char *name =
        abi::__cxa_demangle(function.dli_sname, nullptr, nullptr, nullptr);
    std::fputs(name ? name : function.dli_sname, stderr);
    std::free(name);
}

void print_task()
{
    const int slot = task_current;
    Dl_info function{};
    if (held) {
        std::fputs("Another thread stopped, and held the game\n", stderr);
    }
    if (!main_fiber) {
        std::fputs("The game had no tasks yet", stderr);
    } else if (slot < 0 || slot >= TASKS || !ngb::running(tasks[slot].fiber)) {
        std::fputs("The game was between tasks", stderr);
    } else {
        std::fprintf(stderr, "The game was in task %d, ", slot);
        if (dladdr(reinterpret_cast<void *>(tasks[slot].function), &function) &&
            function.dli_sname) {
            print_function(function);
        } else {
            std::fputs("unknown function", stderr);
        }
    }
    std::fprintf(stderr, ", turn %d, step %d\n", system_state.frame_count,
                 tasks_step_count);
}

// A map is in place once its sections are, or while the first one loads. The
// game's reset leaves 0 for the current map, which is also a real one.
bool map_in_place()
{
    return map_current != MAP_NONE &&
           (map_starting ||
            std::any_of(std::begin(map_sections), std::end(map_sections),
                        [](const unsigned int *section) { return section; }));
}

// A scene has its number before its script is found. Until then the place in
// the script is the last scene's.
bool script_in_place()
{
    const auto file = scene_script_file(scene_current);
    const auto start = reinterpret_cast<FileAddress>(scene_commands);
    const auto at = reinterpret_cast<FileAddress>(scene_command_at);
    return file != FILE_KEY_NONE &&
           std::any_of(std::begin(file_blocks), std::end(file_blocks),
                       [&](const FileBlock &block) {
                           return block.used && block.file == file &&
                                  block.start <= start && start <= at &&
                                  at < block.end;
                       });
}

void print_game()
{
    print_task();
    std::fprintf(stderr, "Mode %u", game_mode_running);
    if (game_mode != game_mode_running) {
        std::fprintf(stderr, " to %u", game_mode);
    }
    if (map_in_place()) {
        std::fprintf(stderr, ", map %u", map_current);
    } else {
        std::fputs(", no map", stderr);
    }
    if (player_stage_index < STAGES && stages[player_stage_index].used) {
        std::fprintf(stderr, ", stage %u", stages[player_stage_index].id);
    } else {
        std::fputs(", no stage", stderr);
    }
    // Before any reset the current scene is 0, which is also a real one.
    if (scene_current == SCENE_NONE ||
        (scene_state == SCENE_IDLE && !scene_commands)) {
        std::fputs(", no scene\n", stderr);
    } else if (!script_in_place()) {
        std::fprintf(stderr, ", scene %u, script not in place\n",
                     scene_current);
    } else {
        // The command loop publishes its place only when it leaves.
        std::fprintf(stderr, ", scene %u, published script offset 0x%zx\n",
                     scene_current,
                     size_t(scene_command_at - scene_commands) * 2);
    }
    char operation[std::size(operations[0]) + 1];
    if (copy_operation(operation) != operation) {
        std::fprintf(stderr, "Last device operation: %s\n", operation);
    }
}

[[noreturn]] void on_terminate();

// Name the functions of this program, nearest first, up to the start of a task.
// Those of the system and the C++ library only lead from one of ours to the
// next. The cold part of a function can be shared, and carry the name of one
// that was never called.
void print_stack(void *const *frames, int count)
{
    Dl_info own{};
    dladdr(reinterpret_cast<void *>(print_stack), &own);
    int shown = 0;
    for (int i = 0; i < count && shown < 12; ++i) {
        // A call that never returns can end its function, and the address
        // after it would name the next one.
        auto *at = static_cast<char *>(frames[i]) - 1;
        Dl_info function{};
        if (!dladdr(at, &function) || function.dli_fbase != own.dli_fbase ||
            !function.dli_sname) {
            continue;
        }
        if (function.dli_saddr == reinterpret_cast<void *>(task_entry)) {
            return;
        }
        if (!std::strncmp(function.dli_sname, "_ZNSt", 5) ||
            !std::strncmp(function.dli_sname, "_ZNKSt", 6) ||
            std::strstr(function.dli_sname, ".cold.") ||
            function.dli_saddr == reinterpret_cast<void *>(on_terminate)) {
            continue;
        }
        std::fputs("  ", stderr);
        print_function(function);
        std::fprintf(stderr, " + %td\n",
                     at + 1 - static_cast<char *>(function.dli_saddr));
        ++shown;
    }
}

// Follow the frame records from this one, each of which holds the last one's
// address and where to return. The system's own backtrace finds nothing on a
// task's stack while this handler runs on another.
int follow_frames(uintptr_t frame, void **frames, int count)
{
    int found = 0;
    while (frame && frame % 8 == 0 && found < count) {
        const auto *record = reinterpret_cast<const uintptr_t *>(frame);
        if (!record[1]) {
            break;
        }
        frames[found++] = reinterpret_cast<void *>(record[1]);
        // The stack grows down. Anything else is not a caller.
        frame = record[0] > frame ? record[0] : 0;
    }
    return found;
}

// Stop the game's thread where it is. At most, a system call that it is in
// still ends. The report prints and allocates, so take those locks first.
// Otherwise that thread could keep one that the report needs.
void hold(mach_port_t game)
{
    vm_address_t *heaps = nullptr;
    unsigned int count = 0;
    flockfile(stderr);
    malloc_get_all_zones(mach_task_self(), nullptr, &heaps, &count);
    const auto each_heap = [&](auto action) {
        for (unsigned int i = 0; i < count; ++i) {
            auto *heap = reinterpret_cast<malloc_zone_t *>(heaps[i]);
            if (heap->introspect && heap->introspect->*action) {
                (heap->introspect->*action)(heap);
            }
        }
    };
    each_heap(&malloc_introspection_t::force_lock);
    thread_suspend(game);
    each_heap(&malloc_introspection_t::force_unlock);
}

// Arm before attempting any I/O, allocator locks or thread suspension. Even
// the first write can block if nobody drains the capture pipe.
void bound_report()
{
    struct sigaction action{};
    action.sa_handler = [](int) { _exit(ngb::stop_status); };
    action.sa_flags = SA_ONSTACK;
    sigaction(SIGALRM, &action, nullptr);
    sigset_t unblocked;
    sigemptyset(&unblocked);
    sigaddset(&unblocked, SIGALRM);
    sigprocmask(SIG_UNBLOCK, &unblocked, nullptr);
    alarm(5);
    action.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &action, nullptr);
}

// Leave a short record before using stdio or looking up any symbols. A fault
// can interrupt those facilities, making the rest of the report impossible.
void write_fault(int signal, const void *address)
{
    char record[64 + std::size(operations[0])] = "Fatal signal ";
    char *out = record + sizeof("Fatal signal ") - 1;
    if (signal >= 10) {
        *out++ = '0' + signal / 10;
    }
    *out++ = '0' + signal % 10;
    *out++ = ' ';
    *out++ = '0';
    *out++ = 'x';
    const auto value = reinterpret_cast<uintptr_t>(address);
    for (int shift = sizeof(value) * 8 - 4; shift >= 0; shift -= 4) {
        *out++ = "0123456789abcdef"[(value >> shift) & 15];
    }
    *out++ = ' ';
    out = copy_operation(out);
    *out++ = '\n';
    write(STDERR_FILENO, record, out - record);
}

// Only the first thread to stop reports, and nothing in the game runs after it.
// Any other that stops waits here for the process to end.
void take_report(int signal = SIGABRT, const void *address = nullptr)
{
    static std::atomic<pthread_t> reporter;
    pthread_t first = nullptr;
    if (!reporter.compare_exchange_strong(first, pthread_self())) {
        while (first != pthread_self()) {
            pause();
        }
        return;
    }
    bound_report();
    if (signal != SIGABRT) {
        write_fault(signal, address);
    }
    const auto game = ngb::game_thread();
    if (game && game != pthread_self()) {
        // This is 0 for a thread that has ended.
        if (const auto port = pthread_mach_thread_np(game)) {
            hold(port);
            held = true;
        }
    }
}

[[noreturn]] void on_terminate()
{
    take_report();
    print_exception();
    std::abort();
}

// No frame record names the function at a fault, nor its caller if that
// function makes no record of its own. The link register then does.
int fault_frames(const _STRUCT_ARM_THREAD_STATE64 &state, void **frames)
{
    const auto at = __darwin_arm_thread_state64_get_pc(state);
    const auto link = __darwin_arm_thread_state64_get_lr(state);
    // print_stack expects the address after a call.
    frames[0] = reinterpret_cast<void *>(at + 4);
    frames[1] = reinterpret_cast<void *>(link);
    Dl_info function{}, caller{};
    dladdr(reinterpret_cast<void *>(at), &function);
    dladdr(reinterpret_cast<void *>(link), &caller);
    return function.dli_saddr == caller.dli_saddr ? 1 : 2;
}

// Every other stop ends in abort, which raises its signal on its own thread.
// The cause is on stderr by then, except for a fault's.
void on_stop_signal(int signal, siginfo_t *fault, void *context)
{
    take_report(signal, fault->si_addr);
    static bool printing;
    if (std::exchange(printing, true)) {
        // The report itself stopped, and has nothing more to say.
        _exit(ngb::stop_status);
    }
    void *frames[64];
    int count = 0;
    const auto &state = static_cast<ucontext_t *>(context)->uc_mcontext->__ss;
    if (signal != SIGABRT) {
        std::fprintf(stderr, "%s, at address %p\n", strsignal(signal),
                     fault->si_addr);
        count = fault_frames(state, frames);
    }
    print_game();
    count += follow_frames(__darwin_arm_thread_state64_get_fp(state),
                           frames + count, int(std::size(frames)) - count);
    print_stack(frames, count);
    if (report_over) {
        report_over();
    }
    _exit(ngb::stop_status);
}
} // namespace

namespace ngb
{
void report_stops()
{
    print_exception = std::set_terminate(on_terminate);
    struct sigaction action{};
    action.sa_sigaction = on_stop_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (const int signal : {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP}) {
        sigaction(signal, &action, nullptr);
    }
}

void after_report(void (*then)())
{
    report_over = then;
}

void note_operation(const std::string &what)
{
    const unsigned next = latest.load() ^ 1;
    auto &text = operations[next];
    const auto size = (std::min)(what.size(), std::size(text) - 1);
    for (size_t i = 0; i < size; ++i) {
        text[i].store(what[i], std::memory_order_relaxed);
    }
    text[size].store(0, std::memory_order_relaxed);
    latest.store(next);
}
} // namespace ngb
