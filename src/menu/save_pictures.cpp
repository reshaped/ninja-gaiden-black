#include <xbox.h>
#include "math/float.h"
#include "math/vector.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/transition.h"
#include "save/saved_game.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/results.h"
#include "ui/sprite.h"

#define LIST_PICTURES 3 // one item slot is reserved for saves_picture_kept

void save_pictures_take(PageRequest *window)
{
    unsigned short ids[1 + ITEM_SLOTS];
    unsigned short first;
    unsigned short count;
    if (window->items >= ITEM_SLOTS) {
        if (window->index <= (unsigned int)(window->items - LIST_PICTURES)) {
            // @bug memory: the loop reads four pictures but only uses
            // three. on the third-to-last row of a full list, the fourth
            // read goes past save_summaries
            first = window->index;
            count = ITEM_SLOTS;
        } else {
            // @bug memory: only two rows remain. if the list is full,
            // the third read goes past save_summaries
            first = window->items - 2;
            count = LIST_PICTURES;
        }
    } else {
        first = 0;
        count = window->items;
    }
    for (unsigned int i = 0; i < count; i++) {
        ids[1 + i] = save_summaries[first + i].picture;
    }
    // @bug memory: fewer than three rows leave uninitialized picture
    // IDs for item_slots_take
    ids[0] = saves_picture_kept;
    item_slots_take(ids, CATALOG_SAVE_IMAGE, 0, ITEM_SLOTS);
}

#define SAVE_SHOWS_CHAPTER(mode)                                               \
    ((mode) != PLAY_MODE_STORY && (mode) != PLAY_MODE_NONE)

#define PICTURE_LISTS 0x32
#define PICTURE_CHAPTERS 0x10
#define EASIER_PLAY_PICTURE 0x35
#define CHAPTER_END_PICTURE 0x27

unsigned short save_picture_index(unsigned short install_list,
                                  unsigned short chapter, char mode)
{
    // save_summary_fill passes the low byte of SavedGame.install_list.
    // the picture table follows file/install.cpp's extra list order even
    // beyond the last list install_extra_step reads
    unsigned short pictures[PICTURE_LISTS] = {
        0,  1,  3,  5,  6,  8,  10, 12, 14, 16, 17, 18, 19, 21, 23, 24, 25,
        26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42,
        43, 45, 47, 48, 49, 49, 49, 49, 49, 49, 49, 49, 49, 50, 51, 52};
    if (install_list == EASIER_PLAY_INSTALL_LIST) {
        return EASIER_PLAY_PICTURE;
    }
    if (chapter == CHAPTER_END) {
        return CHAPTER_END_PICTURE;
    }
    if (install_list >= PICTURE_LISTS || chapter >= PICTURE_CHAPTERS) {
        return SAVE_PICTURE_NONE;
    }
    // each of these list indices has two adjacent picture IDs. chapter
    // counts from zero, so the equality tests select the second picture
    // only in chapter 8
    unsigned short index;
    switch (install_list) {
    case 1:
        index = chapter > 1 ? 2 : 1;
        break;
    case 2:
        index = chapter > 1 ? 4 : 3;
        break;
    case 4:
        index = chapter == 7 ? 7 : 6;
        break;
    case 5:
        index = chapter == 7 ? 9 : 8;
        break;
    case 6:
        index = chapter == 7 ? 11 : 10;
        break;
    case 7:
        index = chapter == 7 ? 13 : 12;
        break;
    case 8:
        index = chapter == 7 ? 15 : 14;
        break;
    case 0xc:
        index = chapter > 6 ? 20 : 19;
        break;
    case 0xd:
        index = chapter > 8 ? 22 : 21;
        break;
    case 0x22:
        index = chapter == 7 ? 44 : 43;
        break;
    case 0x23:
        index = chapter == 7 ? 46 : 45;
        break;
    default:
        index = pictures[install_list];
        break;
    }
    if (SAVE_SHOWS_CHAPTER(mode)) {
        index = SAVE_PICTURE_CHAPTER;
    }
    if (index >= SAVE_PICTURES) {
        return SAVE_PICTURE_NONE;
    }
    return index;
}

#define SAVE_CHAPTER_MARK_IMAGE 0x2e2

void save_summary_draw(int top, SaveSummary *summary, float alpha)
{
    int y = top + 10;
    float scale = system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN
                      ? SAVE_WIDE_PICTURE_SCALE
                      : 1.0F;
    int middle = 0xa4;
    Sprite sprite;
    int picture_y = y + 0xf0;
    // @hack spelling: look up the image in each branch instead of
    // selecting the ID first
    int image;
    if (summary->state != SAVE_SUMMARY_FAILED) {
        image = image_catalog_image(summary->picture, CATALOG_SAVE_IMAGE, 0);
    } else {
        image = image_catalog_image(SAVE_PICTURE_FAILED, CATALOG_SAVE_IMAGE, 0);
    }
    sprite_init(&sprite, image, middle, picture_y, SUMMARY_PICTURE_ORDER);
    // @hack redundant: sprite_init already set the colour to white
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    sprite.color = color_from_vector(&white);
    sprite.scale_x = scale;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    // @hack spelling: multiply the initial alpha of 1 instead of assigning
    // alpha directly, both here and on the marks
    sprite.alpha *= alpha;
    sprite_queue(&sprite);
    // @hack spelling: keep the two marks' draw calls separate
    if (!summary->tournament && summary->story_chapter &&
        summary->state == SAVE_SUMMARY_USED) {
        sprite_init(&sprite, SAVE_STORY_MARK_IMAGE, middle, y + 0x9d,
                    SUMMARY_PICTURE_ORDER + 2);
        sprite.scale_x = scale;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha *= alpha;
        sprite_queue(&sprite);
    } else if (SAVE_SHOWS_CHAPTER(summary->mode)) {
        sprite_init(&sprite, SAVE_CHAPTER_MARK_IMAGE, middle, y + 0x9d,
                    SUMMARY_PICTURE_ORDER + 2);
        sprite.scale_x = scale;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha *= alpha;
        sprite_queue(&sprite);
    }
    float inset = (1.0F - scale) * SAVE_PICTURE_HALF_WIDTH;
    sprite_init(&sprite, SAVE_PICTURE_SIDE_IMAGE, float_to_int(inset) + 0x1f,
                y + 0x9b, SUMMARY_PICTURE_ORDER + 1);
    sprite.alpha = alpha;
    sprite.scale_x = 2.0F;
    sprite_queue(&sprite);
    sprite.x = 0x109 - float_to_int(inset);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite_init(&sprite, SAVE_PICTURE_END_IMAGE, float_to_int(inset) + 0x2b,
                y + 0x8f, SUMMARY_PICTURE_ORDER + 1);
    sprite.alpha = alpha;
    sprite.scale_x = scale;
    sprite.scale_y = 2.0F;
    sprite_queue(&sprite);
    sprite.y = y + 0x131;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    if (SAVE_SHOWS_CHAPTER(summary->mode)) {
        save_summary_chapter_rows_draw(y, summary, alpha);
    } else {
        save_summary_rows_draw(y, summary, alpha);
    }
}
