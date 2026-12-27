#include "fiber.h"
#include <boost/context/fiber.hpp>
#include <boost/context/protected_fixedsize_stack.hpp>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <csignal>
#include <cstdint>
#include <exception>
#include <memory>
#include <utility>
#include "system/task.h"

namespace
{
namespace bc = boost::context;

thread_local bc::fiber scheduler;
thread_local int stacks;
std::atomic<pthread_t> game;

struct Fiber {
    int visits = 0;
    bool unwound = false; // by end_game, while it ran
    bc::stack_context bounds;
    bc::fiber next;
};

// The task that runs now.
thread_local Fiber *current;

// A call on a stack of its own, where it gave back control, and whoever let it
// run while it does.
struct Call {
    bc::fiber suspended;
    bc::fiber caller;

    // Begin start, or go on with it.
    void resume(void (*start)());
    // This does nothing unless the call is running.
    void pause();
};

// The game's main function. Its stack unwinds only through end_game. A run that
// stops early leaves it as it was, so this is never destroyed.
thread_local Call &game_loop = *new Call;
constexpr size_t call_stack_size = 1 << 20;

// observe allocation and release, including unwinding a suspended caller
struct Stack : bc::protected_fixedsize_stack {
    bc::stack_context &bounds;

    bc::stack_context allocate()
    {
        bounds = bc::protected_fixedsize_stack::allocate();
        ++stacks;
        return bounds;
    }

    void deallocate(bc::stack_context &stack) noexcept
    {
        bc::protected_fixedsize_stack::deallocate(stack);
        --stacks;
    }
};

struct Entry {
    LPFIBER_START_ROUTINE start;
    void *argument;
    std::exception_ptr unwind;
};

void run(void *task)
{
    auto &entry = *static_cast<Entry *>(task);
    try {
        entry.start(entry.argument);
    } catch (const bc::detail::forced_unwind &) {
        // DeleteFiber ends a suspended call this way. Boost has to see it too.
        entry.unwind = std::current_exception();
        return;
    }
    // task_entry must switch back even on exit
    std::terminate();
}
} // namespace

// Call run(task) from a frame without unwind information. The search for a
// handler ends there, so an exception that a task does not catch terminates at
// its throw, with the task's stack as it was. Boost's own entry below is
// noexcept. The search would take that for a handler and run every destructor
// on the way to it first.
extern "C" void ngb_call_task(void (*run)(void *), void *task);
asm(R"(
    .text
    .p2align 2
_ngb_call_task:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov x8, x0
    mov x0, x1
    blr x8
    ldp x29, x30, [sp], #16
    ret
)");

int ngb::live_stacks()
{
    return stacks;
}

int ngb::visits(void *fiber)
{
    return static_cast<Fiber *>(fiber)->visits;
}

bool ngb::running(void *fiber)
{
    // Its context is moved out while it runs.
    return fiber && !static_cast<Fiber *>(fiber)->next;
}

bool ngb::on_stack(void *fiber, const volatile void *address)
{
    const auto &stack = static_cast<Fiber *>(fiber)->bounds;
    const auto top = reinterpret_cast<std::uintptr_t>(stack.sp);
    const auto bottom = top - stack.size + bc::stack_traits::page_size();
    const auto p = reinterpret_cast<std::uintptr_t>(address);
    return bottom <= p && p < top;
}

pthread_t ngb::game_thread()
{
    return game;
}

void *ConvertThreadToFiber(void *)
{
    assert(!scheduler && stacks == 0);
    game = pthread_self();
    // A task that stops can have too little of its stack left to report it.
    alignas(16) static char spare[SIGSTKSZ];
    const stack_t report{spare, sizeof(spare), 0};
    const int result = sigaltstack(&report, nullptr);
    assert(result == 0);
    return &scheduler;
}

void *CreateFiber(unsigned long size, LPFIBER_START_ROUTINE start,
                  void *argument)
{
    assert(main_fiber == &scheduler);
    auto fiber = std::make_unique<Fiber>();
    // allow for the host ABI and Boost's control record above the guard page
    Stack stack{bc::protected_fixedsize_stack{
                    (std::max)(size, bc::stack_traits::default_size())},
                fiber->bounds};
    fiber->next = bc::fiber(std::allocator_arg, stack,
                            [start, argument](bc::fiber caller) -> bc::fiber {
                                scheduler = std::move(caller);
                                Entry entry{start, argument, {}};
                                ngb_call_task(run, &entry);
                                std::rethrow_exception(entry.unwind);
                            });
    return fiber.release();
}

void SwitchToFiber(void *target)
{
    assert(main_fiber == &scheduler && target);
    if (target == main_fiber) {
        assert(scheduler);
        scheduler = std::move(scheduler).resume();
        return;
    }
    auto *fiber = static_cast<Fiber *>(target);
    assert(!scheduler && fiber->next);
    ++fiber->visits;
    current = fiber;
    fiber->next = std::move(fiber->next).resume();
    current = nullptr;
}

void DeleteFiber(void *target)
{
    assert(main_fiber == &scheduler && target != main_fiber);
    auto *fiber = static_cast<Fiber *>(target);
    assert(fiber && (fiber->next || fiber->unwound));
    // Boost unwinds the abandoned call stack before unmapping it
    delete fiber;
}

void Call::resume(void (*start)())
{
    assert(!caller);
    if (!suspended) {
        suspended = bc::fiber(
            std::allocator_arg, bc::protected_fixedsize_stack(call_stack_size),
            [this, start](bc::fiber from) -> bc::fiber {
                caller = std::move(from);
                Entry entry{
                    [](void *start) { reinterpret_cast<void (*)()>(start)(); },
                    reinterpret_cast<void *>(start),
                    {}};
                ngb_call_task(run, &entry);
                std::rethrow_exception(entry.unwind);
            });
    }
    suspended = std::move(suspended).resume();
}

void Call::pause()
{
    if (caller) {
        caller = std::move(caller).resume();
    }
}

void ngb::run_game(void (*main)())
{
    game_loop.resume(main);
}

void ngb::yield_game()
{
    game_loop.pause();
}

void ngb::end_game()
{
    // This is the stack that gave back control. Under a task, the main function
    // waits in tasks_run for that task to come back.
    game_loop.suspended = {};
    if (current) {
        current->unwound = true;
        current = nullptr;
        scheduler = {};
        task_current = TASK_NONE;
    }
}

struct ngb::SideThread::Stack {
    void (*start)();
    Call call;
};

ngb::SideThread::SideThread(void (*start)()) : stack_(new Stack{start, {}})
{
}

ngb::SideThread::~SideThread() = default;

void ngb::SideThread::resume()
{
    stack_->call.resume(stack_->start);
}

void ngb::SideThread::pause()
{
    assert(stack_->call.caller);
    stack_->call.pause();
}
