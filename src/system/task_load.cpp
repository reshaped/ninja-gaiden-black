#include "game/mode.h"
#include "game/play.h"
#include "input/rumble.h"
#include "map/map.h"
#include "system/task.h"

void tasks_start(TaskListEntry *list)
{
    for (int i = 0; list[i].function; i++) {
        task_start(list[i].task, list[i].function);
    }
}

void tasks_hold_for_load(void)
{
    world_paused = 1;
    tasks_hold(play_tasks);
    play_hold = PLAY_TASKS_HELD;
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
}

void tasks_release_after_load(void)
{
    world_paused = 0;
    tasks_release(play_tasks);
    tasks[RUMBLE_TASK].flags &= ~TASK_HELD;
    play_hold = PLAY_TASKS_RUNNING;
    if (menus_out) {
        world_paused = 1;
        tasks_hold(hold_tasks);
    }
}
