// underwater, the air bar runs down the left edge. ITEM_USE_AIR replaces it
// with an icon at the top right. ITEM_USE_AIR_ICON alone adds an icon there
// without replacing the bar
#ifndef HUD_AIR_GAUGE_H
#define HUD_AIR_GAUGE_H
#include "game/frame.h"

enum HudFaderState {
    HUD_FADER_HIDDEN,
    HUD_FADER_RISING,
    HUD_FADER_SHOWN,
    HUD_FADER_FALLING
};

// the steps of a fader's rise or fall: half a second
#define HUD_FADER_STEPS ((steps_per_second + 1) * 30 / 60)

// a part of the HUD that fades in, holds and fades out
struct HudFader {
    float level; // its alpha, 0 to 1
    unsigned int steps_left; // until its rise or its fall ends
    int random; // rand() at each reset. nothing reads it
    int steps; // the steps since its reset
    int state; // a HudFaderState
};

struct AirGauge {
    struct HudFader fader;
    int used; // AIR_FULL - saved_game.air, as the bar last read it
    float pending; // used - shown
    float shown; // the air used as the bar shows it
};

extern struct AirGauge air_gauge;
extern struct HudFader air_icon;

// hide the gauge, and set it to full air
void air_gauge_reset(void);
// reset the gauge, and show it at once if the player is under water
void air_gauge_start(void);
// advance the gauge's fade by a step. it rises as the player goes under water
// and falls as the player comes out
void air_gauge_step(void);
// draw the gauge at hud_level. each draw moves the bar half a unit toward
// saved_game.air, even while the world is paused
void air_gauge_draw(void);

// hide the icon
void air_icon_reset(void);
// when starting underwater the gauge appears immediately but the icon fades in
void air_icon_start(void);
// fade in underwater with ITEM_USE_AIR_ICON and without ITEM_USE_AIR. once
// fully visible, fade out as soon as any of those conditions changes
void air_icon_step(void);
// draw the icon at hud_level, if an item of ITEM_USE_AIR_ICON is still held
void air_icon_draw(void);

#endif
