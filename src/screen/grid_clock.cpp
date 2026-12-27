#include "render/draw_queue.h"
#include "screen/buffer.h"
#include "screen/grid.h"
#include "screen/screen.h"
#include "screen/grid_clock/values.inc"

void screen_grid_tick(int steps_unqueued);

int screen_grid_ticks = SCREEN_GRID_TICKS_INITIAL;

int screen_grid_underwater;

int screen_grid_steps_unqueued = 0;

D3DTexture *screen_grid_capture_texture = 0;

D3DTexture *screen_grid_feedback_texture = 0;

float screen_grid_time = 0;

void screen_grid_start(void)
{
    if (!screen_grid_underwater) {
        screen_flags &= ~SCREEN_CAPTURED;
    }
    screen_grid_reset();
    screen_grid_ticks = 0;
    screen_grid_time = 0.0F;
    // @hack redundant: a second screen_grid_reset, which changes nothing
    screen_grid_reset();
    screen_grid_capture_texture = screen_buffers[0].texture;
    screen_grid_feedback_texture = screen_buffers[1].texture;
    if (!screen_grid_underwater) {
        screen_flags ^= SCREEN_CAPTURED;
    }
}

void screen_grid_stop(void)
{
    screen_grid_ticks = SCREEN_CLOCK_STOPPED;
    if (!screen_grid_underwater) {
        screen_flags &= ~SCREEN_CAPTURED;
    }
    screen_grid_time = 0.0F;
    screen_grid_reset();
}

void screen_grid_queue(void)
{
    // @bug logic: the steps are counted while the clock is stopped too, and a
    // start doesn't clear them. the first tick then adds them to the time
    if (steps_left().count) {
        screen_grid_steps_unqueued++;
        return;
    }
    if (screen_grid_ticks >= 0) {
        DrawItem item;
        item.argument = screen_grid_steps_unqueued;
        item.function = DRAW_CALLBACK(screen_grid_tick);
        item.key.order = 0;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
        screen_grid_steps_unqueued = 0;
    }
}

void screen_grid_tick(int steps_unqueued)
{
    if (!(screen_flags & (SCREEN_DISSOLVING | SCREEN_FILLED))) {
        screen_grid_capture();
        if (screen_grid_capture_texture) {
            screen_grid_draw();
            screen_grid_time = (steps_unqueued + 1.0F) + screen_grid_time;
        }
    }
    screen_grid_ticks++;
}
