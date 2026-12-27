// a screen that runs in the calling task until it is done. it rises in,
// answers the pad at rest, and is done once it has fallen out
#ifndef MENU_TASK_WORK_H
#define MENU_TASK_WORK_H

#include "menu/tween.h"

#define TASK_WORK_STEPS 20 // of a screen's rise, and of its fall

// put progress at rest at 0, to rise and fall over TASK_WORK_STEPS
inline void task_progress_reset(Progress *progress)
{
    progress->rise = TASK_WORK_STEPS;
    progress->fall = TASK_WORK_STEPS;
    progress->state.mode = PROGRESS_REST;
    progress->state.elapsed = 0;
    progress->state.value = 0.0F;
}

struct TaskWork {
    TaskWork()
    {
        task_progress_reset(&progress);
    }

    // whether the pad asks for confirm, or for cancel. when it asks for both,
    // only confirm runs
    virtual bool confirm_pressed() = 0;
    virtual bool cancel_pressed() = 0;
    virtual void confirm() = 0;
    virtual void cancel() = 0;
    // start progress's rise here. a screen that doesn't is at rest, and answers
    // the pad from its first step
    virtual void open() = 0;
    // draw the screen, then take a step of it. at rest it runs update and
    // answers a press, and otherwise it steps progress. it returns true at the
    // step that ends a fall
    virtual bool done();
    virtual void close() = 0;
    virtual void update() = 0; // only at rest, before the presses
    virtual void draw() = 0;
    virtual void after_draw(); // it does nothing, and no screen overrides it
    // return tween.h's progress_value_update for progress
    virtual float progress_value_update();

    Progress progress;
};

// run on a task. open the work, yield between steps until done, then close it
void task_work_run(TaskWork *work);

#endif
