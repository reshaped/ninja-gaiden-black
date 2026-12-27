// labels draw one sprite per character
//
// in these codes d is a digit. letters can be upper or lower case
// - @+d and @-d move the rest of the line d pixels right or left.
// - @BA, @BB, @BX, @BY, @BL and @BR draw a button of the pad, and @B+ a plus.
//   @B1 to @B9 draw entries 1 to 9 of label_button_images.
// - @A and a letter that action_letter_number knows draw the button that the
//   player binds to that action.
// - @Cd draws what follows in label_code_colors[d].
// - @Sd.d scales what follows. what comes before a page's first @S is measured
//   unscaled, but drawn at the scale of the page's last @S.
// - @W+dd sets LabelEffect.wait to dd steps, and @W-dd to -dd.
// - @R1 to @R4 draw images 0x8f to 0x92
#ifndef UI_LABEL_H
#define UI_LABEL_H

#include "math/vector.h"
#include "ui/sprite.h"

struct TextBoxTween;

// a text box tween applies its curve to the label's characters. TWEEN_REVEAL
// fades them in one at a time. TWEEN_SHAKE occasionally moves each character at
// random. TWEEN_STILL leaves them in place
struct LabelEffect {
    TextBoxTween *tween; // or null
    int steps; // the steps that the character coming in has taken
    int wait; // the steps added to tween->steps for each character
    unsigned int shown; // the character coming in, counted from 1
};
#define LABEL_ALL_SHOWN 0xffff // LabelEffect.shown once the page is in

// no explicit line limit. label_draw still returns -1 at LABEL_ALL_LINES line
// breaks
#define LABEL_ALL_LINES 255
// the line_limit and the fade_span that label_init gives
#define LABEL_PAGE_LINES 4
#define LABEL_FADE_SPAN 10

struct LabelPlace {
    short x;
    short y;
    unsigned short order; // as a Sprite's (ui/sprite.h)
};

struct Label {
    LabelEffect effect;
    const char *text;
    float alpha;
    float shade; // as a Sprite's
    float scale_x;
    float scale_y;
    int unk_24; // nothing reads it
    int cut; // 1 once label_draw finds lines past the page
    int revealing; // 1 while the effect brings the page in
    int fades; // 1 to fade the lines outside fade_top to fade_bottom
    // 1 to draw the more sign on a cut page. in TEXT_BOX_WINDOW a shipped bug
    // draws it in the wrong language, or leaves it out
    int more;
    int font;
    short first_line; // the text's line that the page starts at, from 0
    unsigned short page_end; // nothing reads it
    // with fades set, the lines between these two y show whole. outside them,
    // the lines fade out over fade_span pixels
    short fade_top;
    short fade_bottom;
    LabelPlace place;
    // align each line horizontally and the whole page vertically using the
    // sprite anchor
    unsigned char anchor;
    char spacing; // the pixels added after each character
    char line_gap; // the pixels added between lines
    unsigned char line_limit; // a page's lines, or LABEL_ALL_LINES
    char mode; // the TextBoxMode of its box, which places the more sign
    short fade_span;
};

// the button that the player binds to each action: its image, or a pair to
// press together. a label gives the X and A pair no width, and can fail to draw
// it at a page's start
#define ACTIONS 7
#define ACTION_BUTTONS_X_A (-1)
#define ACTION_BUTTONS_Y_B (-2)
extern int action_button_images[ACTIONS];

// the images of the pad's buttons. L and R are the triggers
#define BUTTON_X_IMAGE 5
#define BUTTON_Y_IMAGE 6
#define BUTTON_B_IMAGE 7
#define BUTTON_A_IMAGE 8
#define BUTTON_L_IMAGE 9
#define BUTTON_R_IMAGE 10
#define BUTTON_BLACK_IMAGE 11
#define BUTTON_WHITE_IMAGE 12
#define PAIR_PLUS_IMAGE 0x1b // between a pair's two buttons

extern int label_more_sign_steps; // the steps of the more sign's pulse
// the red, green, blue and alpha that each text starts in, 0 to 255
extern Vector label_color;

// draw up to line_limit lines starting at first_line. call once per step to
// advance the effect. return the number of line breaks or -1 for null text,
// a font index at or above FONTS or LABEL_ALL_LINES line breaks
int label_draw(Label *label);
// measure the page in pixels. write the label position to box.x and box.y and
// the dimensions to box.z and box.w. return the line count plus one if more
// text follows. clear cut. the same errors as label_draw return -1 and leave
// box unchanged.
//
// the measurement includes trailing blank lines that label_draw skips. it also
// leaves the first FONT_FULL_WIDTH line unscaled, while label_draw scales every
// line by FONT_FULL_WIDTH_SCALE.
//
// a fixed-width @R image or a missing glyph in a proportional font can make the
// measured width differ from the drawn width. this shifts centered and
// right-aligned lines
int label_measure(Vector *box, Label *label);
// measure all text for this ID using the language font. round width and height
// up. either output can be null. return the result of label_measure, or -1
// without writing either output if the text is missing
int text_measure(int *width, int *height, unsigned int id);

// apply effect, which must have a tween, to the sprite of a character. index
// counts from 1. it returns 0 for a character to hold back
int label_effect_apply(LabelEffect *effect, unsigned int index, Sprite *sprite);
// finish any active text reveal and show the whole current page
void label_effect_finish(Label *label);
// a press finishes an active reveal or advances a cut page. both return 0. at
// the end return 1 and close the message strip and window (ui/message_window.h)
// unless mode is TEXT_BOX_TYPED. a closing window closes immediately and
// resumes play only if release is set
int label_advance(Label *label, int release, unsigned short mode);
void label_color_reset(void); // to white

// set action_button_images, and the images that ui/technique_list.cpp draws for
// the same actions, from the player's button bindings
void action_buttons_refresh(void);
// the action that the letter of an @A code names. X Y B A W R G, in either
// case, are 0 to 6. any other character gives ACTIONS
unsigned char action_letter_number(unsigned char letter);

inline void label_place_set(LabelPlace *place, int x, int y, int order)
{
    place->x = x;
    place->y = y;
    place->order = order;
}

// set label up to draw text's first LABEL_PAGE_LINES lines from their top left
// at (x, y). it has a more sign, no effect, and a mode of TEXT_BOX_MESSAGE
inline void label_init(Label *label, const char *text, int x, int y,
                       unsigned short order, int font)
{
    label->text = text;
    label->font = font;
    label_place_set(&label->place, x, y, order);
    label->alpha = 1.0F;
    label->shade = 1.0F;
    label->scale_x = 1.0F;
    label->scale_y = 1.0F;
    label->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label->spacing = 0;
    label->line_gap = 0;
    label->unk_24 = 0;
    label->cut = 0;
    label->revealing = 0;
    label->fades = 0;
    label->fade_span = LABEL_FADE_SPAN;
    label->first_line = 0;
    label->page_end = LABEL_PAGE_LINES;
    label->fade_top = 0;
    label->fade_bottom = 0;
    label->line_limit = LABEL_PAGE_LINES;
    label->mode = 0;
    label->more = 1;
    label->effect.tween = 0;
    label->effect.steps = 0;
    label->effect.wait = 0;
    label->effect.shown = LABEL_ALL_SHOWN;
}

// @hack spelling: label_init_alpha_first sets alpha, shade and the scales
// before font and place. callers could use label_init
inline void label_init_alpha_first(Label *label, const char *text, int x, int y,
                                   unsigned short order, int font)
{
    label->text = text;
    label->alpha = 1.0F;
    label->shade = 1.0F;
    label->scale_x = 1.0F;
    label->scale_y = 1.0F;
    label->font = font;
    label_place_set(&label->place, x, y, order);
    label->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label->spacing = 0;
    label->line_gap = 0;
    label->unk_24 = 0;
    label->cut = 0;
    label->revealing = 0;
    label->fades = 0;
    label->fade_span = LABEL_FADE_SPAN;
    label->first_line = 0;
    label->page_end = LABEL_PAGE_LINES;
    label->fade_top = 0;
    label->fade_bottom = 0;
    label->line_limit = LABEL_PAGE_LINES;
    label->mode = 0;
    label->more = 1;
    label->effect.tween = 0;
    label->effect.steps = 0;
    label->effect.wait = 0;
    label->effect.shown = LABEL_ALL_SHOWN;
}

#endif
