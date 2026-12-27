// the number a ticker shows, and the ticker's step

#include <stdio.h>
#include "input/pad.h"
#include "menu/menu_text.h"
#include "menu/text_step/text.inc"

char *NumberText::write(char *text, int size)
{
    sprintf(text, NUMBER_FORMAT_TEXT, value);
    return text;
}

#define TICKER_WAIT_STEPS 30

void ticker_text_step(TickerText *ticker)
{
    // @hack redundant: width, a local aligned to 8 bytes, copies
    // TICKER_SCROLL_WIDTH. the constant can stand at its uses
    __declspec(align(8)) const unsigned int width = TICKER_SCROLL_WIDTH;
    if (ticker->next_value != ticker->value) {
        if (ticker->count == 0) {
            ticker->font = ticker->next_font;
            ticker->value = ticker->next_value;
            ticker->mode = TICKER_STILL;
            ticker->timer = 0;
        } else {
            ticker->count--;
        }
    } else if (ticker->count < ticker->total) {
        ticker->count++;
    }
    switch (ticker->mode) {
    case TICKER_WAITING:
        if (ticker->timer == TICKER_WAIT_STEPS) {
            ticker->mode = TICKER_SCROLLING;
            ticker->timer = 0;
        } else {
            ticker->timer++;
        }
        break;
    case TICKER_SCROLLING:
        // push the right stick right to pause scrolling or left to double the
        // speed
        ticker->timer++;
        if (pads[player_pads[0]].held & PAD_RIGHT_STICK_RIGHT) {
            ticker->timer--;
        }
        if (pads[player_pads[0]].held & PAD_RIGHT_STICK_LEFT) {
            ticker->timer++;
        }
        if (ticker->timer >= width) {
            ticker->timer -= width;
        }
        break;
    }
}
