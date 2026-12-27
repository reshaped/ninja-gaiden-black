// a menu screen's bottom bar message, which fades in when its text changes
#ifndef MENU_MESSAGE_BAR_H
#define MENU_MESSAGE_BAR_H

#define MESSAGE_BAR_FADE_STEPS 7
// the steps for which a message asked for once shows, its fades included
#define MESSAGE_BAR_SHOW_STEPS 60
// the width a longer message is narrowed to, in pixels
#define MESSAGE_BAR_WIDTH_MOST 570.0F

// each screen with a bar keeps one
struct MessageBar {
    unsigned short id; // the text's id
    // steps remaining in the fade, or in the full display time for a one-time
    // message
    unsigned int steps;
    float fade; // 0 to 1
};

// advance the fade-in of message, or restart it for a new text id. it returns 1
// while the fade runs, and 0 on the starting step or once the fade is done
// @hack link: __forceinline rather than inline keeps this function inlined in
// the message draws of the band, the options caption and the saves screen
__forceinline int message_bar_show(MessageBar *message, unsigned short id)
{
    if (message->id != id) {
        message->id = id;
        message->steps = MESSAGE_BAR_FADE_STEPS;
        message->fade = 0.0F;
    } else if (message->steps) {
        --message->steps;
        message->fade = 1.0F - message->steps * (1.0F / MESSAGE_BAR_FADE_STEPS);
        return 1;
    } else {
        // @hack redundant: steps already holds the 0 written here. the store to
        // fade is enough by itself
        message->steps = 0;
        message->fade = 1.0F;
    }
    return 0;
}

#endif
