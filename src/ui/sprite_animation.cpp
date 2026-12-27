// the sprite animations and the tweens that move them, and the setting of a
// screen line across (ui/draw_list.h)

#include "game/play.h"
#include "math/curve.h"
#include "ui/draw_list.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "ui/sprite_animation.h"

#define SPRITE_TWEENS 100 // the pool the animations share
#define STOPPED_ORDER 0x1cc

// a tween as it runs. ui/tween.h says how it moves
struct SpriteTween {
    SpriteTween *next; // on its animation's list, or null for the last
    float from; // the value its target had when it was added
    float to;
    float top; // top, bottom and period come from the request
    float bottom;
    float period;
    int start_step; // its animation's steps as it was added. unread
    int steps; // its length, or negative for no end
    int animation; // -1 while it is free
    int step; // the steps it has run
    int target; // a TweenTarget
    int curve; // a TweenCurve
    short ends_animation;
    short waits_while_paused;
};

struct SpriteAnimation {
    SpriteTween *first; // of its tweens, or null for none
    Sprite sprite;
    int steps; // the steps since it started, or -1 while it is stopped
    short running; // 1 while it runs, else 0
    short index; // its place in sprite_animations while it runs
};

SpriteAnimation sprite_animations[SPRITE_ANIMATIONS];

SpriteTween sprite_tweens[SPRITE_TWEENS];

// free tween, but keep its ends_animation
//
// @hack spelling: the clearing order puts next among the last fields, unlike
// the declaration order
inline void sprite_tween_clear(SpriteTween *tween)
{
    tween->from = 0.0F;
    tween->to = 0.0F;
    tween->top = 0.0F;
    tween->bottom = 0.0F;
    tween->period = 0.0F;
    tween->start_step = 0;
    tween->steps = 0;
    tween->step = 0;
    tween->animation = -1;
    tween->target = 0;
    tween->next = 0;
    tween->curve = 0;
    tween->waits_while_paused = 1;
}

// free tween and every tween after it on its list
//
// @hack link: __forceinline instead of inline holds in place the code of
// sprite_animation_start, sprite_animation_set and sprite_animation_reset
__forceinline void sprite_tweens_free(SpriteTween *tween)
{
    while (tween) {
        SpriteTween *next = tween->next;
        sprite_tween_clear(tween);
        tween = next;
    }
}

void sprite_animation_init(SpriteAnimation *animation,
                           SpriteAnimationRequest *request)
{
    // @hack spelling: the fields of animation take values out of
    // declaration order
    sprite_init(&animation->sprite, request->image, request->x, request->y,
                request->order);
    animation->steps = 0;
    animation->running = 1;
    animation->index = request->index;
    animation->first = 0;
    animation->sprite.scale_x = request->scale;
    animation->sprite.scale_y = request->scale;
    animation->sprite.alpha = request->alpha;
    animation->sprite.anchor = request->anchor;
}

// free the tweens before stopping the animation. this drops the list
//
// @hack spelling: set animation->first last, out of declaration order
static inline void sprite_animation_stop(SpriteAnimation *animation)
{
    sprite_init(&animation->sprite, 0, 0, 0, STOPPED_ORDER);
    animation->steps = -1;
    animation->running = 0;
    animation->index = 0;
    animation->first = 0;
}

void sprite_animations_reset(void)
{
    for (unsigned int i = 0; i < SPRITE_ANIMATIONS; i++) {
        sprite_animation_stop(&sprite_animations[i]);
    }
    for (unsigned int i = 0; i < SPRITE_TWEENS; i++) {
        sprite_tween_clear(&sprite_tweens[i]);
    }
}

int sprite_animation_start(SpriteAnimationRequest *request)
{
    if (!request) {
        return 0;
    }
    if (request->index >= SPRITE_ANIMATIONS) {
        return 0;
    }
    if (request->image < 0) {
        return 0;
    }
    SpriteAnimation *animation = &sprite_animations[request->index];
    sprite_tweens_free(animation->first);
    sprite_animation_init(animation, request);
    return 1;
}

int sprite_animation_set(unsigned short index, Sprite *sprite)
{
    if (!sprite) {
        return 0;
    }
    if (index >= SPRITE_ANIMATIONS) {
        return 0;
    }
    if (sprite->image < 0) {
        return 0;
    }
    SpriteAnimation *animation = &sprite_animations[index];
    sprite_tweens_free(animation->first);
    // @hack spelling: the fields of animation are set out of declaration order
    animation->sprite = *sprite;
    animation->index = index;
    animation->steps = 0;
    animation->first = 0;
    animation->running = 1;
    return 1;
}

int sprite_animation_reset(unsigned short index)
{
    if (index >= SPRITE_ANIMATIONS) {
        return 0;
    }
    SpriteAnimation *animation = &sprite_animations[index];
    sprite_tweens_free(animation->first);
    sprite_animation_stop(animation);
    return 1;
}

void sprite_animations_step(void)
{
    for (unsigned int i = 0; i < SPRITE_ANIMATIONS; i++) {
        SpriteAnimation *animation = &sprite_animations[i];
        if (!animation->running) {
            continue;
        }
        animation->steps++;
        SpriteTween *previous = 0;
        SpriteTween *tween = animation->first;
        while (tween) {
            // @hack spelling: the pause test goes through held instead of being
            // written as !tween->waits_while_paused || !world_paused in the if
            short held = (tween->waits_while_paused != 0 && world_paused)
                             ? tween->waits_while_paused
                             : 0;
            if (held == 0) {
                int step = tween->step++;
                int steps = tween->steps;
                int end = (steps >= 0 && step >= steps) ? tween->steps : -1;
                if (end < 0) {
                    // @bug arithmetic: a single step divides by zero. linear
                    // and eased curves produce NaN, which reaches shade and
                    // passes the alpha clamp. conversion gives 0x80000000, so x
                    // or y gets 0 in the low 16 bits
                    float per_step = (tween->to - tween->from) / (steps - 1);
                    // @bug uninitialized: sprite_tween_add accepts
                    // TWEEN_REVEAL, TWEEN_SHAKE, TWEEN_STILL and negative
                    // curves. none sets value here, so the target gets the
                    // previous result or uninitialized stack data
                    float value;
                    switch (tween->curve) {
                    case TWEEN_LINEAR:
                        value = step * per_step + tween->from;
                        break;
                    case TWEEN_PULSE:
                        value = pulse(step, (int)tween->top, (int)tween->bottom,
                                      (int)tween->period) /
                                256.0F;
                        break;
                    case TWEEN_EASE_IN:
                        // @bug logic: the last step's share of the span is
                        // 2 * (steps - 1) / steps, past the end for a tween of
                        // more than two steps
                        value = ((float)step / steps * 2.0F) * step * per_step +
                                tween->from;
                        break;
                    case TWEEN_EASE_OUT:
                        // @bug logic: step / steps, where step / (steps - 1)
                        // would reach the end. the last step's share of the
                        // span is 1 + 1 / steps, past the end
                        value = (2.0F - (float)step / steps) * step * per_step +
                                tween->from;
                        break;
                    case TWEEN_CUBIC: {
                        Curve curve;
                        curve.y[0] = tween->from;
                        curve.y[1] = tween->top;
                        curve.y[2] = tween->bottom;
                        curve.y[3] = tween->to;
                        // @bug logic: step / steps, where step / (steps - 1)
                        // would reach the end. the last step's t is
                        // (steps - 1) / steps, short of the end
                        curve.t = (float)step / steps;
                        curve.x1 = 0.33F;
                        curve.x2 = 0.67F;
                        value = curve_value(&curve);
                        break;
                    }
                    }
                    switch (tween->target) {
                    case TWEEN_ALPHA:
                        if (value > 1.0F) {
                            value = 1.0F;
                        } else if (value < 0.0F) {
                            value = 0.0F;
                        }
                        animation->sprite.alpha = value;
                        break;
                    case TWEEN_SHADE:
                        animation->sprite.shade = value;
                        break;
                    case TWEEN_X:
                        animation->sprite.x = (short)value;
                        break;
                    case TWEEN_Y:
                        animation->sprite.y = (short)value;
                        break;
                    }
                } else {
                    // @hack spelling: ends_animation is tested in each arm
                    // instead of once before them
                    if (previous) {
                        if (tween->ends_animation) {
                            sprite_animation_reset(animation->index);
                            break;
                        }
                        previous->next = tween->next;
                        sprite_tween_clear(tween);
                        tween = previous;
                    } else {
                        if (tween->ends_animation) {
                            sprite_animation_reset(animation->index);
                            break;
                        }
                        animation->first = tween->next;
                        sprite_tween_clear(tween);
                        // @bug logic: the new first tween is not moved this
                        // step, as tween = tween->next below passes over it
                        tween = animation->first;
                        if (!tween) {
                            break;
                        }
                    }
                }
            }
            previous = tween;
            tween = tween->next;
        }
        // @bug logic: a tween with ends_animation stops the animation but still
        // queues the reset sprite once. if image 0 is loaded it draws opaque at
        // the top left at STOPPED_ORDER
        sprite_queue(&animation->sprite);
    }
}

int sprite_tween_add(const TweenRequest *request)
{
    if (!request) {
        return 0;
    }
    if (request->target >= TWEEN_TARGETS) {
        return 0;
    }
    if (request->curve >= TWEEN_CURVES) {
        return 0;
    }
    SpriteAnimation *animation = &sprite_animations[request->index];
    if (animation->running != 1) {
        return 0;
    }
    // @hack spelling: a tween pointer walks beside i. &sprite_tweens[i] after
    // the search gives the same element
    int i;
    SpriteTween *tween;
    for (i = 0, tween = sprite_tweens; i < SPRITE_TWEENS; i++, tween++) {
        if (tween->animation < 0) {
            break;
        }
    }
    if (i >= SPRITE_TWEENS) {
        return 0;
    }
    sprite_tween_clear(tween);
    // @hack spelling: tween fields get their values in a different order from
    // their declarations
    tween->steps = request->duration;
    tween->start_step = animation->steps;
    tween->to = request->to;
    tween->target = request->target;
    tween->animation = request->index;
    tween->curve = request->curve;
    tween->ends_animation = request->ends_owner;
    tween->waits_while_paused = request->waits_while_paused;
    switch (tween->target) {
    case TWEEN_ALPHA:
        tween->from = animation->sprite.alpha;
        break;
    case TWEEN_SHADE:
        tween->from = animation->sprite.shade;
        break;
    case TWEEN_X:
        tween->from = animation->sprite.x;
        break;
    case TWEEN_Y:
        tween->from = animation->sprite.y;
        break;
    }
    tween->top = request->top;
    tween->bottom = request->bottom;
    tween->period = request->period;
    if (animation->first) {
        SpriteTween *last = animation->first;
        for (int n = 0; n < SPRITE_TWEENS; n++) {
            if (!last->next) {
                last->next = tween;
                return 1;
            }
            last = last->next;
        }
        return 0;
    }
    animation->first = tween;
    return 1;
}

void screen_line_set_across(ScreenLine *line, int x0, int y, int x1,
                            unsigned int color)
{
    screen_line_set(line, x0, y, x1, y, color, 1);
}
