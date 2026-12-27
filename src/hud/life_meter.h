// the player's life meter, as the HUD, the menus and the saves draw it: a bar
// of life with a trail, an item's mark, and a gauge of segments below
#ifndef HUD_LIFE_METER_H
#define HUD_LIFE_METER_H

#include "render/color.h"

enum LifeTrailState {
    LIFE_TRAIL_IDLE = 1,
    LIFE_TRAIL_GAIN, // until it ends, no change in life starts another trail
    LIFE_TRAIL_LOSS // stays after the trail has run
};

// life_meter_layout's values. LIFE_METER_SAVES starts no trail, and its
// segments fill and empty at once
#define LIFE_METER_PLAY 0
#define LIFE_METER_MENU 1
#define LIFE_METER_SAVES 2
#define LIFE_METER_LAYOUTS 3

#define METER_SEGMENTS 10 // the most the gauge draws
#define METER_SEGMENT_FILL 200 // the fill that one segment stands for
// the scale the gauge is drawn at, and the place of its first segment before
// that scale: the middle of the segment's bottom edge, in pixels
#define METER_SEGMENT_SCALE 0.85F
#define METER_SEGMENT_X 124
#define METER_SEGMENT_Y 98

// a segment fills or empties in 20 steps
enum MeterSegmentState {
    METER_SEGMENT_NONE, // before the first reset
    METER_SEGMENT_EMPTY,
    METER_SEGMENT_FILLING,
    METER_SEGMENT_FULL,
    METER_SEGMENT_EMPTYING
};

struct MeterSegment {
    int steps_left; // until it has filled or emptied
    int random; // rand() at each reset. nothing reads it
    int state; // a MeterSegmentState
};

extern int life_trail_state; // a LifeTrailState
extern struct MeterSegment meter_segments[METER_SEGMENTS];
// each segment's draws, counted from a random start. they time its flame
extern int meter_flame_draws[METER_SEGMENTS];
// 1 to have the next life_meter_draw drop the trail. only ever set to 0
extern int life_meter_restart;
extern unsigned char life_meter_layout; // LIFE_METER_PLAY or another
extern int life_meter_max; // the life max last drawn
// the border's length, in points of life. after a rise in max, each draw adds 4
// to it until it equals the new max. a rise must be a multiple of 4
extern int life_meter_length;
extern int life_missing; // max - life, at the last change taken
extern int life_missing_shown; // the life missing as the bar shows it
// life points remaining in the trail. positive for damage, negative for healing
extern int life_trail_left;
// life_trail_left as the trail started, which sets the trail's speed
extern int life_trail_total;
extern unsigned int life_trail_delay; // the steps before the trail moves
// counts while the life is low, and is 0 otherwise
extern int life_bar_pulse_steps;

// set the meter to the player's life and points, with no trail
void life_meter_reset(void);
// fill or empty each segment at once, by the player's points
void meter_segments_reset(void);
// draw the meter at hud_level: life out of max with item id's mark, and below
// them the gauge of fill out of capacity. the mark is dim while fill is under
// the item's item_cost. a capacity under METER_SEGMENT_FILL draws no gauge. a
// change in life starts a trail. a rise in max drops the trail, with a sound
// unless the world is paused.
//
// each call advances the segments by a step. it advances the trail too, unless
// the world is paused outside LIFE_METER_MENU. in LIFE_METER_PLAY it does
// nothing unless hud_shown is 1. in LIFE_METER_PLAY and LIFE_METER_MENU it does
// nothing unless map_state is MAP_STATE_STARTED or MAP_STATE_RUNNING
void life_meter_draw(unsigned short id, unsigned short life, unsigned short max,
                     unsigned short fill, unsigned short capacity);
// draw the gauge alone at alpha, y pixels below its place on the results screen
// (ui/results.h). each call advances its segments by a step
void meter_segments_queue(unsigned short capacity, unsigned short fill,
                          int unused, float alpha, int y);

// set the four corner colours of a bar's panel by t, 0 to 1. the right corners
// blend from first to middle, and the left ones from middle to last
// @hack link: ordinary inline leaves a call in unit_bars_draw
__forceinline void bar_colors_blend(unsigned int *colors, unsigned int first,
                                    unsigned int middle, unsigned int last,
                                    float t)
{
    unsigned int right = color_blend(first, middle, t);
    colors[3] = right;
    colors[1] = right;
    unsigned int left = color_blend(middle, last, t);
    colors[2] = left;
    colors[0] = left;
}

#endif
