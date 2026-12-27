// tweens: values that move over a count of steps. the text boxes run them on
// their labels, and the sprite animations on their sprites
#ifndef UI_TWEEN_H
#define UI_TWEEN_H

// what a tween moves
enum TweenTarget {
    TWEEN_ALPHA, // held between 0 and 1
    TWEEN_SHADE,
    TWEEN_X,
    TWEEN_Y,
    // a label's characters, which a label effect draws. a sprite ignores it
    TWEEN_LABEL_EFFECT,
    TWEEN_TARGETS
};

// text boxes accept TWEEN_LINEAR, TWEEN_PULSE and label effects. sprites
// accept all curves except label effects. an unsupported curve leaves a
// stale value.
//
// TWEEN_LINEAR and the easing curves need at least two steps. one step
// gives NaN for alpha or shade and zero for x or y
enum TweenCurve {
    TWEEN_LINEAR,
    // swings between two levels, wherever the start and the end are. a text
    // box's falls from 230 to 64, in 256ths, over a second, and rises back over
    // the next
    TWEEN_PULSE,
    // start slowly and overshoot by almost the whole distance from start to end
    TWEEN_EASE_IN,
    TWEEN_EASE_OUT, // slows toward the end, and overshoots it a little
    TWEEN_CUBIC, // passes through two values, and stops short of the end
    // the label effects
    TWEEN_REVEAL, // bring the characters in one at a time
    TWEEN_SHAKE, // shake them
    TWEEN_STILL, // draw them as they are
    TWEEN_CURVES
};

// a tween to add to a sprite animation, with sprite_tween_add
// (ui/sprite_animation.h), or to a text box, with text_box_tween_add
// (ui/text_box.h)
struct TweenRequest {
    float to;
    // on a sprite, in steps, or negative to run until the animation is reset.
    // on a text box, in 60ths of a second
    int duration;
    int index; // of the animation or the box, unchecked
    int target; // a TweenTarget
    int curve; // a TweenCurve
    // TWEEN_PULSE's highest and lowest levels, in 256ths, or the two values
    // TWEEN_CUBIC passes through. a text box doesn't read these or period
    float top;
    float bottom;
    // TWEEN_PULSE's steps from top to bottom, and back. it must be 1 or more
    float period;
    // nonzero to hold play while the message strip or window that
    // text_box_tween_add opens is out. a sprite doesn't read it
    int holds;
    // nonzero to reset the animation or close the box when the tween ends
    short ends_owner;
    // nonzero to hold the tween while the world is paused
    short waits_while_paused;
};

#endif
