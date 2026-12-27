// labels drawn and measured. label_draw lays a page out in a first pass, as
// label_measure does, and draws it in a second

#include <math.h>
#include <string.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/quad.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/number.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "ui/label/text.inc"
#include "ui/label/values.inc"

// the buffer for a text of FONT_FULL_WIDTH, in bytes
#define WIDE_TEXT_SIZE 0x1000
#define BUTTON_WIDTH 21.0F // a button's image, in pixels at a scale of 1
#define PAIR_IMAGES 3 // a pair's two buttons, and the plus between them
#define CODE_R_IMAGE 0x8f // @R1's, the first of four

#define LABEL_SPRITE_QUEUE()                                                   \
    if (tween)                                                                 \
        visible = label_effect_apply(&label->effect, characters, &sprite);     \
    if (visible) {                                                             \
        if (label->fades)                                                      \
            sprite.alpha *= range_fade(sprite.y, label->fade_top,              \
                                       label->fade_bottom, label->fade_span);  \
        if (sprite.alpha > 0.05F)                                              \
            sprite_queue(&sprite);                                             \
    }

// draw the more sign where label's mode puts it, and step its pulse
void label_more_sign_draw(Label *label);

// in pixels, as a sprite draws it at a scale of 1
static inline int image_screen_width(Image *image)
{
    return (int)((image->u1 - image->u0) * image->width * sprite_width_scale);
}

// @hack spelling: language_font is a helper with one use. its caller can choose
// with language != LANGUAGE_JAPANESE ? FONT_OTHER : FONT_FULL_WIDTH
static inline int language_font(void)
{
    int font = FONT_FULL_WIDTH;
    if (language != LANGUAGE_JAPANESE) {
        font = FONT_OTHER;
    }
    return font;
}

// the red, green, blue and alpha of each @C code, 0 to 255
float label_code_colors[10][4] = {
#include "ui/label/label_code_colors.inc"
};

Vector label_color = {
#include "ui/label/label_color.inc"
};

// the images of @B1 to @B9. nothing reads [0]
int label_button_images[10] = {
#include "ui/label/label_button_images.inc"
};

int action_button_images[ACTIONS] = {
#include "ui/label/action_button_images.inc"
};

float sprite_width_scale = SPRITE_WIDTH_SCALE_INITIAL;

int label_more_sign_steps = 0;

unsigned char text_language = 0;

#define BUTTON_PLUS_IMAGE 13 // @B+'s

int label_draw(Label *label)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(label->place.x);
#endif
    TextBoxTween *tween = label->effect.tween;
    short starts[LABEL_ALL_LINES] = {0};
    char wide[WIDE_TEXT_SIZE];
    unsigned short widths[LABEL_ALL_LINES];
    float wide_scale = 1.0F;
    int font = label->font;
    bool none = !label->text || font >= FONTS;
    if (none) {
        return -1;
    }
    unsigned short line = 0;
    // the characters before this one. the first takes no kerning. the first
    // pass counts those of the lines above the page too
    unsigned short position = 0;
    const char *page = label->text;
    int wait = label->effect.wait;
    float scale_y = label->scale_y;
    float size = 1.0F;
    float scale_x = label->scale_x;
    memset(widths, 0, sizeof(widths));
    unsigned short characters = 0;
    // @hack redundant: widest, which only its own updates read
    unsigned short widest = 0;
    unsigned short char_width =
        FLOAT_WORD(font_char_width(label->font) * sprite_width_scale);
    unsigned short char_height = font_char_height(label->font);
    unsigned short bytes = font_char_bytes(label->font);
    int fixed = font_is_fixed_width(label->font);
    float height = char_height;
    unsigned short line_height = FLOAT_WORD(height * scale_y);
    unsigned short total_height = line_height;
    unsigned short spacing = FLOAT_WORD(label->spacing * sprite_width_scale);
    // @hack spelling: start_color copies label_color before packing.
    // color_pack(&label_color.x) needs no copy
    Vector start_color;
    vector_copy(&start_color, &label_color);
    unsigned int color = color_pack(&start_color.x);
    label->cut = 0;
    if (label->font == FONT_FULL_WIDTH) {
        text_full_width_copy(wide, page, WIDE_TEXT_SIZE);
        page = wide;
        wide_scale = FONT_FULL_WIDTH_SCALE;
        char_width = float_to_int(char_width * wide_scale);
        line_height = float_to_int(
            (unsigned short)float_to_int(height * wide_scale) * scale_y);
        total_height = line_height;
    }
    if (label->first_line) {
        const char *scan = page;
        while (*scan) {
            if (*scan == '\n') {
                line++;
                if (line >= label->first_line) {
                    scan++;
                    break;
                }
            }
            scan++;
            position++;
        }
        line = 0;
        page = scan;
    }
    const char *scan = page;
    int lines = 0;
    int trailing = 0; // the empty lines at the page's end
    for (; *scan; scan++) {
        if (*scan == '\n') {
            lines++;
            // @hack redundant: the loop tests lines against both
            // LABEL_ALL_LINES and line_limit. line_limit never exceeds
            // LABEL_ALL_LINES, so testing line_limit covers both
            if (lines >= LABEL_ALL_LINES || lines >= label->line_limit) {
                break;
            }
            trailing++;
        } else {
            trailing = 0;
        }
    }
    Sprite sprite;
    // the first pass, which measures each line to place its start
    for (const char *at = page; *at; at++, position++) {
        char c = *at;
        if (c == '@') {
            switch (*++at) {
            case '+':
                widths[line] += (int)((*++at - '0') * sprite_width_scale);
                break;
            case '-':
                widths[line] -= (int)((*++at - '0') * sprite_width_scale);
                break;
            case 'B':
            case 'b':
                c = *++at;
                switch (c) {
                case '+':
                case 'A':
                case 'B':
                case 'L':
                case 'R':
                case 'X':
                case 'Y':
                case 'a':
                case 'b':
                case 'l':
                case 'r':
                case 'x':
                case 'y':
                    widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    break;
                default:
                    if (c >= '1' && c <= '9') {
                        widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    }
                    break;
                }
                break;
            case 'A':
            case 'a': {
                unsigned char letter = *++at;
                action_buttons_refresh();
                unsigned char action = action_letter_number(letter);
                if (action < ACTIONS &&
                    action_button_images[action] != ACTION_BUTTONS_X_A) {
                    if (action_button_images[action] >= 0) {
                        widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    } else {
                        widths[line] += float_to_int(
                            scale_x * (PAIR_IMAGES * BUTTON_WIDTH));
                    }
                }
                break;
            }
            case 'C':
            case 'c':
                at++;
                break;
            case 'R':
            case 'r':
                c = *++at;
                if (c >= '1' && c <= '4') {
                    sprite.image = CODE_R_IMAGE + (c - '1');
                    Image *image = image_find(sprite.image);
                    if (image) {
                        widths[line] +=
                            (int)(image_screen_width(image) * scale_x) +
                            spacing;
                    }
                }
                break;
            case 'S':
            case 's':
                c = *++at;
                if (c >= '0' && c <= '9') {
                    float whole = c - '0';
                    at += 2;
                    c = *at;
                    if (c >= '0' && c <= '9') {
                        size = (c - '0') * 0.1F + whole;
                    }
                }
                scale_x = label->scale_x * size;
                break;
            case 'W':
            case 'w':
                at += 3;
                break;
            }
        } else if (c == '\n') {
            widths[line] -= spacing;
            starts[line] = label->place.x;
            switch (ANCHOR_ACROSS(label->anchor)) {
            case ANCHOR_MIDDLE:
                starts[line] = label->place.x - widths[line] / 2;
                break;
            case ANCHOR_END:
                starts[line] = label->place.x - widths[line];
                break;
            }
            if (widest < widths[line]) {
                widest = widths[line];
            }
            line++;
            if (line >= LABEL_ALL_LINES) {
                return -1;
            }
            if (line >= label->line_limit) {
                break;
            }
            total_height += label->line_gap + line_height;
        } else if (c != ' ') {
            if (fixed) {
                widths[line] += (int)(char_width * scale_x);
            } else {
                int read;
                int number;
                // @hack redundant: here and at each read and kerning below,
                // the font tested against FONTS, which the function's first
                // test rules out
                if (label->font >= FONTS) {
                    number = 0;
                } else if (fonts[label->font].reader.read(&read, at)) {
                    number = read;
                } else {
                    number = -1;
                }
                sprite.image = number;
                Image *image = image_find(number);
                if (!image) {
                    continue;
                }
                widths[line] += (int)(image_screen_width(image) * scale_x);
            }
            widths[line] += spacing;
            if (position > 0) {
                unsigned short &width = widths[line];
                short kerning;
                if (label->font < FONTS && fonts[label->font].reader.kerning) {
                    kerning = (int)(fonts[label->font].reader.kerning(at) *
                                    sprite_width_scale);
                } else {
                    kerning = 0;
                }
                width += (int)(kerning * scale_x);
            }
            if (bytes > 1) {
                at += bytes - 1;
            }
        } else {
            widths[line] += (int)(char_width * scale_x) + spacing;
        }
    }
    total_height -= (label->line_gap + line_height) * trailing;
    if (widths[line] > 0) {
        widths[line] -= spacing;
        starts[line] = label->place.x;
        switch (ANCHOR_ACROSS(label->anchor)) {
        case ANCHOR_MIDDLE:
            starts[line] = label->place.x - widths[line] / 2;
            break;
        case ANCHOR_END:
            starts[line] = label->place.x - widths[line];
            break;
        }
        if (widest < widths[line]) {
            widest = widths[line];
        }
    }
    // @hack type: x and y are unsigned. a sprite's short serves
    unsigned short x = starts[0];
    unsigned short y = label->place.y;
    switch (ANCHOR_DOWN(label->anchor)) {
    case ANCHOR_MIDDLE:
        y -= total_height / 2;
        break;
    case ANCHOR_END:
        y -= total_height;
        break;
    }
    // action_row.y always equals y
    struct ActionRow {
        unsigned short y;
    } action_row = {y};
    line = 0;
    position = 0;
    // @bug logic: the second pass resets scale_x but leaves size. whatever
    // comes before the first @S on a page is measured at size 1 but drawn at
    // the size of the last @S on that page
    scale_x = label->scale_x;
    // @bug uninitialized: visible starts unset. @A with ACTION_BUTTONS_X_A and
    // @B with no button leave it unchanged. if nonzero, @A draws X and A while
    // @B draws sprite.image again
    int visible;
    // the second pass. it stops at the first character of the font that the
    // effect holds back, but goes on past a button or an image
    for (const char *at = page; *at; at++, position++) {
        char c = *at;
        if (c == '@') {
            switch (*++at) {
            case '+':
                x += (int)((*++at - '0') * sprite_width_scale);
                break;
            case '-':
                x -= (int)((*++at - '0') * sprite_width_scale);
                break;
            case 'B':
            case 'b':
                c = *++at;
                switch (c) {
                case 'A':
                case 'a':
                    sprite.image = BUTTON_A_IMAGE;
                    visible = 1;
                    break;
                case 'B':
                case 'b':
                    sprite.image = BUTTON_B_IMAGE;
                    visible = 1;
                    break;
                case 'X':
                case 'x':
                    sprite.image = BUTTON_X_IMAGE;
                    visible = 1;
                    break;
                case 'Y':
                case 'y':
                    sprite.image = BUTTON_Y_IMAGE;
                    visible = 1;
                    break;
                case 'L':
                case 'l':
                    sprite.image = BUTTON_L_IMAGE;
                    visible = 1;
                    break;
                case 'R':
                case 'r':
                    sprite.image = BUTTON_R_IMAGE;
                    visible = 1;
                    break;
                case '+':
                    sprite.image = BUTTON_PLUS_IMAGE;
                    visible = 1;
                    break;
                default:
                    if (c >= '1' && c <= '9') {
                        sprite.image = label_button_images[c - '0'];
                        visible = 1;
                    }
                    break;
                }
                // @hack redundant: sizeof(Sprite) joins visible in the test,
                // though visible alone decides it
                if (visible && sizeof(Sprite)) {
                    label->effect.wait = wait;
                    scale_x = label->scale_x * size;
                    sprite_init(&sprite, sprite.image, x, y,
                                label->place.order);
                    sprite.shade = label->shade;
                    sprite.alpha = label->alpha;
                    sprite.scale_x = scale_x;
                    sprite.scale_y = label->scale_y * size;
                    sprite.color = color;
                    // @hack redundant: here, at @R and for a character,
                    // the anchor set again as sprite_init sets it
                    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
                    characters++;
                    LABEL_SPRITE_QUEUE();
                    x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                }
                break;
            case 'A':
            case 'a': {
                unsigned char letter = *++at;
                action_buttons_refresh();
                unsigned char action = action_letter_number(letter);
                int number;
                if (action >= ACTIONS) {
                    number = ACTION_BUTTONS_X_A;
                } else {
                    number = action_button_images[action];
                    // @bug logic: ACTION_BUTTONS_X_A also stands for an unknown
                    // letter. the first pass gives neither any width. this pass
                    // draws the pair for both and moves x past it, but only if
                    // visible was already set
                    if (number != ACTION_BUTTONS_X_A) {
                        visible = 1;
                    }
                }
                if (visible) {
                    label->effect.wait = wait;
                    scale_x = label->scale_x * size;
                    float height_scale = label->scale_y * size;
                    sprite.x = x;
                    sprite.order = label->place.order;
                    sprite.angle = 0.0F;
                    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
                    float shade = label->shade;
                    if (number == ACTION_BUTTONS_X_A) {
                        if (action_row.y) {
                            sprite.shade = shade;
                        } else {
                            sprite.shade = shade;
                        }
                        float alpha;
                        if (visible) {
                            alpha = label->alpha;
                        } else {
                            alpha = label->alpha;
                        }
                        sprite.flip_x = SPRITE_UNFLIPPED;
                        sprite.flip_y = SPRITE_UNFLIPPED;
                        sprite.blend = QUAD_BLEND_ALPHA;
                        sprite.scale_x = scale_x;
                        sprite.scale_y = height_scale;
                        sprite.color = color;
                        sprite.y = action_row.y;
                        sprite.image = BUTTON_X_IMAGE;
                        sprite.alpha = alpha;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                        if (tween && label->effect.shown < characters) {
                            break;
                        }
                        sprite.x = x;
                        sprite.image = PAIR_PLUS_IMAGE;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                        if (tween && label->effect.shown < characters) {
                            break;
                        }
                        sprite.x = x;
                        sprite.image = BUTTON_A_IMAGE;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                    } else if (number == ACTION_BUTTONS_Y_B) {
                        if (action_row.y) {
                            sprite.shade = shade;
                        } else {
                            sprite.shade = shade;
                        }
                        float alpha;
                        if (visible) {
                            alpha = label->alpha;
                        } else {
                            alpha = label->alpha;
                        }
                        sprite.flip_x = SPRITE_UNFLIPPED;
                        sprite.flip_y = SPRITE_UNFLIPPED;
                        sprite.blend = QUAD_BLEND_ALPHA;
                        sprite.scale_x = scale_x;
                        sprite.scale_y = height_scale;
                        sprite.color = color;
                        sprite.y = action_row.y;
                        sprite.image = BUTTON_Y_IMAGE;
                        sprite.alpha = alpha;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                        if (tween && label->effect.shown < characters) {
                            break;
                        }
                        sprite.x = x;
                        sprite.image = PAIR_PLUS_IMAGE;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                        if (tween && label->effect.shown < characters) {
                            break;
                        }
                        sprite.x = x;
                        sprite.image = BUTTON_B_IMAGE;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                    } else {
                        sprite.image = number;
                        if (action_row.y) {
                            sprite.shade = shade;
                        } else {
                            sprite.shade = shade;
                        }
                        sprite.flip_x = SPRITE_UNFLIPPED;
                        sprite.flip_y = SPRITE_UNFLIPPED;
                        sprite.blend = QUAD_BLEND_ALPHA;
                        sprite.scale_x = scale_x;
                        sprite.scale_y = height_scale;
                        sprite.color = color;
                        sprite.y = action_row.y;
                        sprite.alpha = label->alpha;
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        x += float_to_int(scale_x * BUTTON_WIDTH) + spacing;
                    }
                }
                break;
            }
            case 'C':
            case 'c':
                c = *++at;
                if (c >= '0' && c <= '9') {
                    color = color_pack(label_code_colors[c - '0']);
                }
                break;
            case 'S':
            case 's':
                c = *++at;
                if (c >= '0' && c <= '9') {
                    float whole = c - '0';
                    at += 2;
                    c = *at;
                    if (c >= '0' && c <= '9') {
                        size = (c - '0') * 0.1F + whole;
                    }
                }
                break;
            case 'R':
            case 'r':
                c = *++at;
                if (c >= '1' && c <= '4') {
                    int number = CODE_R_IMAGE + (c - '1');
                    sprite.image = number;
                    visible = 1;
                    Image *image = image_find(number);
                    // @hack redundant: image is tested with visible, set just
                    // above, and sizeof(Sprite), though image alone decides it
                    if (image && visible && sizeof(Sprite)) {
                        label->effect.wait = wait;
                        scale_x = label->scale_x * size;
                        sprite_init(&sprite, number, x, y, label->place.order);
                        sprite.shade = label->shade;
                        sprite.alpha = label->alpha;
                        sprite.scale_x = scale_x;
                        sprite.scale_y = label->scale_y * size;
                        sprite.color = color;
                        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
                        characters++;
                        LABEL_SPRITE_QUEUE();
                        // @bug logic: fixed-width fonts draw the image at
                        // char_width but measure its actual width. this shifts
                        // centered and right-aligned lines
                        if (fixed) {
                            x += (int)(char_width * scale_x);
                        } else {
                            x += (int)(image_screen_width(image) * scale_x);
                        }
                        x += spacing;
                    }
                }
                break;
            case 'W':
            case 'w': {
                int steps = 0;
                int sign = *++at == '-' ? -1 : 1;
                c = *++at;
                if (c >= '0' && c <= '9') {
                    steps += c - '0';
                    c = *++at;
                    if (c >= '0' && c <= '9') {
                        steps = steps * 10 + c - '0';
                    }
                    wait = sign * steps;
                }
                break;
            }
            }
        } else if (c == '\n') {
            line++;
            if (line >= label->line_limit) {
                label->cut = 1;
                if (label->more) {
                    label_more_sign_draw(label);
                }
                break;
            }
            x = starts[line];
            y += label->line_gap + line_height;
            if (y) {
                action_row.y = y;
            } else {
                action_row.y = y;
            }
        } else if (c != ' ') {
            int number;
            {
                int read;
                if (label->font >= FONTS) {
                    number = 0;
                } else if (fonts[label->font].reader.read(&read, at)) {
                    number = read;
                } else {
                    number = -1;
                }
            }
            sprite.image = number;
            Image *image = image_find(number);
            // @bug logic: a missing image in a proportional font takes
            // char_width here and zero width during measurement. this shifts
            // centered and right-aligned lines
            if (!image) {
                if (bytes > 1) {
                    at += bytes - 1;
                }
                x += float_to_int(char_width * scale_x);
                continue;
            }
            if (position > 0) {
                short kerning;
                if (label->font < FONTS && fonts[label->font].reader.kerning) {
                    kerning = (int)(fonts[label->font].reader.kerning(at) *
                                    sprite_width_scale);
                } else {
                    kerning = 0;
                }
                x += (int)(kerning * scale_x);
            }
            label->effect.wait = wait;
            scale_x = label->scale_x * size;
            sprite_init(&sprite, sprite.image, x, y, label->place.order);
            sprite.shade = label->shade;
            sprite.alpha = label->alpha;
            sprite.scale_x = scale_x * wide_scale;
            sprite.scale_y = label->scale_y * size * wide_scale;
            sprite.color = color;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            characters++;
            visible = 1;
            LABEL_SPRITE_QUEUE();
            if (fixed) {
                x += (int)(char_width * scale_x);
            } else {
                x += (int)(image_screen_width(image) * scale_x);
            }
            x += spacing;
            if (bytes > 1) {
                at += bytes - 1;
            }
            if (tween && label->effect.shown < characters) {
                break;
            }
        } else {
            x += (int)(char_width * scale_x) + spacing;
        }
    }
    if (tween) {
        int last = tween->steps + label->effect.wait;
        label->effect.steps++;
        if (label->effect.steps > last && label->revealing) {
            label->effect.steps = 0;
            label->effect.shown = LABEL_ALL_SHOWN;
            label->revealing = 0;
        }
    }
    return line;
}

int label_measure(Vector *box, Label *label)
{
    char wide[WIDE_TEXT_SIZE];
    unsigned short widths[LABEL_ALL_LINES];
    const char *page = label->text;
    bool none = !page || label->font >= FONTS;
    if (none) {
        return -1;
    }
    unsigned short line = 0;
    unsigned short position = 0;
    float size = 1.0F;
    float scale_x = label->scale_x;
    float scale_y = label->scale_y;
    memset(widths, 0, sizeof(widths));
    unsigned short widest = 0;
    unsigned short char_width =
        FLOAT_WORD(font_char_width(label->font) * sprite_width_scale);
    unsigned short char_height = font_char_height(label->font);
    unsigned short bytes = font_char_bytes(label->font);
    int fixed = font_is_fixed_width(label->font);
    float height = char_height;
    unsigned short line_height = FLOAT_WORD(height * scale_y);
    unsigned short total_height = line_height;
    unsigned short spacing = FLOAT_WORD(label->spacing * sprite_width_scale);
    label->cut = 0;
    if (label->font == FONT_FULL_WIDTH) {
        text_full_width_copy(wide, page, WIDE_TEXT_SIZE);
        page = wide;
        char_width = float_to_int(char_width * FONT_FULL_WIDTH_SCALE);
        // @bug logic: line_height is scaled here, but total_height already
        // holds the first line unscaled. label_draw scales both
        line_height = float_to_int(
            (unsigned short)float_to_int(height * FONT_FULL_WIDTH_SCALE) *
            scale_y);
    }
    if (label->first_line) {
        while (*page) {
            if (*page == '\n') {
                line++;
                if (line >= label->first_line) {
                    page++;
                    break;
                }
            }
            page++;
            position++;
        }
        line = 0;
    }
    for (const char *at = page; *at; at++, position++) {
        char c = *at;
        if (c == '@') {
            switch (*++at) {
            case '+':
                widths[line] += (int)((*++at - '0') * sprite_width_scale);
                break;
            case '-':
                widths[line] -= (int)((*++at - '0') * sprite_width_scale);
                break;
            case 'B':
            case 'b':
                c = *++at;
                switch (c) {
                case '+':
                case 'A':
                case 'B':
                case 'L':
                case 'R':
                case 'X':
                case 'Y':
                case 'a':
                case 'b':
                case 'l':
                case 'r':
                case 'x':
                case 'y':
                    widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    break;
                default:
                    if (c >= '1' && c <= '9') {
                        widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    }
                    break;
                }
                break;
            case 'A':
            case 'a': {
                unsigned char letter = *++at;
                action_buttons_refresh();
                unsigned char action = action_letter_number(letter);
                if (action < ACTIONS &&
                    action_button_images[action] != ACTION_BUTTONS_X_A) {
                    if (action_button_images[action] >= 0) {
                        widths[line] += float_to_int(scale_x * BUTTON_WIDTH);
                    } else {
                        widths[line] += float_to_int(
                            scale_x * (PAIR_IMAGES * BUTTON_WIDTH));
                    }
                }
                break;
            }
            case 'C':
            case 'c':
                at++;
                break;
            case 'R':
            case 'r':
                c = *++at;
                if (c >= '1' && c <= '4') {
                    Image *image = image_find(CODE_R_IMAGE + (c - '1'));
                    if (image) {
                        widths[line] +=
                            (int)(image_screen_width(image) * scale_x) +
                            spacing;
                    }
                }
                break;
            case 'S':
            case 's':
                c = *++at;
                if (c >= '0' && c <= '9') {
                    float whole = c - '0';
                    at += 2;
                    c = *at;
                    if (c >= '0' && c <= '9') {
                        size = (c - '0') * 0.1F + whole;
                    }
                }
                scale_x = label->scale_x * size;
                break;
            case 'W':
            case 'w':
                at += 3;
                break;
            }
        } else if (c == '\n') {
            widths[line] -= spacing;
            if (widest < widths[line]) {
                widest = widths[line];
            }
            line++;
            if (line >= LABEL_ALL_LINES) {
                return -1;
            }
            if (line >= label->line_limit) {
                break;
            }
            total_height += label->line_gap + line_height;
        } else if (c != ' ') {
            if (fixed) {
                widths[line] += (int)(char_width * scale_x);
            } else {
                int read;
                int number;
                // @hack redundant: here and at the kerning below, the font
                // tested against FONTS, which the function's first test
                // rules out
                if (label->font >= FONTS) {
                    number = 0;
                } else if (fonts[label->font].reader.read(&read, at)) {
                    number = read;
                } else {
                    number = -1;
                }
                Image *image = image_find(number);
                if (!image) {
                    continue;
                }
                widths[line] += (int)(image_screen_width(image) * scale_x);
            }
            widths[line] += spacing;
            if (position > 0) {
                unsigned short &width = widths[line];
                short kerning;
                if (label->font < FONTS && fonts[label->font].reader.kerning) {
                    kerning = (int)(fonts[label->font].reader.kerning(at) *
                                    sprite_width_scale);
                } else {
                    kerning = 0;
                }
                width += (int)(kerning * scale_x);
            }
            if (bytes > 1) {
                at += bytes - 1;
            }
        } else {
            widths[line] += (int)(char_width * scale_x) + spacing;
        }
    }
    // @bug logic: total_height counts the empty lines at the page's end, which
    // label_draw leaves out
    if (widths[line] > 0) {
        widths[line] -= spacing;
        if (widest < widths[line]) {
            widest = widths[line];
        }
    }
    box->x = label->place.x;
    box->y = label->place.y;
#ifdef NGB_ARM64
    box->z = ngb::KeptShape::shown(widest);
#else
    box->z = widest;
#endif
    box->w = total_height;
    return line + 1;
}

// the more sign's bottom right corner, in pixels
#define MORE_SIGN_TYPED_X 0x1bf // for TEXT_BOX_TYPED
#define MORE_SIGN_TYPED_Y 0x175
#define MORE_SIGN_X 0x292
#define MORE_SIGN_Y 0x1b2

#define MORE_SIGN_ORDER 0x1e0
#define MORE_SIGN_SCALE 0.9F
#define MORE_SIGN_WINDOW_TEXT_ID 0x4a
#define MORE_SIGN_PULSE_STEPS 120 // from its brightest, and back
#define MORE_SIGN_FAINTEST 50 // its lowest alpha, of 255

void label_more_sign_draw(Label *label)
{
    Label sign;
    Vector box;
    float alpha = pulse(++label_more_sign_steps, 255, MORE_SIGN_FAINTEST,
                        MORE_SIGN_PULSE_STEPS / 2) *
                  (1.0F / 255.0F);
    const char *text = MORE_SIGN_TEXT;
    int font = language_font();
    short x;
    short y;
    if (label->mode == TEXT_BOX_TYPED) {
        x = MORE_SIGN_TYPED_X;
        y = MORE_SIGN_TYPED_Y;
    } else {
        x = MORE_SIGN_X;
        y = MORE_SIGN_Y;
    }
    if (label->mode == TEXT_BOX_WINDOW) {
        // @bug logic: language is passed where text_for takes a TEXT_ value.
        // LANGUAGE_JAPANESE gets the TEXT_OTHER text, and LANGUAGE_ENGLISH the
        // TEXT_JAPANESE one. any other gets none, and the sign doesn't show
        text = text_for(MORE_SIGN_WINDOW_TEXT_ID, language);
        font = FONT_OTHER;
    }
    label_init(&sign, text, x, y, MORE_SIGN_ORDER, font);
    sign.scale_x = sign.scale_y = MORE_SIGN_SCALE;
    sign.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label_measure(&box, &sign);
    int half_width = float_to_int(ceil(box.z * 0.5F));
    int half_height = float_to_int(ceil(box.w * 0.5F));
    x -= half_width;
    y -= half_height;
    // @bug logic: the sign is drawn in FONT_OTHER, but in LANGUAGE_JAPANESE,
    // outside TEXT_BOX_WINDOW, it was measured in FONT_FULL_WIDTH. its bottom
    // right corner is then off its place
    label_init(&sign, text, x, y, MORE_SIGN_ORDER, FONT_OTHER);
    sign.scale_x = sign.scale_y = MORE_SIGN_SCALE;
    sign.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sign.alpha = alpha;
    label_draw(&sign);
}
