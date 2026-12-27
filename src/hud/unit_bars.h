// map scripts assign up to three character life bars at the bottom of
// the screen. a red trail marks damage and a blue trail marks healing
#ifndef HUD_UNIT_BARS_H
#define HUD_UNIT_BARS_H

struct Unit;

#define UNIT_BARS 3

// unit_bar_set's requests. UNIT_BAR_FREE and UNIT_BAR_SHOWN are also a bar's
// two states. scripts ask only for UNIT_BAR_TAKE and UNIT_BAR_CLEAR
enum UnitBarRequest {
    UNIT_BAR_FREE, // release the bar but keep its unit pointer
    UNIT_BAR_TAKE, // take a free bar
    UNIT_BAR_SHOWN, // the same as UNIT_BAR_SET_PART
    UNIT_BAR_SET_PART, // switch the bar to another part
    UNIT_BAR_CLEAR, // free the bar and clear it
    UNIT_BAR_REQUESTS
};

// part indices at or above this value select total life
#define UNIT_BAR_LIFE 8

struct UnitBar {
    struct Unit *unit; // null once the bar is cleared
    int pulse_steps; // counts while the life is low, and is 0 otherwise
    unsigned int delay; // the steps before the trail moves
    // remaining change in life points. positive for damage, negative for
    // healing
    int trail_left;
    int missing; // max - life, at the last change
    int missing_shown; // missing life at the moving edge of the trail
    int trail_total; // trail_left at the last change, which sets its speed
    int gain; // trail_total if the last change was a gain, else 0
    int state; // UNIT_BAR_FREE or UNIT_BAR_SHOWN
    // below UNIT_BAR_LIFE, an index into CharacterInfo.health
    unsigned int part;
};

extern struct UnitBar unit_bars[UNIT_BARS];

// release the bar and clear its unit pointer
inline void unit_bar_clear(struct UnitBar *bar)
{
    bar->pulse_steps = 0;
    bar->trail_left = 0;
    bar->missing = 0;
    bar->missing_shown = 0;
    bar->trail_total = 0;
    bar->delay = 0;
    bar->gain = 0;
    bar->unit = 0;
    bar->state = UNIT_BAR_FREE;
    bar->part = UNIT_BAR_LIFE;
}

// only characters can have a bar. UNIT_BAR_TAKE claims the first free
// bar unless the character already has one. all other requests require
// an existing bar
void unit_bar_set(struct Unit *unit, unsigned int request, unsigned char part);
// the number of bars shown
unsigned short unit_bars_count(void);
// bars fade out with the message strip (ui/message_window.h). pausing
// freezes the trails. MESSAGE_OPEN skips the entire draw and update
void unit_bars_draw(void);

#endif
