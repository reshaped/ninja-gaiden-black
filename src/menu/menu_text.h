// the front end's texts, which fade from one value to the next, and the bar
// along the bottom of its screens
#ifndef MENU_MENU_TEXT_H
#define MENU_MENU_TEXT_H

// what writes a ticker's text
class __declspec(novtable) TextSource
{
  public:
    // write at most size bytes, the 0 included, into text. it returns text
    virtual char *write(char *text, int size) = 0;
};

// value in decimal, after the game's label for it
class NumberText : public TextSource
{
  public:
    virtual char *write(char *text, int size); // it doesn't check size

    int value;
};

// the modes of a ticker
#define TICKER_STILL 0
// it becomes TICKER_SCROLLING after 30 steps. nothing sets it
#define TICKER_WAITING 1
#define TICKER_SCROLLING 2
// a scrolling line is drawn twice, this many pixels apart
#define TICKER_SCROLL_WIDTH 100

// a line of text that a source writes for a value. to change it, set next_value
// and next_font, and set count to total. the line then fades out, takes them,
// and fades in again
struct TickerText {
    // faded out, with no value
    TickerText(unsigned int total, float alpha)
        : total(total), alpha(alpha), value(0), next_value(0), count(0)
    {
    }

    unsigned int total; // the steps of a fade, or 0 for none
    float alpha; // once faded in, 0 to 1
    int font;
    int next_font;
    int value;
    int next_value;
    unsigned int count; // the steps faded in, up to total
    int mode; // a TICKER_ mode. a new value makes it TICKER_STILL
    unsigned int timer; // the steps waited, or the pixels scrolled
};

// take a step of ticker's fade, and of its wait or its scroll
void ticker_text_step(TickerText *ticker);
// set up source from ticker->value before drawing. multiply alpha by
// ticker->alpha and the fade level. an empty string draws nothing
void __stdcall ticker_text_draw(TickerText *ticker, float alpha, int order,
                                TextSource *source);

#define FADING_TEXT_COLORS 12

// a text by its id. to change it, set next_id and next_font, and set count to
// total. its screen steps the fade, as fading_line_step does a FadingLine's
struct FadingText {
    // faded out, with no id
    FadingText(unsigned int total, unsigned char anchor, int color, short y)
        : total(total), anchor(anchor), color(color), id(0), next_id(0),
          count(0), y(y)
    {
    }

    unsigned int total; // the steps of a fade, or 0 for none
    unsigned char anchor; // a Label's anchor
    char pad_5[3];
    int color; // an index of text_colors (text_draw.cpp)
    int font;
    int next_font;
    unsigned int id;
    unsigned int next_id;
    unsigned int count; // the steps faded in, up to total
    short y;
    char pad_22[2];
};

// draw text at x, at alpha times how far it has faded in. a text wider than 570
// pixels is squeezed to that. an id with no text draws nothing
void __stdcall fading_text_draw(FadingText *text, float alpha, int order,
                                short x);

// a small line in FONT_OTHER at the right of the screen, by its text's id
struct FadingLine {
    // faded out, with no id
    FadingLine(unsigned int total, short y)
        : total(total), id(0), next_id(0), count(0), y(y)
    {
    }

    unsigned int total; // the steps of a fade, or 0 for none
    unsigned int id;
    unsigned int next_id;
    unsigned int count; // the steps faded in, up to total
    short y; // the line's bottom, in pixels
    char pad_12[2];
};

// step line's fade. the line fades out, takes next_id, and then fades in
inline void fading_line_step(FadingLine *line)
{
    if (line->next_id != line->id) {
        if (line->count == 0) {
            line->id = line->next_id;
        } else {
            line->count--;
        }
    } else if (line->count < line->total) {
        line->count++;
    }
}

// have line fade out and come back with id, unless next_id is id already
inline void fading_line_change(FadingLine *line, unsigned int id)
{
    if (line->next_id != id) {
        line->next_id = id;
        line->count = line->total;
    }
}

// draw line at 0.9 of alpha, times how far it has faded in. an id with no text
// draws nothing
void __stdcall fading_line_draw(FadingLine *line, float alpha, int order);

// the bar along the bottom of a screen and the two images over its left end
struct BottomBar {
    BottomBar(int image, int second_image, short height)
        : image(image), second_image(second_image), height(height)
    {
    }

    int image;
    int second_image; // drawn at half the first one's alpha
    short height; // of the bar, in pixels
    char pad_a[2];
};

// queue bar at alpha, at order, with its second image at order + 1
void __stdcall bottom_bar_queue(const BottomBar *bar, float alpha, int order);

#endif
