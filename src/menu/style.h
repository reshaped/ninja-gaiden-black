// shared menu drawing values: fonts, highlight colour, stretched image size
// and prompts
#ifndef MENU_STYLE_H
#define MENU_STYLE_H

#include "math/vector.h"

// the menus' font: FONT_FULL_WIDTH in Japanese, and FONT_OTHER in any other
// language. a screen sets it as it opens
extern int menu_font;
extern int menu_caption_font; // the same, for the options' captions
// the highlight's colour, 0 to 255 a channel. to fade it, set a copy's alpha
extern Vector menu_base_color;

// the side of an image that a screen stretches to its size, in pixels
#define STRETCHED_IMAGE_SIZE 256.0F

// the prompts for the row under the cursor
#define PICK_PROMPT_TEXT_ID 0x39 // for a row that can be picked
#define NO_PICK_PROMPT_TEXT_ID 0x38 // for one that can't

#endif
