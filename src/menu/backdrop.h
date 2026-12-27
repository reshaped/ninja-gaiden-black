// the moving backdrop behind the main menu's screens. there is one, backdrop.
// it shows as its progress rises and hides as it falls
#ifndef MENU_BACKDROP_H
#define MENU_BACKDROP_H

#include "menu/tween.h"

#define BACKDROP_LAYERS 3
#define BACKDROP_LAYER_IMAGES 3
#define BACKDROP_SPRITES 2

// where a layer starts and how it moves
struct BackdropLayerStart {
    int x;
    int y;
    float x_speed; // pixels a step. the drift wraps at the screen's width
    float y_speed; // pixels a step. the drift wraps at the screen's height
    float angles[BACKDROP_LAYER_IMAGES]; // in degrees
    float turn_rates[BACKDROP_LAYER_IMAGES]; // degrees a step
};

// three images at one place, each turned by its own angle
struct BackdropLayer {
    BackdropLayer()
    {
        x = 0;
        y = 0;
        alpha = 0.1F;
    }

    unsigned int steps; // taken since backdrop_start
    int x;
    int y;
    float alpha; // its share of BackdropState.alpha
    BackdropLayerStart start;
    float angles[BACKDROP_LAYER_IMAGES]; // in degrees
};

#define BACKDROP_SPRITE_FIRST_IMAGE 0x6d1
#define BACKDROP_SPRITE_SECOND_IMAGE 0x6d2

// a sprite that grows and fades in and out over its duration, then starts
// again at a random place
struct BackdropSprite {
    BackdropSprite()
    {
        duration = 1;
        remaining = 0;
        x = 0;
        y = 0;
        image = BACKDROP_SPRITE_FIRST_IMAGE;
        scale_start = 1.0F;
        scale_end = 1.0F;
    }

    unsigned int duration; // in steps
    unsigned int remaining; // in steps
    short x;
    short y;
    int image; // a BACKDROP_SPRITE_ image
    float scale_start;
    float scale_end;
};

#define BACKDROP_ORDER 0x1ae

struct BackdropState {
    BackdropState()
    {
        steps = 0;
        alpha = 1.0F;
        order = BACKDROP_ORDER;
    }

    int steps; // backdrop_step increments this across restarts
    // progress sets the opacity up to Backdrop.alpha_most
    float alpha;
    unsigned short order; // each part is queued above it
    char pad_a[2];
};

struct Backdrop {
    BackdropLayer layers[BACKDROP_LAYERS];
    BackdropSprite sprites[BACKDROP_SPRITES];
    BackdropState now;
    // progress_state_rise shows the backdrop. progress_state_fall hides it
    Progress progress;
    float alpha_most; // the alpha at full progress

    Backdrop();
};
extern Backdrop backdrop;

// start backdrop over, hidden and at rest, with its sprites part way through
// their durations. backdrop->now keeps its values until backdrop_step.
//
// a sprite that starts with no steps remaining stays out of sight until the
// next start
void __stdcall backdrop_start(Backdrop *backdrop);
// take a step of backdrop, and set now.alpha from its progress
void backdrop_step(Backdrop *backdrop);

// queue backdrop's parts, each at a share of now.alpha. call the two named
// step_draw once a step, as they also scroll their parts
// at now.order + 1
void __stdcall backdrop_middle_band_step_draw(Backdrop *backdrop);
void __stdcall backdrop_layers_draw(Backdrop *backdrop); // at + 2
// at + 3 and + 4
void __stdcall backdrop_scrolls_step_draw(Backdrop *backdrop);
void __stdcall backdrop_bands_draw(Backdrop *backdrop); // at + 5
void backdrop_sprites_draw(Backdrop *backdrop); // at + 6

// the side banner's share of now.alpha (ui/side_banner.h)
extern float backdrop_side_banner_share;

#endif
