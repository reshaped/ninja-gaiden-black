// the message box: a text in a panel across the screen's lower part, and a
// press prompt under it
#ifndef UI_MESSAGE_BOX_H
#define UI_MESSAGE_BOX_H

enum MessageBoxState {
    MESSAGE_BOX_CLOSED,
    MESSAGE_BOX_OPEN,
    MESSAGE_BOX_OPENING,
    MESSAGE_BOX_CLOSING
};
#define MESSAGE_BOX_STEPS 15 // the steps of an opening or a closing

extern int message_box_state; // a MessageBoxState
extern int message_box_steps_left; // in its opening or its closing
extern int message_box_text; // the id of its text, or 0
extern int message_box_asks_press; // 1 to draw the press prompt
// text ID restored by message_box_dismiss, or 0 if no message was kept
extern int message_box_kept_text;
extern int message_box_kept_asks_press;

// show the text for id. a closed box opens over MESSAGE_BOX_STEPS. an open box
// changes immediately. on a text change, remember the previous text for
// message_box_dismiss. ignore IDs without text
void message_box_show(unsigned int id, int asks_press);
// restore the previous message if one was saved. otherwise close the box over
// MESSAGE_BOX_STEPS. calling during a close finishes it immediately. calling
// during opening has no effect
void message_box_dismiss(void);
// run the box's opening or closing for a step. it always returns 1
int message_box_step(void);
// draw the box, unless it is closed. it always returns 1
int message_box_draw(void);

// close the box at once, and keep no message
inline void message_box_clear(void)
{
    message_box_state = MESSAGE_BOX_CLOSED;
    message_box_steps_left = 0;
    message_box_text = 0;
    message_box_kept_text = 0;
    message_box_asks_press = 0;
    message_box_kept_asks_press = 0;
}

#endif
