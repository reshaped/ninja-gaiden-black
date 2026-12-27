#include "game/frame.h"
#include "input/gamepad.h"
#include "system/main.h"
#include "system/task.h"

void *main_fiber;

int tasks_steps_made;

int tasks_step_count;

int tasks_steps;

int task_stamp_side;

__int64 task_stamps_end[2];

// fiber entry points must never return
void __stdcall task_entry(void *task)
{
    ((Task *)task)->function();
    task_end_current_inline();
}

void task_start(int task, TaskFunction function)
{
    Task *entry = &tasks[task];
    if (entry->fiber) {
        DeleteFiber(entry->fiber);
    }
    entry->flags = TASK_ALIVE | TASK_NEW;
    entry->wait = 0;
    entry->function = function;
    // @bug memory: if CreateFiber fails, tasks_run switches to a null fiber on
    // the next turn
    entry->fiber = CreateFiber(TASK_STACK_SIZE, task_entry, entry);
}

void task_end(int task)
{
    if (task == task_current) {
        task_end_current_inline();
        return;
    }
    Task *entry = &tasks[task];
    entry->flags = 0;
    if (entry->fiber) {
        DeleteFiber(entry->fiber);
        entry->fiber = 0;
    }
}

void tasks_init(void)
{
    task_current = TASK_NONE;
    task_stamp_side = 0;
    for (int i = 0; i < TASKS; i++) {
        Task *task = &tasks[i];
        task->flags = 0;
        task->wait = 0;
        task->fiber = 0;
        task->function = 0;
    }
    main_fiber = ConvertThreadToFiber(0);
    tasks_steps = 0;
    tasks_steps_made = 0;
    frame_steps = 1;
}

void tasks_run(void)
{
    tasks_steps = frame_steps;
    for (tasks_steps_made = 0; tasks_steps > tasks_steps_made;
         tasks_steps_made++) {
        // frame_loop reads the pads for the first step
        if (tasks_steps_made != 0) {
            gamepads_poll();
            pads_update();
            gamepads_send_rumble();
        }
        for (task_current = 0; task_current < TASKS; task_current++) {
            Task *task = &tasks[task_current];
            task->stamps[task_stamp_side] = cycles_now();
            if ((task->flags & TASK_ALIVE) && !(task->flags & TASK_HELD)) {
                task->wait = task->wait > 0 ? task->wait - 1 : 0;
                if (task->wait == 0) {
                    SwitchToFiber(task->fiber);
                    if (!(task->flags & TASK_ALIVE)) {
                        task->flags = 0;
                        if (task->fiber) {
                            DeleteFiber(task->fiber);
                            task->fiber = 0;
                        }
                    }
                }
            }
        }
        task_stamps_end[task_stamp_side] = cycles_now();
        task_stamp_side ^= 1;
        tasks_step_count++;
    }
    task_current = TASK_NONE;
}

unsigned short task_state(int task)
{
    Task *entry = &tasks[task];
    unsigned short state;
    if (entry->flags & TASK_ALIVE) {
        state = TASK_ALIVE;
        if (entry->flags & TASK_HELD) {
            state = TASK_ALIVE | TASK_STATE_HELD;
        }
    } else {
        state = 0;
    }
    return state;
}
