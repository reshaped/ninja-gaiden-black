// the fonts and how each finds the image for a character. the font map lists
// the images for two-byte characters

#include "file/pack.h"
#ifdef NGB_ARM64
#include "text_bindings.h"
#endif
#include "file/read.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/image_bank.h"
#include "text/font_map/values.inc"

#define FONT_MAP_FILE 0x7b5
#define FONT_MAP_BYTES 0x4000

// kind 0 has no assigned font and uses the same reader as FONT_KIND_BYTE
#define FONT_KIND_WIDE 1
#define FONT_KIND_BYTE 2

// one character per cell. FONT_MAP_CELLS_ACROSS counts cells per row. cell
// dimensions are in texels
#define FONT_MAP_CELLS_ACROSS 16
#define FONT_MAP_CELL_SIDE 16.0F
// left and top offsets of the character rectangle within its cell, and how much
// shorter the rectangle is than the cell, all in texels
#define FONT_MAP_IMAGE_LEFT 0.5F
#define FONT_MAP_IMAGE_TOP 1.5F
#define FONT_MAP_IMAGE_SHORT 0.5F

// the last entry of font_byte_images, one past every byte
#define FONT_BYTE_LAST 256

// a byte from this one up leads a two-byte character
#define LEAD_BYTE_FIRST 0x80

// code lengths exclude the leading @ (ui/label.h). @C1 counts as 2 bytes and
// @S1.5 as 4
#define CODE_SHORT_BYTES 2
#define CODE_LONG_BYTES 4

// an entry of the font map's pack: the offsets, from the entry's start, of
// font_map_lists, font_map_images and what unread_8d443c points at
struct FontMapEntry {
    int lists;
    int images;
    int unk_8;
};
struct FontMapUnused {
    ~FontMapUnused()
    {
    }
};
// by the look of the values, two letters, each written twice, and the spacing
// between them
struct FontKerningPair {
    char first[2];
    char second[2];
    short spacing;
};

extern unsigned short *font_map_images;
int font_map_relocate(Pack *map);
int font_read_byte(int *number, const char *text);
int font_read_wide(int *number, const char *text);

// write the image number for this list to *number. return the loaded image or
// null
static inline Image *font_map_list_image(int *number, int list)
{
    *number = font_map_images[list];
    return image_find(*number);
}
// select the image rectangle for a cell in row order. return 1 on success or 0
// for a null image
static inline int image_cell_set(Image *image, int cell)
{
    if (!image) {
        return 0;
    }
    float texel_u = 1.0F / image->width;
    float cell_u = texel_u * FONT_MAP_CELL_SIDE;
    float texel_v = 1.0F / image->height;
    float cell_v = texel_v * FONT_MAP_CELL_SIDE;
    image->u0 =
        cell % FONT_MAP_CELLS_ACROSS * cell_u + texel_u * FONT_MAP_IMAGE_LEFT;
    image->v0 =
        cell / FONT_MAP_CELLS_ACROSS * cell_v + texel_v * FONT_MAP_IMAGE_TOP;
    image->u1 = image->u0 + cell_u;
    image->v1 = image->v0 + cell_v - texel_v * FONT_MAP_IMAGE_SHORT;
    return 1;
}

// nothing reads it
FontKerningPair font_kerning_pairs[86] = {
#include "text/font_map/font_kerning_pairs.inc"
};

int font_byte_images[FONT_BYTE_LAST + 1] = {
#include "text/font_map/font_byte_images.inc"
};

FontRead font_char_readers[FONT_KINDS] = {
#include "text/font_map/font_char_readers.inc"
};

// the two-byte character of each byte. those of control bytes aren't used
char full_width_chars[LEAD_BYTE_FIRST][2] = {
#include "text/font_map/full_width_chars.inc"
};

FontMapUnused font_map_unused; // only its empty destructor runs, at exit

Font fonts[FONTS] = {
    {FONT_0_UNK_0, FONT_0_FIXED_WIDTH, FONT_0_CHAR_WIDTH, FONT_0_CHAR_HEIGHT,
     FONT_0_CHAR_BYTES, FontReader(FONT_KIND_BYTE)},
    {FONT_1_UNK_0, FONT_1_FIXED_WIDTH, FONT_1_CHAR_WIDTH, FONT_1_CHAR_HEIGHT,
     FONT_1_CHAR_BYTES, FontReader(FONT_KIND_WIDE)},
    {FONT_2_UNK_0, FONT_2_FIXED_WIDTH, FONT_2_CHAR_WIDTH, FONT_2_CHAR_HEIGHT,
     FONT_2_CHAR_BYTES, FontReader(FONT_KIND_BYTE)}};

// one zero-terminated character list per image in cell order. a null pointer
// ends the array of lists
char **font_map_lists;

void *unread_8d443c;

char font_map[FONT_MAP_BYTES];

unsigned short *font_map_images; // each list's image, by number

FontKerning font_kernings[FONT_KINDS] = {0};

int font_map_loaded = 0;

void font_map_load(void)
{
    if (font_map_loaded) {
        return;
    }
#ifdef NGB_ARM64
    ngb::check_text_capacity(FONT_MAP_FILE, FONT_MAP_BYTES);
#endif
    // @bug logic: a full queue makes read_queue_add fail. the unchecked failure
    // marks an empty buffer loaded, leaving font_map_lists null when
    // font_read_wide uses it
    read_queue_add(font_map, FONT_MAP_FILE);
    while (read_queue_status(FONT_MAP_FILE)) {
        task_leave(1);
    }
    font_map_relocate((Pack *)font_map);
    font_map_loaded = 1;
}

// convert offsets to pointers. the last entry supplies font_map_lists and
// font_map_images. return 1 on relocation or 0 if already relocated
int font_map_relocate(Pack *map)
{
#ifdef NGB_ARM64
    if (!map->relocated) {
        ngb::bind_font_lists(map, FONT_MAP_FILE);
    }
#endif
    if (pack_relocate(map)) {
        return 0;
    }
    for (unsigned int i = 0; i < map->count; i++) {
        FontMapEntry *entry = (FontMapEntry *)pack_entry(map, i);
#ifdef NGB_ARM64
        font_map_lists = ngb::font_lists(map, i);
#else
        font_map_lists = (char **)((char *)entry + entry->lists);
#endif
        font_map_images = (unsigned short *)((char *)entry + entry->images);
        unread_8d443c = (char *)entry + entry->unk_8;
#ifndef NGB_ARM64
        for (char **list = font_map_lists; *list; list++) {
            *list += (int)entry;
        }
#endif
    }
    return 1;
}

unsigned short font_char_height(int font)
{
    if (font >= FONTS) {
        return 0;
    }
    return fonts[font].char_height;
}

int font_read_byte(int *number, const char *text)
{
    int byte = (unsigned char)*text;
    // never true
    if (byte > FONT_BYTE_LAST) {
        return 0;
    }
    *number = font_byte_images[byte];
    return 1;
}

int font_read_wide(int *number, const char *text)
{
    char first = text[0];
    char second = text[1];
    for (int i = 0; font_map_lists[i]; i++) {
        const char *pair = font_map_lists[i];
        for (int cell = 0; pair[0]; cell++, pair += 2) {
            if (first == pair[0] && second == pair[1]) {
                if (font_map_list_image(number, i)) {
                    return image_cell_set(font_map_list_image(number, i), cell);
                }
                break;
            }
        }
    }
    return 0;
}

int text_full_width_copy(char *to, const char *from, int size)
{
    char *out = to;
    const char *in = from;
    int count = 0;
    while (*in) {
        char c = *in;
        if ((unsigned char)c >= LEAD_BYTE_FIRST) {
            *out++ = c;
            in++;
            count++;
            if (size - 1 <= count) {
                break;
            }
            c = *in;
            if (c) {
                *out++ = c;
                in++;
                count++;
                if (size - 1 <= count) {
                    break;
                }
            }
        } else if (c == '@') {
            *out++ = c;
            in++;
            count++;
            if (size - 1 <= count) {
                break;
            }
            // @bug memory: a break below leaves only its for loop. at the
            // limit, the while loop then copies one byte more, and the zero
            // lands at to[size]
            switch (*in) {
            case '+':
            case '-':
            case 'A':
            case 'B':
            case 'C':
            case 'R':
            case 'a':
            case 'b':
            case 'c':
            case 'r':
                for (int i = 0; i < CODE_SHORT_BYTES; i++) {
                    if (*in) {
                        *out++ = *in;
                        in++;
                        count++;
                        if (size - 1 <= count) {
                            break;
                        }
                    }
                }
                break;
            case 'S':
            case 'W':
            case 's':
            case 'w':
                for (int i = 0; i < CODE_LONG_BYTES; i++) {
                    if (*in) {
                        *out++ = *in;
                        in++;
                        count++;
                        if (size - 1 <= count) {
                            break;
                        }
                    }
                }
                break;
            }
        } else if (c >= 0x20) {
            const char *wide = full_width_chars[(unsigned char)c];
            *out++ = wide[0];
            count++;
            if (size - 1 <= count) {
                break;
            }
            *out++ = wide[1];
            in++;
            count++;
            if (size - 1 <= count) {
                break;
            }
        } else {
            *out++ = c;
            in++;
            count++;
            if (size - 1 <= count) {
                break;
            }
        }
    }
    *out = 0;
    return 1;
}
