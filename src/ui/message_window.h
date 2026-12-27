// TEXT_BOX_MESSAGE opens a strip near the bottom of the screen. TEXT_BOX_WINDOW
// opens the message window.
//
// opening with hold set changes play_hold to PLAY_TASKS_HELD and increments
// menus_out. finishing a close undoes both and restores
// text_box_advance_buttons to TEXT_BOX_ADVANCE_BUTTONS, even if opening never
// held play. label_advance skips all three changes when it finishes a close
// immediately with release set to 0
#ifndef UI_MESSAGE_WINDOW_H
#define UI_MESSAGE_WINDOW_H

#include "ui/label.h"

// the steps of an opening or a closing
#define MESSAGE_STRIP_STEPS 15
#define MESSAGE_WINDOW_STEPS 20

enum MessageWindowState {
    MESSAGE_CLOSED,
    MESSAGE_OPEN,
    MESSAGE_OPENING,
    MESSAGE_CLOSING
};

extern int message_strip_state; // a MessageWindowState
extern int message_window_state; // a MessageWindowState
// the steps left of an opening or a closing. screens_task (game/screens.h)
// steps the strip's, and message_window_step the window's
extern int message_strip_steps_left;
extern int message_window_steps_left;
extern float message_strip_level; // how far it is open, 0 to 1
// multiplies the strip's height, as message_strip_level does. an opening sets
// it to 1
extern float message_strip_scale;
extern Label *message_window_label; // nothing reads it

// open the closed strip over MESSAGE_STRIP_STEPS. a call while it opens ends
// the opening at once. a call while it is open or closing does nothing. an
// opening clears label's cut
void message_strip_open(int hold, Label *label);
// close the open strip over MESSAGE_STRIP_STEPS. a call while it closes ends
// the closing at once. a call while it is opening does nothing
void message_strip_close_and_release(void);
// draw the strip, unless it is closed. it always returns 1
int message_strip_draw(void);

// use the same opening and closing rules as the message strip, over
// MESSAGE_WINDOW_STEPS. opening the window preserves label->cut
void message_window_open(int hold, Label *label);
void message_window_close_and_release(void);
// run the window's opening or closing for a step. it always returns 1
int message_window_step(void);

// close both windows at once. play stays held if an opening held it
inline void message_windows_reset(void)
{
    message_strip_state = MESSAGE_CLOSED;
    message_strip_steps_left = 0;
    label_more_sign_steps = 0;
    message_strip_scale = 1.0F;
    message_strip_level = 0.0F;
    message_window_state = MESSAGE_CLOSED;
    message_window_steps_left = 0;
    message_window_label = 0;
}

#endif
