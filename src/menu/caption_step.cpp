// the options caption rises from below on entry and drops back on exit

#include "math/float.h"
#include "menu/band.h"
#include "menu/options.h"
#include "menu/transition.h"

// distance below the resting position in pixels
#define CAPTION_DROP 100

int options_caption_transition_step(Transition *transition,
                                    const PromptRequest *request)
{
    int result = 0;
    // the options never request either map transition
    unsigned short kind = request->transition_kind;
    // @hack redundant: the second switch overwrites the initial drop and
    // fade_other before use
    switch (kind) {
    case TRANSITION_ENTER:
        transition->kind = kind;
        transition->fade_other = 0.0F;
        transition->drop = CAPTION_DROP;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_LEAVE:
        transition->kind = kind;
        transition->fade_other = 1.0F;
        transition->drop = 0;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_MAP_OPEN:
        transition->kind = TRANSITION_MAP_OPEN;
        transition->drop = 0;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_MAP_CLOSE:
        transition->kind = TRANSITION_MAP_CLOSE;
        transition->drop = CAPTION_DROP;
        transition->remaining = TRANSITION_STEPS;
        break;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - transition->fade;
        transition->drop = float_to_int(transition->fade * CAPTION_DROP);
        result = 1;
        break;
    case TRANSITION_LEAVE: {
        // @hack spelling: recompute TRANSITION_FRACTION(elapsed) for fade_other
        // instead of reusing transition->fade
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        result = 1;
        transition->drop = float_to_int(transition->fade * CAPTION_DROP);
        break;
    }
    case TRANSITION_MAP_CLOSE:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->drop = float_to_int(transition->fade * CAPTION_DROP);
        result = 1;
        break;
    case TRANSITION_MAP_OPEN:
        transition->fade = TRANSITION_PROGRESS(transition);
        transition->drop = float_to_int(transition->fade * CAPTION_DROP);
        result = 1;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == TRANSITION_MAP_OPEN) {
        transition->kind = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}
