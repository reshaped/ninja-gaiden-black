// drawing for front end text: tickers, texts and lines that fade, and the bar
// along the bottom of a screen

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "math/vector.h"
#include "menu/menu_text.h"
#include "render/graphics.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"

void __stdcall ticker_text_copy_draw(TickerText *ticker, TextSource *source,
                                     float alpha, int order, short x);

// red, green, blue and alpha, each 0 to 255
Vector text_colors[FADING_TEXT_COLORS] = {
#include "menu/text_draw/text_colors.inc"
};

#define TICKER_X 90 // before it scrolls, in pixels

void __stdcall ticker_text_draw(TickerText *ticker, float alpha, int order,
                                TextSource *source)
{
    // @hack link: uses an array of x places and a loop under a second
    // TICKER_SCROLLING test instead of one place, one test and two calls. this
    // keeps the function out of line in mission_select_draw
    short x[2] = {TICKER_X};
    if (ticker->mode == TICKER_SCROLLING) {
        x[0] -= ticker->timer;
    }
    x[1] = x[0] + TICKER_SCROLL_WIDTH;
    if (ticker->mode == TICKER_SCROLLING) {
        // @hack redundant: loop counter i has 16 byte alignment it
        // does not need
        for (__declspec(align(16)) unsigned int i = 0; i < 2; i++) {
            ticker_text_copy_draw(ticker, source, alpha, order, x[i]);
        }
    } else {
        ticker_text_copy_draw(ticker, source, alpha, order, x[0]);
    }
}

#define TICKER_Y 420

void __stdcall ticker_text_copy_draw(TickerText *ticker, TextSource *source,
                                     float alpha, int order, short x)
{
    char text[0x200] = {0};
    source->write(text, sizeof(text));
    if (!text[0]) {
        return;
    }
    Label label;
    label_init(&label, text, x, TICKER_Y, order, ticker->font);
    // @hack redundant: label.anchor is stored again although label_init
    // already set it
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    float level;
    if (ticker->total == 0) {
        level = ticker->alpha;
    } else {
        level = (float)ticker->count / (float)ticker->total * ticker->alpha;
    }
    label.alpha = level * alpha;
    label_draw(&label);
}

#define FADING_TEXT_LINES 6 // the most drawn
#define FADING_TEXT_WIDTH 570.0F // the widest, in pixels

void __stdcall fading_text_draw(FadingText *text, float alpha, int order,
                                short x)
{
    const char *chars = text_for(text->id, text_language);
    if (!chars) {
        return;
    }
    Label label;
    label_init(&label, chars, x, text->y, order, text->font);
    label.anchor = text->anchor;
    float level;
    if (text->total == 0) {
        level = 1.0F;
    } else {
        level = (float)text->count / (float)text->total;
    }
    label.alpha = level * alpha;
    label.line_limit = FADING_TEXT_LINES;
    Vector box;
    label_measure(&box, &label);
    if (box.z > FADING_TEXT_WIDTH) {
        label.scale_x *= (FADING_TEXT_WIDTH / box.z);
    }
    vector_copy(&label_color, &text_colors[text->color]);
    label_draw(&label);
    label_color_reset();
}

#define FADING_LINE_X 663 // its right end
#define FADING_LINE_SCALE 0.75F
#define FADING_LINE_ALPHA 0.9F // as a share of the screen's

void __stdcall fading_line_draw(FadingLine *line, float alpha, int order)
{
    const char *chars = text_for(line->id, text_language);
    if (!chars) {
        return;
    }
    Label label;
    label_init(&label, chars, FADING_LINE_X, line->y, order, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.scale_x = label.scale_y = FADING_LINE_SCALE;
    float level;
    if (line->total == 0) {
        level = 1.0F;
    } else {
        level = (float)line->count / (float)line->total;
    }
    label.alpha = level * alpha * FADING_LINE_ALPHA;
    label_draw(&label);
}

// all in pixels. the bar's left end rises above the rest of it
#define BAR_END_WIDTH 150
#define BAR_END_TOP 86 // above the bottom of the screen
#define BAR_LINE_HEIGHT 2
#define BAR_LINE_X 164 // of the line along the bar's top
#define BAR_LINE_WIDTH 557
#define BAR_IMAGE_Y 457 // less the bar's height
#define BAR_SECOND_IMAGE_X 57
#define BAR_SECOND_IMAGE_DROP 8 // below the first image's top

void __stdcall bottom_bar_queue(const BottomBar *bar, float alpha, int order)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    int bottom = present_parameters.BackBufferHeight;
    Vector black = {0.0F, 0.0F, 0.0F, alpha * 127.5F};
    Vector gold = {191.0F, 166.0F, 64.0F, alpha * 127.5F};
    Panel panel;
    panel_fill_queue(&panel, 0, bottom, present_parameters.BackBufferWidth,
                     bar->height, color_from_vector(&black),
                     ANCHOR(ANCHOR_START, ANCHOR_END), order);
    panel_fill_queue(&panel, BAR_LINE_X, bottom - bar->height, BAR_LINE_WIDTH,
                     BAR_LINE_HEIGHT, color_from_vector(&gold),
                     ANCHOR(ANCHOR_START, ANCHOR_END), order);
    // the left end, the black line over it, and the gold line from the screen's
    // edge to the first image
    panel_fill_queue(&panel, 0, bottom - bar->height, BAR_END_WIDTH,
                     BAR_END_TOP - bar->height, color_from_vector(&black),
                     ANCHOR(ANCHOR_START, ANCHOR_END), order);
    panel_fill_queue(&panel, 0, bottom - BAR_END_TOP - 1, BAR_END_WIDTH,
                     BAR_LINE_HEIGHT, color_from_vector(&black),
                     ANCHOR(ANCHOR_START, ANCHOR_END), order);
    panel_fill_queue(&panel, 0, BAR_IMAGE_Y - bar->height, BAR_END_WIDTH,
                     BAR_LINE_HEIGHT, color_from_vector(&gold),
                     ANCHOR(ANCHOR_START, ANCHOR_START), order);
    Sprite sprite;
    sprite_init(&sprite, bar->image, BAR_END_WIDTH, BAR_IMAGE_Y - bar->height,
                order);
    gold.w = alpha * 255.0F;
    sprite.color = color_from_vector(&gold);
    sprite_queue(&sprite);
    // @hack spelling: gold.w is set before sprite_init although it can be
    // set after it
    gold.w = alpha * 128.0F;
    sprite_init(&sprite, bar->second_image, BAR_SECOND_IMAGE_X,
                BAR_IMAGE_Y + BAR_SECOND_IMAGE_DROP - bar->height, order + 1);
    // @hack redundant: sprite.alpha = 1.0F repeats the alpha from sprite_init
    sprite.alpha = 1.0F;
    sprite.color = color_from_vector(&gold);
    sprite_queue(&sprite);
}
