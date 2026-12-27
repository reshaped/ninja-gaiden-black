// a TaskWork's run and steps, and panel_init (ui/draw_list.h)

#include "menu/task_work.h"
#include "menu/tween.h"
#include "render/quad.h"
#include "system/task.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"

void task_work_run(TaskWork *work)
{
    work->open();
    work->draw();
    task_leave(1);
    while (!work->done()) {
        task_leave(1);
    }
    work->close();
}

bool TaskWork::done()
{
    bool ended = false;
    draw();
    after_draw();
    int mode_before = progress.state.mode;
    if (mode_before == PROGRESS_REST) {
        update();
        if (confirm_pressed()) {
            confirm();
        } else if (cancel_pressed()) {
            cancel();
        }
    } else {
        progress_step(&progress);
        if (mode_before == PROGRESS_FALL &&
            progress.state.mode == PROGRESS_REST) {
            ended = true;
        }
    }
    return ended;
}

void TaskWork::after_draw()
{
}

float TaskWork::progress_value_update()
{
    return ::progress_value_update(&progress);
}

// @hack link: as a template, panel_init expands inline at some call sites and
// stays a call at others. an ordinary function changes that split
template <class P>
void panel_init(P *panel, int x, int y, int width, int height)
{
    panel->colors[0] = panel->colors[1] = panel->colors[2] = panel->colors[3] =
        OPAQUE_BLACK;
    panel->x = x;
    panel->y = y;
    panel->width = width;
    panel->height = height;
    panel->order = DRAW_INIT_ORDER;
    panel->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel->blend = QUAD_BLEND_ALPHA;
    panel->blended = 0;
    panel->outline = 0;
}

template void panel_init<Panel>(Panel *panel, int x, int y, int width,
                                int height);
