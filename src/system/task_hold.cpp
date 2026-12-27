#include "system/task.h"

void tasks_end(TaskListEntry *list)
{
    for (int i = 0; list[i].function; i++) {
        task_end(list[i].task);
    }
}

void tasks_hold(TaskListEntry *list)
{
    for (int i = 0; list[i].function; i++) {
        Task *task = &tasks[list[i].task];
        if (task->flags & TASK_ALIVE) {
            task->flags |= TASK_HELD;
        }
    }
}

void tasks_release(TaskListEntry *list)
{
    for (int i = 0; list[i].function; i++) {
        Task *task = &tasks[list[i].task];
        task->flags &= ~TASK_HELD;
    }
}
