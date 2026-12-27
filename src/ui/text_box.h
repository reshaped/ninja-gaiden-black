// text boxes: ten labels for the text shown in play. each box opens in a mode
// that sets how its text appears, pages on and leaves
#ifndef UI_TEXT_BOX_H
#define UI_TEXT_BOX_H

#include "input/pad.h"
#include "ui/label.h"
#include "ui/sprite_animation.h"

#define TEXT_BOXES 10
#define MAIN_BOX 0 // the events' texts and the subtitles
#define CAPTION_BOX 5
#define PROMPT_BOX 6
#define SHOP_BOX 7 // opens even while a message window is out
#define HELD_CAPTION_BOX 8

// the sprite animations that draw the captions' bars and the prompt's border
#define CAPTION_ANIMATION 0 // the first of three
#define PROMPT_ANIMATION 3 // the first of two
#define HELD_CAPTION_ANIMATION 5 // the first of three

// the lengths of the fades are in 60ths of a second
enum TextBoxMode {
    // type the message in the strip at 1.1 times the requested scale. shrink
    // the first page to fit if it exceeds 530 pixels. press to advance
    TEXT_BOX_MESSAGE,
    // fades in to an alpha of 0.7 over 20 and out over 20 from its step 80, and
    // closes at its step 120. a paused world holds it
    TEXT_BOX_CAPTION,
    // fades in to an alpha of 0.7 over 5. use prompt_request
    TEXT_BOX_PROMPT,
    // fades in and out over 5, at 1.1 times the request's scales. it shows only
    // while system_save.subtitles is set
    TEXT_BOX_FADED,
    TEXT_BOX_TYPED, // types its text out. only text_box_advance pages it on
    // fades in to an alpha of 0.7 over 20. held_caption_fade_out ends it
    TEXT_BOX_HELD_CAPTION,
    // fades in, stays and fades out by its entry of timed_texts. it shows only
    // while system_save.subtitles is set. use subtitle_open
    TEXT_BOX_SUBTITLE,
    // show one page at a time in the message window. fade in and out over 20
    // sixtieths of a second each. press to advance
    TEXT_BOX_WINDOW,
    TEXT_BOX_MODES
};

// where a TEXT_BOX_WINDOW box's request puts its text, in pixels
#define WINDOW_BOX_X 360
#define WINDOW_BOX_Y 405
#define WINDOW_BOX_ANCHOR ANCHOR(ANCHOR_MIDDLE, ANCHOR_END)

// a tween as it runs, on its box's list. ui/tween.h says how it moves
struct TextBoxTween {
    struct TextBoxTween *next; // on its box's list, or null for the last
    float from; // the value its target had when it was added
    float to;
    float top; // nothing reads top, bottom or period
    float bottom;
    float period;
    int start_step; // its box's step as it was added. unread
    int steps; // its length
    int box; // -1 while it is free
    int step; // the steps it has run
    int target; // a TweenTarget
    int curve; // a TweenCurve
    short closes_box;
    short waits_while_paused;
};

struct TextBox {
    struct TextBoxTween *tweens; // the first of its tweens, or null
    struct Label label;
    // the steps since it opened. a TWEEN_SHAKE or TWEEN_STILL label keeps it at
    // 0. closing sets it to -1, and text_boxes_step may then raise it to 0
    int step;
    short open; // 1 while it is open
    unsigned short index; // its place in text_boxes while it is open
    unsigned short holds; // as TextBoxRequest.holds
    unsigned short mode; // a TextBoxMode
    unsigned short timing; // as TextBoxRequest.timing
    char pad_66[2];
};

// TextBoxRequest.timing in every mode but TEXT_BOX_SUBTITLE
#define TEXT_BOX_UNTIMED (-1)

struct TextBoxRequest {
    const char *text; // not copied, so it must last until the box closes
    // the text's alpha, from which a mode that fades in starts. TEXT_BOX_FADED
    // and TEXT_BOX_WINDOW start from 0 instead
    float alpha;
    float scale_x;
    float scale_y;
    int font; // a FONT_ (text/font.h)
    unsigned short x; // in pixels
    unsigned short y;
    unsigned short box;
    // nonzero to hold play while the box's message strip or window is out
    unsigned short holds;
    unsigned short mode; // a TextBoxMode
    short timing; // a subtitle's entry of timed_texts, or TEXT_BOX_UNTIMED
    unsigned char anchor; // as Sprite.anchor (ui/sprite.h)
    char pad_21;
    // as Sprite.order, from 301 to 511. any other is taken as 480
    unsigned short order;
    char line_limit; // as Label.line_limit (ui/label.h)
};

extern struct TextBox text_boxes[TEXT_BOXES];
// PAD_ buttons that advance TEXT_BOX_MESSAGE and TEXT_BOX_WINDOW. closing a
// window restores TEXT_BOX_ADVANCE_BUTTONS
extern int text_box_advance_buttons;
#define TEXT_BOX_ADVANCE_BUTTONS (PAD_A | PAD_X)
// nothing reads these flags. a reset or close sets the box's entry to 1. the
// shop also sets the SHOP_BOX entry
extern float text_box_fades[TEXT_BOXES];

// close every box and free all tweens. call sprite_animations_reset to remove
// caption bars and the prompt border. also call prompt_close or the old prompt
// will block the next prompt_request
void text_boxes_reset(void);
// step every open box and queue its text. call it once a step. no text draws in
// a scene while system_state.unk_f4 is set
void text_boxes_step(void);
// open request's box, and return 1. it changes request's font and scales, so
// set them again before the next call.
//
// it returns 0 and opens nothing when:
// - the box is open. a TEXT_BOX_FADED request may still take over one whose
//   text is all shown
// - the message strip or the message window is out, unless the box is SHOP_BOX
// - the text is null, or the box, the mode or the anchor is out of range
int text_box_open(struct TextBoxRequest *request);
// free the tweens and close the box. TEXT_BOX_FADED and a TEXT_BOX_WINDOW
// with a closing window fade out first. do not close again during the fade.
// until the next unpaused step, opening another box or adding any tween
// can leave this box open permanently. return 0 if index >= TEXT_BOXES,
// otherwise 1.
//
// closing TEXT_BOX_MESSAGE or TEXT_BOX_WINDOW closes the window only if
// the box holds play. otherwise call message_strip_close_and_release or
// message_window_close_and_release too. a window still opening remains
// open and keeps any hold on play
int text_box_close(unsigned short index);
// show the whole of box index's page, else turn to its next, else close it. it
// returns 0 for an index of TEXT_BOXES or more, else 1
int text_box_advance(unsigned short index);
// add a tween starting at the current target value and return 1. return 0 if
// the box is closed, no tween is free, request is null, target >= TWEEN_TARGETS
// or curve >= TWEEN_CURVES. request->index is unchecked.
//
// the first tween opens the strip for TEXT_BOX_MESSAGE or the window for
// TEXT_BOX_WINDOW.
//
// TWEEN_REVEAL runs until text_box_tweens_finish or close. a TEXT_BOX_WINDOW
// cannot advance pages while it runs. if label.revealing is clear, the last
// character fades in repeatedly. the text disappears when TWEEN_SHAKE or
// TWEEN_STILL finishes
int text_box_tween_add(const TweenRequest *request);
// finish and free every tween. return 1 for an open box or 0 for a closed box.
// index is unchecked. calling while label.revealing is set prevents paging. if
// another box reuses a freed tween before the next unpaused step, the tween can
// also run on this box
int text_box_tweens_finish(unsigned short index);

// the captions: a text centred at (x, y), over a bar centred across the screen
// whatever x is. text isn't copied, so it must last until the caption closes.
// no caption opens where text_box_open would refuse

// open text in CAPTION_BOX. text can't be null. in Japanese it opens only once
// map_current's key is loaded (ui/bank_slots.h)
void caption_open(const char *text, unsigned short x, unsigned short y);
// close the caption at once. it always returns 1
int caption_close(void);
// open text in HELD_CAPTION_BOX, in menu_font
void held_caption_open(const char *text, unsigned short x, unsigned short y);
void held_caption_fade_out(void);

// the prompt: a bordered text at the screen's right, above the unit bars. it
// closes at the first step for which prompt_request wasn't called. text isn't
// copied, so it must last until the prompt closes

// keep the prompt this step or open it with text if absent. a message strip or
// window that isn't closed, or a font index at or above FONTS, prevents
// opening. the prompt always draws in FONT_OTHER
void prompt_request(const char *text, int font);
// open the prompt using the default text if text is null. the same conditions
// as text_box_open can prevent it from opening
void prompt_open(const char *text);
// fade the prompt out and close it, whether or not it is requested
void prompt_fade_out(void);
// close the prompt at once
void prompt_close(void);

// close MAIN_BOX the way text_box_close does, and close the message strip and
// the message window at once. if one of them held play, play stays held
void main_box_close(void);
// open entry id of timed_texts in MAIN_BOX. an id out of range changes nothing.
// any other sets text_language and menu_font by language, even where nothing
// opens. nothing opens for an entry without a text, or where text_box_open
// would refuse
void subtitle_open(unsigned short id);

// @hack link: __forceinline takes the place of inline here. the forced inlining
// holds in place the code of item_get_start_script, revive_screen_start,
// screens_reset, mission_end_start and shop_screen_reset
__forceinline void play_texts_close(void)
{
    caption_close();
    prompt_close();
    text_box_close(MAIN_BOX);
}

#endif
