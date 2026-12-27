// scale or shift the copy of the previous frame in screen buffer 0. capturing
// the result back into the same buffer leaves a trail behind moving objects
#ifndef SCREEN_OVERLAY_H
#define SCREEN_OVERLAY_H
#include <d3d8types.h>
#include "math/ease.h"

enum ScreenOverlayPhase {
    SCREEN_OVERLAY_OFF,
    SCREEN_OVERLAY_SHOWN,
    SCREEN_OVERLAY_FADING
};

// callers set zoom, centre and shift. starting the overlay preserves all three
#define SCREEN_OVERLAY_PLACE_ZOOMED_CENTRE 0 // about the screen's centre
#define SCREEN_OVERLAY_PLACE_SHIFTED 1 // by shift_angle and shift_distance
#define SCREEN_OVERLAY_PLACE_ZOOMED_POINT 2 // about the zoom point

// blend the picture by its own alpha times the overlay's. any other value
// blends it by the overlay's alone
#define SCREEN_OVERLAY_BLEND_SOURCE_ALPHA 1

// versions before 5 use defaults. version 5 reads the parameters but uses
// source alpha. version 6 and later also read blend
#define SCREEN_OVERLAY_PARAMS_VERSION 5
#define SCREEN_OVERLAY_PARAMS_BLEND_VERSION 6
// the alpha every start gives, of 255
#define SCREEN_OVERLAY_START_ALPHA 0xf0

struct ScreenOverlayParams {
    int version; // a SCREEN_OVERLAY_PARAMS_
    int frames; // the alpha eases in over these. there must be 1 or more
    int curve; // an EASE_
    int alpha; // from 0 to 255
    // callers pass zero. each draw restores the full delay, so a nonzero
    // default can keep the fade from finishing
    int fade_delay;
    int blend; // a SCREEN_OVERLAY_BLEND_
};

struct ScreenOverlay {
    int placement; // a SCREEN_OVERLAY_PLACE_
    int phase; // a ScreenOverlayPhase
    int curve; // an EASE_
    Ease ease; // from 0 to 1. each draw steps it by a frame
    float ease_value; // nothing reads it
    float shift_angle; // in radians, anticlockwise from the right
    float shift_distance; // in pixels
    float zoom_point_x; // in pixels from the top left
    float zoom_point_y;
    // 1 for none. each draw copies these to drawn_zoom_x and drawn_zoom_y
    float zoom_x;
    float zoom_y;
    float drawn_zoom_x;
    float drawn_zoom_y;
    int frames; // the ease's length
    int hold; // -1 from a start until a fade out, and 0 otherwise
    int fade_delay;
    int fade_delay_left; // each draw sets it again from fade_delay
    int decrement; // subtract from fade_delay_left, then alpha
    int started; // nothing reads this or the two below
    int place_index;
    int placed;
    int blend; // a SCREEN_OVERLAY_BLEND_
    unsigned char alpha;
    unsigned char drawn_alpha; // alpha as eased
    int captured; // 1 while screen buffer 0's picture is still to be drawn
    char unk_70[4];
    float unk_74; // set to 0.1. nothing reads it
    // the overlay holds references to the front and back buffers
    D3DSurface *shown_buffer;
    D3DSurface *drawn_buffer;
    D3DTexture shown_view; // a linear texture over shown_buffer
    D3DTexture *shown_texture; // always shown_view
    D3DTexture drawn_view; // a linear texture over drawn_buffer
    D3DTexture *drawn_texture;
};
extern ScreenOverlay screen_overlay;

// turn the overlay off. SCREEN_OVERLAID is left for the caller to clear
void screen_overlay_defaults_set(void);
// take the device's buffers. call it once, after the device is made
void __stdcall screen_overlay_init(ScreenOverlay *overlay);
// show the overlay until reset or fade out. null params and versions below 5
// use defaults. SCREEN_CAPTURED suppresses the start
void screen_overlay_start(int placement, const ScreenOverlayParams *params);
// step the overlay's fade out, and reset the overlay once it is gone
void screen_overlay_step(void);
// queue the overlay's draw, if screen buffer 0 has a picture for it
void screen_overlay_queue(void);
// count must be between 1 and the current alpha. integer division can stretch
// the fade beyond count steps
void screen_overlay_fade_out(unsigned char count);
// take the overlay off the screen. it returns 1 if a start had shown it and no
// fade out had begun, and 0 otherwise
int screen_overlay_reset(void);

// the two below draw a whole frame for the captures. it is scaled to width by
// height pixels at the render target's top left. factor is a D3DCOLOR whose
// alpha blends it

// the last frame shown
void __stdcall screen_overlay_shown_frame_draw(ScreenOverlay *overlay,
                                               unsigned int factor,
                                               unsigned short width,
                                               unsigned short height);
// the frame being drawn
void __stdcall screen_overlay_drawn_frame_draw(ScreenOverlay *overlay,
                                               unsigned int factor,
                                               unsigned short width,
                                               unsigned short height);

#endif
