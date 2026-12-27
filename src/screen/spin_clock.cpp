#include "game/requests.h"
#include "render/draw_queue.h"
#include "screen/buffer.h"
#include "screen/screen.h"
#include "screen/spin.h"
#include "screen/spin_clock/values.inc"

void screen_spin_tick(int steps_unqueued);

int screen_spin_ticks = SCREEN_SPIN_TICKS_INITIAL;

int screen_spin_steps_unqueued = 0;

D3DTexture *screen_spin_capture_texture = 0;

D3DTexture *screen_spin_feedback_texture = 0;

int screen_spin_angle = 0;

float screen_spin_time = 0;

void screen_spin_start(void)
{
    screen_spin_ticks = 0;
    screen_spin_ticks_released = 0;
    screen_spin_angle = 0;
    screen_spin_time_released = 0;
    screen_spin_time = 0.0F;
    screen_spin_capture_texture = screen_buffers[0].texture;
    screen_spin_feedback_texture = screen_buffers[1].texture;
    screen_flags &= ~SCREEN_CAPTURED;
    screen_flags ^= SCREEN_CAPTURED;
}

// in DRAW_LAST, after the tints, the shade and the interface
#define SPIN_TICK_ORDER 0x1229

void screen_spin_queue(void)
{
    if (steps_left().count) {
        screen_spin_steps_unqueued++;
        return;
    }
    if (screen_spin_ticks < 0) {
        return;
    }
    DrawItem item;
    item.argument = screen_spin_steps_unqueued;
    item.function = DRAW_CALLBACK(screen_spin_tick);
    item.key.order = SPIN_TICK_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    screen_spin_steps_unqueued = 0;
}

void screen_spin_tick(int steps_unqueued)
{
    if (screen_spin_ticks == 0) {
        screen_spin_capture();
    } else if (screen_spin_ticks != SCREEN_SPIN_END_TICKS &&
               screen_spin_capture_texture) {
        screen_spin_alias_set();
        screen_spin_draw();
        if (screen_spin_time < SCREEN_SPIN_HOLD_TIME ||
            screen_spin_time_released) {
            screen_spin_time = (steps_unqueued + 1.0F) + screen_spin_time;
        }
    }
    if (screen_spin_ticks == SCREEN_SPIN_END_TICKS) {
        screen_spin_ticks = SCREEN_CLOCK_STOPPED;
        screen_flags &= ~SCREEN_CAPTURED;
        return;
    }
    if (screen_spin_ticks < SCREEN_SPIN_HOLD_TICKS ||
        screen_spin_ticks_released) {
        screen_spin_ticks++;
    }
}
