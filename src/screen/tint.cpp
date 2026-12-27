#include <d3d8.h>
#include "math/float_word.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/screen.h"
#include "screen/tint.h"

// the steps a tint shows, and a fade runs, when it is given 0
#define TINT_STEPS_DEFAULT 240

void screen_tints_draw(void);

ScreenTint screen_tints[SCREEN_TINTS];

int screen_tints_blend_mode;

ScreenColorVertex screen_tint_quad[4];

static inline bool screen_tints_none_fading_or_held(void)
{
    for (int i = 0; i < SCREEN_TINTS; i++) {
        // @bug logic: a timed tint from effect_slot_start is neither held nor
        // fading. stopping another tint or finishing a fade can clear
        // SCREEN_TINTED and hide it until a new tint starts
        if (screen_tints[i].fade_steps != 0 || screen_tints[i].steps_left < 0) {
            return false;
        }
    }
    return true;
}

void screen_tints_reset(void)
{
    for (int i = 0; i < SCREEN_TINTS; i++) {
        screen_tints[i].red = 0;
        screen_tints[i].green = 0;
        screen_tints[i].blue = 0;
        screen_tints[i].alpha = 0;
        screen_tints[i].from_color = 0;
        screen_tints[i].to_color = 0;
        screen_tints[i].fade_from = 0;
        screen_tints[i].fade_to = 0;
        screen_tints[i].unk_12 = 4;
        screen_tints[i].unk_14 = 0;
        screen_tints[i].eased = 0;
        screen_tints[i].steps_left = 0;
        screen_tints[i].fade_step = 0;
        screen_tints[i].fade_steps = 0;
        screen_tints[i].delay = 0;
        screen_tints[i].crossfade_next = 0;
        screen_tints[i].crossfading = 0;
        screen_tints[i].skip_next = 0;
    }
    screen_tints_blend_mode = BLEND_MODE_ALPHA;
}

void screen_tints_step(void)
{
    for (int i = 0; i < SCREEN_TINTS; i++) {
        ScreenTint *tint = &screen_tints[i];
        if (tint->delay) {
            tint->delay--;
            continue;
        }
        if (tint->fade_steps) {
            int step = tint->fade_step;
            int steps = tint->fade_steps;
            if (step <= steps) {
                unsigned int whole = steps;
                unsigned int done = step;
                if (tint->eased) {
                    done = step * step * step;
                    whole = steps * steps * steps;
                }
                if (tint->crossfading == 1) {
                    // read ARGB even though start and fade pack RGBA. no caller
                    // starts a crossfade
                    unsigned int color =
                        color_blend(tint->from_color, tint->to_color,
                                    (float)step / (float)steps);
                    tint->blue = (unsigned char)color;
                    tint->green = (unsigned char)(color >> 8);
                    tint->red = (unsigned char)(color >> 16);
                    tint->alpha = (unsigned char)(color >> 24);
                } else {
                    tint->alpha = (unsigned char)FLOAT_WORD((
                                      (float)(tint->fade_to - tint->fade_from) *
                                      (float)done / (float)whole)) +
                                  tint->fade_from;
                }
                tint->fade_step = step + 1;
            } else if (tint->steps_left >= 0) {
                tint->alpha = tint->fade_to;
                if (tint->crossfading) {
                    unsigned char r = ((unsigned char *)&tint->to_color)[2];
                    unsigned char g = ((unsigned char *)&tint->to_color)[1];
                    unsigned char b = ((unsigned char *)&tint->to_color)[0];
                    tint->red = r;
                    tint->green = g;
                    tint->blue = b;
                }
                tint->steps_left = 0;
                tint->fade_steps = 0;
                tint->fade_step = 0;
                bool none_fading_or_held = true;
                for (int j = 0; j < SCREEN_TINTS; j++) {
                    if (screen_tints[j].fade_steps != 0 ||
                        screen_tints[j].steps_left < 0) {
                        none_fading_or_held = false;
                        break;
                    }
                }
                if (none_fading_or_held) {
                    screen_flags &= ~SCREEN_TINTED;
                }
                screen_tints_blend_mode = BLEND_MODE_ALPHA;
            } else {
                tint->fade_steps = 0;
            }
        }
        if (tint->steps_left > 0) {
            tint->steps_left--;
        }
    }
}

#define TINTS_ORDER 500 // in DRAW_LAST

void screen_tints_queue(void)
{
    DrawItem item;
    item.argument = 0;
    item.function = DRAW_CALLBACK(screen_tints_draw);
    item.key.order = TINTS_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
}

void screen_tints_draw(void)
{
    for (int i = 0; i < SCREEN_TINTS; i++) {
        if (screen_tints[i].steps_left == 0) {
            continue;
        }
        unsigned int color =
            D3DCOLOR_ARGB(screen_tints[i].alpha, screen_tints[i].red,
                          screen_tints[i].green, screen_tints[i].blue);
        screen_tint_quad[0].color = color;
        screen_tint_quad[1].color = color;
        screen_tint_quad[2].color = color;
        screen_tint_quad[3].color = color;
        screen_states_untextured_set();
        if (screen_tints[i].mode == SCREEN_TINT_GREY) {
            render_state_set_cached_inline(D3DRS_SRCBLEND,
                                           D3DBLEND_INVDESTCOLOR);
            render_state_set_cached_inline(D3DRS_DESTBLEND,
                                           D3DBLEND_INVSRCALPHA);
        } else {
            blend_mode_set(screen_tints_blend_mode);
        }
        D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, screen_tint_quad,
                                 sizeof(ScreenColorVertex));
        // give the draw lists their states again
        quad_states_begin();
    }
}

#define CROSSFADE_WHITE 0xffffff00 // RGBA, as from_color is, at alpha 0

void __stdcall screen_tint_start(int index, int mode, int time, int alpha,
                                 int unk_14, int eased)
{
    if (screen_tints[index].skip_next) {
        screen_tints[index].skip_next = 0;
        return;
    }
    if (screen_flags & SCREEN_CAPTURED) {
        return;
    }
    screen_flags = (screen_flags & ~SCREEN_FLAG_2) | SCREEN_TINTED;
    if (index >= SCREEN_TINTS) {
        return;
    }
    screen_tints[index].mode = mode;
    if (screen_tints[index].crossfade_next) {
        screen_tints[index].crossfading = 1;
        screen_tints[index].crossfade_next = 0;
        screen_tints[index].from_color = (screen_tints[index].red << 24) |
                                         (screen_tints[index].green << 16) |
                                         (screen_tints[index].blue << 8) |
                                         screen_tints[index].alpha;
        screen_tints[index].to_color =
            mode != SCREEN_TINT_BLACK ? CROSSFADE_WHITE : 0;
        screen_tints[index].unk_14 = unk_14;
        screen_tints[index].alpha = alpha;
    } else {
        screen_tints[index].unk_14 = unk_14;
        screen_tints[index].alpha = alpha;
        screen_tints[index].crossfading = 0;
        switch (mode) {
        case SCREEN_TINT_BLACK:
            screen_tints[index].red = screen_tints[index].green =
                screen_tints[index].blue = 0;
            break;
        case SCREEN_TINT_WHITE:
            screen_tints[index].red = screen_tints[index].green =
                screen_tints[index].blue = 0xff;
            break;
        case SCREEN_TINT_RED:
            screen_tints[index].red = 0xff;
            screen_tints[index].green = screen_tints[index].blue = 0;
            break;
        case SCREEN_TINT_GREY:
            screen_tints[index].red = screen_tints[index].green =
                screen_tints[index].blue = 0x80;
            screen_tints[index].unk_12 = 0;
            break;
        case SCREEN_TINT_KEPT:
            break;
        default:
            return;
        }
    }
    screen_tints[index].eased = eased;
    // @hack link: pass the time through a local, though direct assignment is
    // possible. the local keeps one store in effect_slot_start
    int steps = time ? time : TINT_STEPS_DEFAULT;
    screen_tints[index].steps_left = steps;
    screen_tints[index].fade_steps = 0;
    screen_tints[index].fade_step = 0;
    screen_tints[index].delay = 0;
}

int screen_tint_stop(int index)
{
    // @bug logic: the test still counts the tint being stopped. stopping the
    // last held tint so leaves SCREEN_TINTED set, and an empty draw is queued
    // each frame until a later stop or fade clears it
    if (screen_tints_none_fading_or_held()) {
        screen_flags &= ~SCREEN_TINTED;
    }
    screen_tints_blend_mode = BLEND_MODE_ALPHA;
    if (index >= SCREEN_TINTS) {
        return 0;
    }
    ScreenTint *tint = &screen_tints[index];
    tint->crossfade_next = 0;
    tint->crossfading = 0;
    if (tint->steps_left != 0) {
        tint->steps_left = 0;
        return 1;
    }
    return 0;
}

void __stdcall screen_tint_fade_to(int index, int time, int target)
{
    if (index >= SCREEN_TINTS) {
        return;
    }
    ScreenTint *tint = &screen_tints[index];
    if (tint->steps_left == 0) {
        return;
    }
    tint->fade_steps = time ? time : TINT_STEPS_DEFAULT;
    tint->fade_from = tint->alpha;
    tint->fade_step = 0;
    tint->fade_to = target;
    if (tint->crossfading == 1) {
        unsigned char *bytes = (unsigned char *)&tint->to_color;
        tint->to_color = (bytes[2] << 24) | (bytes[1] << 16) | (bytes[0] << 8) |
                         (unsigned char)tint->fade_to;
    }
}
