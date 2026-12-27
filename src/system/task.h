// each task runs on its own fiber and yields explicitly. the scheduler visits
// tasks in index order once per step
#ifndef SYSTEM_TASK_H
#define SYSTEM_TASK_H

#ifdef __cplusplus
#include <xtl.h>
#endif

#define TASKS 18
#define TASK_NONE (-1) // task_current outside tasks_run
#define TASK_MENUS 3
#define TASK_STACK_SIZE 0x4000 // bytes

// Task.flags is 0 for a dead task
#define TASK_ALIVE 0x01
#define TASK_NEW 0x10 // cleared on first yield. never tested
#define TASK_HELD 0x20 // suspend both execution and the wait countdown

// task_state uses a different bit for held tasks
#define TASK_STATE_HELD 0x8000

// returning ends the task
typedef void (*TaskFunction)(void);

struct Task {
    int flags; // TASK_ bits
    int wait; // turns until execution. both 0 and 1 mean next turn
    void *fiber; // or null
    TaskFunction function;
    // CPU cycle counter at the start of each of the last two turns
    __int64 stamps[2];
};

// a null function terminates the list
struct TaskListEntry {
    int task;
    TaskFunction function;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct Task tasks[TASKS];
// current task index, TASK_NONE outside the scheduler, TASKS between steps of
// the same frame
// @hack type: volatile in place of a plain int
extern volatile int task_current;
#ifdef __cplusplus
}
#endif
// tasks_run runs on the main thread's fiber
extern void *main_fiber;
extern int tasks_steps; // scheduled steps this frame
extern int tasks_steps_made; // completed steps this frame
extern int task_stamp_side; // current timestamp slot, 0 or 1
// CPU cycle counter at the end of each of the last two steps
extern __int64 task_stamps_end[2];

// replace task and clear any hold. a task cannot replace itself. tasks with
// indices above task_current can run later in the same step.
// failed fiber creation leaves a live task with a null fiber
void task_start(int task, TaskFunction function);
// free the task's fiber. ending the current task never returns
void task_end(int task);
// call once at startup. convert the main thread to a fiber, clear the task list
// and set frame_steps to 1
void tasks_init(void);
// run one frame on the main fiber. the caller polls the pads before the first
// step. the scheduler polls again before each remaining step
void tasks_run(void);
// return 0 for a dead task. live tasks report TASK_ALIVE plus TASK_STATE_HELD
// if suspended
unsigned short task_state(int task);
// yield during play. resuming adds one to saved_game.play_time regardless of
// the wait and copies world_paused to world_paused_before. a busy load queue
// can also pause the background install
void task_yield(int steps);

#ifdef __cplusplus
// yield to the scheduler. a wait of 0 or 1 resumes on the next turn
inline void task_leave(int steps)
{
    Task *task = &tasks[task_current];
    task->flags &= ~TASK_NEW;
    task->wait = steps;
    SwitchToFiber(main_fiber);
}
inline void task_end_current_inline(void)
{
    Task *task = &tasks[task_current];
    task->flags = 0;
    SwitchToFiber(main_fiber);
}
#endif

void tasks_start(struct TaskListEntry *list);
// exclude the current task or tasks_end will never reach the rest of the list
void tasks_end(struct TaskListEntry *list);
void tasks_hold(struct TaskListEntry *list); // skips dead tasks
void tasks_release(struct TaskListEntry *list);
// pause the world and hold play_tasks during a map load. also hold RUMBLE_TASK
// outside MODE_MISSION_PLAY. set play_hold to PLAY_TASKS_HELD
void tasks_hold_for_load(void);
// release the loading hold. an open menu keeps the world paused and the tasks
// in hold_tasks suspended
void tasks_release_after_load(void);

#endif
