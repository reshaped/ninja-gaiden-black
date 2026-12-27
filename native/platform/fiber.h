#pragma once
#include <memory>
#include <pthread.h>

namespace ngb
{
int live_stacks();
int visits(void *fiber);
// Whether this fiber is the one that runs now.
bool running(void *fiber);
bool on_stack(void *fiber, const volatile void *address);
// The last thread to start the tasks, or null before the first. It can have
// ended since.
pthread_t game_thread();

// The game's main function never returns. Run it on a stack of its own, on this
// thread, and take back control wherever the game calls yield_game. That can be
// inside a task, so the program around the game must not touch the tasks while
// tasks_run is on the way.
void run_game(void (*main)());
// Give control back to run_game's caller until it runs the game again. This
// does nothing outside run_game.
void yield_game();
// Unwind the main function, and first the task that gave back control, if it
// was in one. The other tasks stay as they are.
void end_game();

// What the console runs in a thread of its own, on this thread. Its stack is
// apart from the tasks and the main function, so it can go on while a task has
// given back control.
class SideThread
{
  public:
    explicit SideThread(void (*start)());
    // Unwind start where it paused.
    ~SideThread();
    // Run start, or go on with it, until it pauses. It must not return.
    void resume();
    // Give control back to resume's caller. Only start and its callees do this.
    void pause();

  private:
    struct Stack;
    std::unique_ptr<Stack> stack_;
};
} // namespace ngb
