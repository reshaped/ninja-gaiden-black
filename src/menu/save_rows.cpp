// the rows of a saved game summary

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "text/font.h"
#include "ui/sprite.h"

typedef const char *(*SummaryRowText)(char *text, SaveSummary *summary);

#define ROW_SPACING 30 // from one row's top to the next, in pixels

// @hack link: summary_rows_draw is __forceinline rather than inline. both row
// draws need it
static __forceinline void summary_rows_draw(int top, SaveSummary *summary,
                                            float alpha, const int *images,
                                            const int *fonts)
{
    SummaryRowText texts[SAVE_SUMMARY_ROWS] = {
        save_summary_name_text,  save_summary_value_text,
        save_summary_time_text,  save_summary_difficulty_text,
        save_summary_score_text,
    };
    char text[256];
    Sprite sprite;
    sprite_init(&sprite, 0, 0, 0, SUMMARY_ROW_ORDER);
    sprite.scale_x = 0.8F;
    sprite.shade = 0.8F;
    for (unsigned int row = 0; row < SAVE_SUMMARY_ROWS; row++) {
        short y = row * ROW_SPACING + top + 0xa9;
        sprite.image = images[row];
        sprite.x = 0x11f;
        sprite.y = y;
        sprite.alpha = alpha;
#ifdef NGB_ARM64
        ngb::KeptShape shape(sprite.x);
#endif
        sprite_queue(&sprite);
#ifdef NGB_ARM64
        shape.off();
#endif
        sprite.image = SAVE_ROW_MARK_IMAGE;
        sprite.x = 0x194;
        // @hack redundant: y and alpha stored as the first image left them
        sprite.y = y;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        if (summary->state == SAVE_SUMMARY_USED) {
            save_summary_value_draw(texts[row](text, summary), 0x1a2, y + 4,
                                    alpha, fonts[row]);
        }
        if (row < SAVE_SUMMARY_ROWS - 1) {
            Sprite divider;
            sprite_init(&divider, SAVE_ROW_DIVIDER_IMAGE, 0x11c, y + 0x1a,
                        SUMMARY_ROW_ORDER);
            divider.scale_x = SAVE_ROW_DIVIDER_SCALE;
            divider.alpha = alpha;
            sprite_queue(&divider);
        }
    }
}

void save_summary_rows_draw(int top, SaveSummary *summary, float alpha)
{
    int images[SAVE_SUMMARY_ROWS] = {SAVE_NAME_IMAGE, SAVE_VALUE_IMAGE,
                                     SAVE_TIME_IMAGE, SAVE_DIFFICULTY_IMAGE,
                                     SAVE_SCORE_IMAGE};
    int fonts[SAVE_SUMMARY_ROWS] = {save_summary_font, save_summary_font,
                                    FONT_OTHER, FONT_OTHER, FONT_OTHER};
    summary_rows_draw(top, summary, alpha, images, fonts);
}

#define SAVE_CHAPTER_IMAGE 0x2d5

void save_summary_chapter_rows_draw(int top, SaveSummary *summary, float alpha)
{
    int images[SAVE_SUMMARY_ROWS] = {SAVE_CHAPTER_IMAGE, SAVE_VALUE_IMAGE,
                                     SAVE_TIME_IMAGE, SAVE_DIFFICULTY_IMAGE,
                                     SAVE_SCORE_IMAGE};
    int fonts[SAVE_SUMMARY_ROWS] = {FONT_OTHER, FONT_OTHER, FONT_OTHER,
                                    FONT_OTHER, FONT_OTHER};
    summary_rows_draw(top, summary, alpha, images, fonts);
}
