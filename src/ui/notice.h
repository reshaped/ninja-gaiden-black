// the notice: a text in a box at the middle of the darkened screen, in front of
// everything else. one notice reports that the player's pad is unplugged
#ifndef UI_NOTICE_H
#define UI_NOTICE_H

#include "text/font.h"

// the texts for an unplugged pad. each is a sprintf format that takes the pad's
// port, counted from 1
#define NOTICE_PAD_OUT 0x50000
#define NOTICE_PAD_OUT_MENU 0x50001 // over the inventory's menus
#define NOTICE_FATAL 0x50004 // for notice_fatal_show (game/screens.h)
#define NOTICE_TEXT_SIZE 1000 // the buffer for a pad's text, in bytes

// the box's layout, in pixels, which the online screen's notices share
#define NOTICE_TEXT_WIDTH 593.0F // a wider text is narrowed to this
#define NOTICE_MARGIN 10.0F // added to the text's width and height
#define NOTICE_WIDTH_LEAST 400
#define NOTICE_HEIGHT_LEAST 128
// the border goes round the box moved right and down by this
#define NOTICE_BORDER_OFFSET 6
// how much of the box's width and height the border's corners take. its edges
// are stretched over the rest
#define NOTICE_CORNERS_WIDTH 78.0F
#define NOTICE_CORNERS_HEIGHT 86.0F
// horizontal gap between the offset box and the corners of the border. the
// right edge uses the same gap
#define NOTICE_CORNER_OUT_X 25
#define NOTICE_CORNER_OUT_Y 21
#define NOTICE_EDGE_OUT 16 // the top edge and the left edge
#define NOTICE_BOTTOM_EDGE_OUT 24
#define NOTICE_TOP_LEFT_IMAGE 0x29
#define NOTICE_BOTTOM_LEFT_IMAGE 0x28
#define NOTICE_TOP_RIGHT_IMAGE 0x2b
#define NOTICE_BOTTOM_RIGHT_IMAGE 0x2a
#define NOTICE_EDGE_ACROSS_IMAGE 0x2d
#define NOTICE_EDGE_DOWN_IMAGE 0x2c

struct Notice {
    int unk_0; // nothing reads it
    int unk_4; // nothing reads it
    int text; // the id of its text, or 0
    float unk_c; // nothing reads it
    short shown; // NOTICE_SHOWN, or 0
    int font;
};
#define NOTICE_SHOWN 2

extern struct Notice pad_notice; // the one notice, the pad's or another
extern int pad_missing; // 1 while the player's pad is unplugged

// watch the player's pad. call it once a step. it sets pad_missing as the pad
// is unplugged, and clears it as the pad comes back. while the pad is out it
// shows NOTICE_PAD_OUT, unless the message box shows that. it clears the notice
// as the pad comes back
void notice_pad_watch(void);
// show the notice, with the text of id text
void notice_start(int text);
// draw the active notice. hide pad messages while a movie runs or
// pad_notice_allowed (game/boot.h) returns false. opening the inventory
// switches the pad message to NOTICE_PAD_OUT_MENU and leaves it there
void notice_draw(void);
// the FrameStep (system/main.h) that draws the notice and nothing else. it
// always returns 1, so frames_run doesn't end
int notice_frame(int frame);

inline void notice_clear(void)
{
    pad_notice.unk_0 = 0;
    pad_notice.unk_4 = 0;
    pad_notice.text = 0;
    pad_notice.unk_c = 1.0F;
    pad_notice.shown = 0;
    pad_notice.font = FONT_OTHER;
}

#endif
