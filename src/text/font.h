// glyph images and metrics for labels (ui/label.h)
#ifndef TEXT_FONT_H
#define TEXT_FONT_H

#define FONTS 3
// Japanese labels use two-byte characters. text_full_width_copy converts
// the text before the label scales both glyphs and metrics
#define FONT_FULL_WIDTH 1
#define FONT_FULL_WIDTH_SCALE 1.375F
#define FONT_OTHER 2 // all other languages
// only text boxes scale this font down to 85%. other labels treat it
// as FONT_OTHER
#define FONT_OTHER_SMALL 0
// the kinds of font. a font's kind needn't be its index in fonts
#define FONT_KINDS 3

// look up the first character in text. write its image number to *number
// and return 1. the single-byte fonts succeed even if image_find can't
// find the image. FONT_FULL_WIDTH returns 0 for a missing glyph or image.
//
// call font_map_load before reading FONT_FULL_WIDTH. each read selects a
// rectangle in a shared image, so queue the sprite before the next read
typedef int (*FontRead)(int *number, const char *text);
// right shift of this character and the rest of the line, in unscaled pixels
typedef short (*FontKerning)(const char *text);

// by kind
extern FontRead font_char_readers[FONT_KINDS];
extern FontKerning font_kernings[FONT_KINDS]; // all null

// how the fonts of a kind read a character. kerning can be null
struct FontReader {
    FontRead read;
    FontKerning kerning;

    FontReader(int kind)
        : read(font_char_readers[kind]), kerning(font_kernings[kind])
    {
    }
};

// the sizes are in pixels before any scale
struct Font {
    int unk_0; // set from the game's data. nothing reads it
    int fixed_width; // nonzero where every character is char_width wide
    // width of spaces, missing glyphs and all fixed-width characters
    unsigned short char_width;
    unsigned short char_height; // the height of a line
    unsigned short char_bytes; // the bytes of a character in a text
    FontReader reader;
};
extern Font fonts[FONTS];

// call from a task. the first call waits for the full-width font map.
// a full read queue leaves the map empty and prevents retries. the next
// full-width lookup then dereferences a null pointer
void font_map_load(void);

// return a field of fonts[font], or 0 for a font of FONTS or more. font must
// not be negative
unsigned short font_char_height(int font);
inline unsigned short font_char_width(int font)
{
    if (font >= FONTS) {
        return 0;
    }
    return fonts[font].char_width;
}
inline unsigned short font_char_bytes(int font)
{
    if (font >= FONTS) {
        return 0;
    }
    return fonts[font].char_bytes;
}
inline int font_is_fixed_width(int font)
{
    if (font >= FONTS) {
        return 0;
    }
    return fonts[font].fixed_width;
}

// convert the source text for FONT_FULL_WIDTH. bytes 0x20 through 0x7f
// expand to two-byte characters outside @ codes. preserve complete @ codes
// (ui/label.h), two-byte characters and control bytes. return 1.
//
// the destination holds size bytes, at least 2. truncation can split a
// character. truncating an @ code can put the terminator one byte past
// the buffer
int text_full_width_copy(char *to, const char *from, int size);

#endif
