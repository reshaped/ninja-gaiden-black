// chapter_screen_state_set, whose body ui/chapter_screen_start.h gives

#include "ui/chapter_screen.h"
#include "ui/chapter_screen_start.h"

// @hack link: chapter_screen_state_set_inline is __forceinline here and inline
// in the header. __forceinline keeps the body in line in
// chapter_screen_state_set
__forceinline void chapter_screen_state_set_inline(unsigned int state,
                                                   unsigned int next);

void chapter_screen_state_set(unsigned int state)
{
    // @hack link: next passed from a local, not left to its default. a
    // constant next would put results_state_set in line here, and the local
    // keeps the call
    unsigned int next = RESULTS_IDLE;
    chapter_screen_state_set_inline(state, next);
}
