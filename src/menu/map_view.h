// the map view: a map picture that the pad pans and zooms, with a marker for
// the player over it. the inventory's map page shows it
#ifndef MENU_MAP_VIEW_H
#define MENU_MAP_VIEW_H

typedef struct MapImage MapImage;

// an index at or above MAP_PICTURES selects no picture
#define MAP_PICTURES 0x34

typedef struct MapView MapView;
struct MapView {
    MapImage *picture; // null for none
    // where the origin of the map's space is on the picture, in its pixels
    float origin_x;
    float origin_y;
    float unk_c; // set to 1. nothing reads it
    // the corners of the picture on its texture, 0 to 1
    float u0;
    float v0;
    float u1;
    float v1;
    float turn; // in radians: 0 while north_up is set, else the camera's
    float marker_angle; // in radians
    float unk_28; // set to 100, as unk_2c is. nothing reads them
    float unk_2c;
    float marker_x; // the player's place on the picture, 0 to 1
    float marker_y;
    float scale; // the zoom
    int unk_3c; // set to 0. nothing reads it
    // the last picture set, or MAP_PICTURES before the first
    unsigned int picture_index;
    int image; // the catalog's image of picture_index
    int shown;
    // set by map_view_set, and cleared as another map picture starts to load
    int marker_shown;
    int north_up;
    int unk_54; // set to 1. nothing reads it
    short x; // the picture's middle on the screen, in pixels
    short y;
    short unk_5c; // set to 0, as unk_5e is. nothing reads them
    short unk_5e;
    // the picture's size on the screen at a scale of 1, in pixels
    unsigned short width;
    unsigned short height;
    short unk_64; // set to 0, as unk_66 is. nothing reads them
    short unk_66;
};
#ifdef __cplusplus
extern "C" {
#endif
extern MapView map_view;
#ifdef __cplusplus
}
#endif

extern float map_view_alpha; // the alpha both draws use

// start map_view with no picture
void map_view_start(void);
// start the picture at minimum zoom and its initial position. an index at or
// above MAP_PICTURES hides both picture and marker. the next map_view_update
// brings the picture back
void map_view_set(unsigned short index);
// add amount to the zoom, within the picture's range
void map_view_zoom(float amount);
void map_view_zoom_reset(void);
// move the picture a step by dx and dy, each -1, 0 or 1, within its bounds. the
// step grows with the zoom
void map_view_pan(short dx, short dy);
void map_view_recentre(void);
// bring the marker to the player and color the picture by the saved map marks.
// call it before the draws, once a step
void map_view_update(void);
// queue the picture, if there is one
void map_view_draw(void);
// queue the marker over the picture, if marker_shown is set. it doesn't test
// that the player is on this picture. call it only while picture_index is
// mark_box_current (game/play.h)
void map_marker_draw(void);

#endif
