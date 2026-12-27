// the message box's state

#include "game/boot.h"
#include "text/texts.h"
#include "ui/message_box.h"

int message_box_state;

int message_box_asks_press;

int message_box_steps_left;

int message_box_kept_asks_press;

int message_box_text;

int message_box_kept_text;

void message_box_show(unsigned int id, int asks_press)
{
    if (!id) {
        return;
    }
    unsigned char read_language;
    // @hack type: the cast narrows language to its low byte before the test.
    // language itself serves
    if ((unsigned char)language != LANGUAGE_JAPANESE) {
        read_language = TEXT_OTHER;
    } else {
        read_language = TEXT_JAPANESE;
    }
    if (!text_for(id, read_language)) {
        return;
    }
    if (message_box_state == MESSAGE_BOX_CLOSED) {
        message_box_state = MESSAGE_BOX_OPENING;
        message_box_steps_left = MESSAGE_BOX_STEPS;
        message_box_kept_text = 0;
        message_box_kept_asks_press = 0;
        message_box_text = id;
        message_box_asks_press = asks_press;
        return;
    }
    message_box_state = MESSAGE_BOX_OPEN;
    message_box_steps_left = 0;
    if (message_box_text != id) {
        message_box_kept_text = message_box_text;
        message_box_kept_asks_press = message_box_asks_press;
    }
    message_box_text = id;
    message_box_asks_press = asks_press;
}

void message_box_dismiss(void)
{
    if (message_box_kept_text) {
        message_box_text = message_box_kept_text;
        message_box_asks_press = message_box_kept_asks_press;
        message_box_kept_text = 0;
        message_box_kept_asks_press = 0;
    } else if (message_box_state == MESSAGE_BOX_OPEN) {
        message_box_state = MESSAGE_BOX_CLOSING;
        message_box_steps_left = MESSAGE_BOX_STEPS;
        message_box_asks_press = 0;
    } else if (message_box_state == MESSAGE_BOX_CLOSING) {
        message_box_clear();
    }
}

int message_box_step(void)
{
    if (message_box_state != MESSAGE_BOX_OPEN &&
        message_box_state != MESSAGE_BOX_CLOSED) {
        message_box_steps_left--;
    }
    if (message_box_steps_left <= 0) {
        message_box_steps_left = 0;
        switch (message_box_state) {
        case MESSAGE_BOX_OPENING:
            message_box_state = MESSAGE_BOX_OPEN;
            break;
        case MESSAGE_BOX_CLOSING:
            message_box_clear();
            break;
        }
    }
    return 1;
}
