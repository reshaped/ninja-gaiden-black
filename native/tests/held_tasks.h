#pragma once
#include "system/task.h"
#include <algorithm>
#include <initializer_list>

// Isolation. While one of these lives, only the slots it is given take turns.
// The others are held the way the game holds play for a load, so they go on
// from the same instruction afterwards.
class OnlyTasks
{
  public:
    explicit OnlyTasks(std::initializer_list<int> kept)
    {
        TaskListEntry *hold = held, *release = released;
        for (int slot = 0; slot < TASKS; ++slot) {
            const auto state = task_state(slot);
            const bool stays =
                std::find(kept.begin(), kept.end(), slot) != kept.end();
            if (state && stays == bool(state & TASK_STATE_HELD)) {
                *(stays ? release++ : hold++) = {slot, tasks[slot].function};
            }
        }
        tasks_hold(held);
        tasks_release(released);
    }
    ~OnlyTasks()
    {
        tasks_release(held);
        tasks_hold(released);
    }
    OnlyTasks(const OnlyTasks &) = delete;
    OnlyTasks &operator=(const OnlyTasks &) = delete;

  private:
    // An entry without a function ends each list.
    TaskListEntry held[TASKS + 1]{}, released[TASKS + 1]{};
};
