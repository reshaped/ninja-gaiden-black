// sprite animations: sprites that tweens move (ui/tween.h). the text boxes draw
// them round their labels, and scenes start them
#ifndef UI_SPRITE_ANIMATION_H
#define UI_SPRITE_ANIMATION_H

#include "ui/tween.h"

struct Sprite;

#define SPRITE_ANIMATIONS 100

// an animation's starting sprite. sprite_init (ui/sprite.h) sets the rest
struct SpriteAnimationRequest {
    int image;
    float alpha;
    float scale; // the sprite's scale_x and scale_y
    short x;
    short y;
    unsigned short index; // of the animation, below SPRITE_ANIMATIONS
    char anchor;
    short order;
};

// stop every animation and free every tween
void sprite_animations_reset(void);
// start animation request->index, or start it over without its tweens, and
// return 1. it returns 0 for a null request, a negative image or an index out
// of range
int sprite_animation_start(SpriteAnimationRequest *request);
// start animation index on a copy of sprite, as sprite_animation_start does
int sprite_animation_set(unsigned short index, Sprite *sprite);
// stop animation index and free its tweens. it returns 0 for an index out of
// range, else 1
int sprite_animation_reset(unsigned short index);
// call once per step to advance each running animation and queue its sprite. an
// ends_owner reset still queues image 0 at the top left once. the sprite draws
// if a loaded bank contains that image
void sprite_animations_step(void);
// start a tween at its target's current value and return 1. return 0 if the
// animation is stopped, the pool is full, request is null, target >=
// TWEEN_TARGETS or curve >= TWEEN_CURVES
int sprite_tween_add(const TweenRequest *request);

#endif
