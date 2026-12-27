#include <d3d8types.h>
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "screen/freeze.h"
#include "screen/screen.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "unit/unit.h"
#include "screen/freeze_clock/values.inc"

void screen_freeze_tick(int steps_unqueued);

int screen_freeze_steps = SCREEN_FREEZE_STEPS_INITIAL;

unsigned int screen_freeze_tint = SCREEN_FREEZE_TINT_INITIAL;

float screen_freeze_inset_v;

float screen_freeze_inset_u;

int screen_freeze_steps_unqueued = 0;

int screen_freeze_capture_off = 0;

float screen_freeze_time = 0;

int screen_flags;

void screen_freeze_start(void)
{
    screen_freeze_time = 0.0F;
    screen_freeze_steps = 0;
    screen_freeze_steps_unqueued = 0;
    screen_freeze_capture_off = 1;
    screen_freeze_inset_u = screen_aspect() * SCREEN_FREEZE_START_INSET;
    screen_freeze_inset_v = SCREEN_FREEZE_START_INSET;
    screen_freeze_tint &= SCREEN_FREEZE_TINT_RGB;
}

#define FREEZE_SILENCE_STEPS 60 // when the sounds end
#define FREEZE_SILENCE_FRAMES 120 // what their channels fade out over

void screen_freeze_queue(void)
{
    if (steps_left().count) {
        screen_freeze_steps_unqueued++;
        return;
    }
    if (screen_freeze_steps >= 0) {
        DrawItem item;
        item.argument = screen_freeze_steps_unqueued;
        item.function = DRAW_CALLBACK(screen_freeze_tick);
        item.key.order = 0;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
        // @bug logic: the clock advances a frame at a time. skipping past
        // FREEZE_SILENCE_STEPS leaves the sounds playing
        if (screen_freeze_steps == FREEZE_SILENCE_STEPS) {
            stream_sounds_end(0);
            for (int i = 0; i < SOUND_CHANNELS; i++) {
                channel_fade(i, FADE_FROM_CURRENT, 0, FREEZE_SILENCE_FRAMES);
            }
            Unit *unit = units;
            for (int i = 0; i < UNITS; i++, unit++) {
                unit->sounds_and_effects_off = 1;
            }
        }
        screen_freeze_steps_unqueued = 0;
    }
}

#define FREEZE_END_MUSIC 0x42
#define FREEZE_END_MUSIC_FRAMES 60 // one third of the music fade-in duration

void screen_freeze_tick(int steps_unqueued)
{
    if (screen_freeze_steps >= SCREEN_FREEZE_STEPS) {
        if (!screen_freeze_capture_off) {
            screen_freeze_advance(1, steps_unqueued);
        }
        screen_freeze_steps = SCREEN_CLOCK_STOPPED;
        music_play_fading_in(FREEZE_END_MUSIC, 100, FREEZE_END_MUSIC_FRAMES);
        if (!screen_freeze_capture_off) {
            screen_flags &= ~SCREEN_CAPTURED;
        }
    } else if (screen_freeze_steps == SCREEN_CLOCK_STOPPED) {
        // effect_systems_reset stopped the clock after the tick was queued
        if (!screen_freeze_capture_off) {
            screen_freeze_advance(0, steps_unqueued);
        }
    } else {
        if (!screen_freeze_capture_off) {
            screen_freeze_advance(1, steps_unqueued);
        }
        screen_freeze_steps += steps_unqueued + 1;
    }
}
