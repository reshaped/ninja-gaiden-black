// the combo count, shown at the screen's top left from a combo's second hit.
// two counters take turns, so one can fade out as the other starts. the 50th,
// 100th, 200th and 300th hits also show a milestone in the middle
#ifndef HUD_COMBO_H
#define HUD_COMBO_H

#include "ui/sprite.h"

#define COMBO_COUNTERS 2

// where the ones digit stands, and the mark at its right, in pixels. the tens
// and the hundreds stand to the ones' left
#define COMBO_COUNT_X 134
#define COMBO_COUNT_Y 120
#define COMBO_MARK_X 168
#define COMBO_MARK_Y 123
// the wide glow's left edge, in pixels, before the digit count's offset
#define COMBO_WIDE_GLOW_X 73

#define COMBO_MILESTONE_TIME 30 // a milestone's show, in 60ths of a second
// steps of that show. the milestone's picture shrinks to size before
// COMBO_MILESTONE_SETTLED, and its halves part after COMBO_MILESTONE_PARTS.
// each flash shows after its FROM and before its TO
#define COMBO_MILESTONE_SETTLED 6
#define COMBO_MILESTONE_PARTS 18
#define COMBO_FLASH_FIRST_FROM 3
#define COMBO_FLASH_FIRST_TO 12
#define COMBO_FLASH_SECOND_FROM 10
#define COMBO_FLASH_SECOND_TO 19

// the images of the digit 0, which the other digits follow, and of the mark.
// the flash copies and the glows both draw the GLOW images
#define COMBO_DIGIT_IMAGE 0xf1
#define COMBO_DIGIT_GLOW_IMAGE 0xfc
#define COMBO_MARK_IMAGE 0xfb
#define COMBO_MARK_GLOW_IMAGE 0x106

enum ComboState {
    COMBO_OFF,
    COMBO_STARTED, // the second hit: the count and the mark fade in
    COMBO_COUNTING, // at rest between hits
    COMBO_BUMPED, // a later hit: the count fades in and shrinks to size
    COMBO_ENDED, // the combo is over: its count holds, glowing at first
    COMBO_FADING, // the count and the mark fade out
    COMBO_GLOWS_ONLY // only the glows show, and fade out. nothing sets it
};

// where the glows of the count and the mark are drawn
enum ComboGlow {
    COMBO_GLOW_NONE,
    COMBO_GLOW_STARTED, // set as a combo starts. it draws no glow
    COMBO_GLOW_OVER, // in front of the count and the mark
    COMBO_GLOW_UNDER = 4 // behind the count and the mark. nothing sets it
};

// ComboCounter.sprites by index
enum ComboSprite {
    COMBO_SPRITE_COUNT, // the count's digits in turn, and their flash copies
    COMBO_SPRITE_MARK, // the mark, and its flash copy
    COMBO_SPRITE_COUNT_GLOW,
    COMBO_SPRITE_MARK_GLOW,
    COMBO_SPRITE_WIDE_GLOW, // placed over the whole count, but never drawn
    // the milestone's two halves, which part as it ends
    COMBO_SPRITE_MILESTONE_LEFT,
    COMBO_SPRITE_MILESTONE_RIGHT,
    COMBO_SPRITE_FLASH_FIRST, // the milestone's first flash, animated
    COMBO_SPRITE_FLASH_SECOND, // its second, which fades
    COMBO_SPRITES
};

struct ComboCounter {
    struct Sprite sprites[COMBO_SPRITES];
    float count_alpha; // 0 to 1
    float mark_alpha; // 0 to 1
    unsigned int flash_color; // ARGB. only ever set to one orange
    unsigned short state; // a ComboState
    unsigned short glow; // a ComboGlow
    unsigned short count; // the hits shown
    unsigned short steps_left; // until state ends
    unsigned short milestone_steps_left; // until the milestone's show ends
    // the offsets of the count and the mark, in pixels. only ever set to 0
    short count_dx;
    short count_dy;
    short mark_dx;
    short mark_dy;
    unsigned char flashing; // draws the flash copies. only ever set to 1
    unsigned char milestone_shown; // 1 while the milestone shows, else 0
};

extern struct ComboCounter combo_counters[COMBO_COUNTERS];
extern int combo_current; // the index of the counter that takes the hits

// turn counter off, with its sprites at their places
void combo_counter_reset(struct ComboCounter *counter);
// take saved_game.combo_hits into the current counter, and advance both
// counters by a step. a milestone's hit plays its sound
void combo_counters_step(void);
// draw both counters at hud_level times combo_level, and their glows at
// combo_level alone. while combo_level is below 1, each draw dims the glows
// further, until combo_counters_step next sets their alphas
void combo_counters_draw(void);
// draw the milestones at hud_level. while hud_level is below 1, each draw dims
// them further, until combo_counters_step next sets their alphas
void combo_milestones_draw(void);

#endif
