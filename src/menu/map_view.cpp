// the inventory's map: a picture the pad pans and zooms, colored by the saved
// map marks, with a marker where the player is on it

#include <math.h>
#include "camera/view.h"
#include "game/frame.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/transform.h"
#include "math/vector.h"
#include "menu/map_view.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "unit/unit.h"
#include "menu/map_view/values.inc"

// the zoom's range while map_view has no picture
#define NO_PICTURE_ZOOM_LEAST 0.7F
#define NO_PICTURE_ZOOM_MOST 1.5F
// the picture's width on widescreen, against its 4:3 width. the marker's place
// across it goes by this too
#define WIDESCREEN_SCALE 0.8F

// a map picture, and how a point of the map falls on it
struct MapImage {
    // the map point (map_x, map_z) falls at pixel (x, y) on the picture
    float map_x;
    float map_z;
    float x;
    float y;
    // the picture's pixels to one unit of the map, across and down
    float scale_x;
    float scale_z;
    float angle; // the map's turn on the picture, in degrees
    unsigned short width; // the picture's, in its pixels
    unsigned short height;
    // MARK_OWN_COLORS uses color for a single palette entry and pair_color
    // followed by color for a pair
    float pair_color[4];
    float color[4];
    float zoom_least;
    float zoom_most;
    // initial screen coordinates of the picture's center, in pixels
    short start_x;
    short start_y;
    // the part of the screen a pan keeps covered where the picture is large
    // enough, in pixels. map_view_pan takes the picture's 4:3 width even on
    // widescreen
    short left;
    short top;
    short right;
    short bottom;
};

void map_view_palette_set(void);

// set map_view's origin_x and origin_y from picture
//
// @hack link: __forceinline, though static is enough. __forceinline keeps the
// projection inline in map_view_set and map_view_place
static __forceinline void map_view_origin_set(const MapImage *picture)
{
    float angle = DEGREES_RADIANS(picture->angle);
    float x = (0.0F - picture->map_x) * picture->scale_x;
    float z = (0.0F - picture->map_z) * picture->scale_z;
    float sine;
    float cosine;
    sin_cos_sine_first(angle, &sine, &cosine);
    map_view.origin_x = cosine * x - sine * z + picture->x;
    map_view.origin_y = cosine * z + sine * x + picture->y;
}

MapImage map_image_00 = {
#include "menu/map_view/map_image_00.inc"
};

MapImage map_image_01 = {
#include "menu/map_view/map_image_01.inc"
};

MapImage map_image_02 = {
#include "menu/map_view/map_image_02.inc"
};

MapImage map_image_03 = {
#include "menu/map_view/map_image_03.inc"
};

MapImage map_image_04 = {
#include "menu/map_view/map_image_04.inc"
};

MapImage map_image_05 = {
#include "menu/map_view/map_image_05.inc"
};

MapImage map_image_06 = {
#include "menu/map_view/map_image_06.inc"
};

MapImage map_image_07 = {
#include "menu/map_view/map_image_07.inc"
};

MapImage map_image_08 = {
#include "menu/map_view/map_image_08.inc"
};

MapImage map_image_09 = {
#include "menu/map_view/map_image_09.inc"
};

MapImage map_image_10 = {
#include "menu/map_view/map_image_10.inc"
};

MapImage map_image_11 = {
#include "menu/map_view/map_image_11.inc"
};

MapImage map_image_12 = {
#include "menu/map_view/map_image_12.inc"
};

MapImage map_image_13 = {
#include "menu/map_view/map_image_13.inc"
};

MapImage map_image_14 = {
#include "menu/map_view/map_image_14.inc"
};

MapImage map_image_15 = {
#include "menu/map_view/map_image_15.inc"
};

MapImage map_image_16 = {
#include "menu/map_view/map_image_16.inc"
};

MapImage map_image_17 = {
#include "menu/map_view/map_image_17.inc"
};

MapImage map_image_18 = {
#include "menu/map_view/map_image_18.inc"
};

MapImage map_image_19 = {
#include "menu/map_view/map_image_19.inc"
};

MapImage map_image_20 = {
#include "menu/map_view/map_image_20.inc"
};

MapImage map_image_21 = {
#include "menu/map_view/map_image_21.inc"
};

MapImage map_image_22 = {
#include "menu/map_view/map_image_22.inc"
};

MapImage map_image_23 = {
#include "menu/map_view/map_image_23.inc"
};

MapImage map_image_24 = {
#include "menu/map_view/map_image_24.inc"
};

MapImage map_image_25 = {
#include "menu/map_view/map_image_25.inc"
};

MapImage map_image_26 = {
#include "menu/map_view/map_image_26.inc"
};

MapImage map_image_27 = {
#include "menu/map_view/map_image_27.inc"
};

MapImage map_image_28 = {
#include "menu/map_view/map_image_28.inc"
};

MapImage map_image_29 = {
#include "menu/map_view/map_image_29.inc"
};

MapImage map_image_30 = {
#include "menu/map_view/map_image_30.inc"
};

MapImage map_image_31 = {
#include "menu/map_view/map_image_31.inc"
};

MapImage map_image_32 = {
#include "menu/map_view/map_image_32.inc"
};

MapImage map_image_33 = {
#include "menu/map_view/map_image_33.inc"
};

MapImage map_image_34 = {
#include "menu/map_view/map_image_34.inc"
};

MapImage map_image_35 = {
#include "menu/map_view/map_image_35.inc"
};

MapImage map_image_36 = {
#include "menu/map_view/map_image_36.inc"
};

MapImage map_image_37 = {
#include "menu/map_view/map_image_37.inc"
};

MapImage map_image_38 = {
#include "menu/map_view/map_image_38.inc"
};

MapImage map_image_39 = {
#include "menu/map_view/map_image_39.inc"
};

MapImage map_image_40 = {
#include "menu/map_view/map_image_40.inc"
};

MapImage map_image_41 = {
#include "menu/map_view/map_image_41.inc"
};

MapImage map_image_42 = {
#include "menu/map_view/map_image_42.inc"
};

MapImage map_image_43 = {
#include "menu/map_view/map_image_43.inc"
};

MapImage map_image_44 = {
#include "menu/map_view/map_image_44.inc"
};

MapImage map_image_45 = {
#include "menu/map_view/map_image_45.inc"
};

MapImage map_image_46 = {
#include "menu/map_view/map_image_46.inc"
};

MapImage map_image_47 = {
#include "menu/map_view/map_image_47.inc"
};

MapImage map_image_48 = {
#include "menu/map_view/map_image_48.inc"
};

MapImage map_image_49 = {
#include "menu/map_view/map_image_49.inc"
};

MapImage map_image_50 = {
#include "menu/map_view/map_image_50.inc"
};

MapImage map_image_51 = {
#include "menu/map_view/map_image_51.inc"
};

MapImage *map_images[MAP_PICTURES] = {
#include "menu/map_view/map_images.inc"
};

// palette colors for image_palette_set. MARK_OWN_COLORS skips its entry
float map_mark_colors[MAP_MARK_VALUES][4] = {
#include "menu/map_view/map_mark_colors.inc"
};

// where the view starts and its bounds while it has no picture, in pixels
struct MapViewDefaults {
    int start_x;
    int start_y;
    int left;
    int right;
    int top;
    int bottom;
};

MapViewDefaults map_view_defaults = {
#include "menu/map_view/map_view_defaults.inc"
};

float unread_439fe8 = UNREAD_FLOAT_INITIAL;

int map_marker_steps; // the steps the marker pulses by

float map_view_alpha;

int map_view_steps; // counted as map_marker_steps is. nothing reads it

int map_view_palette_kept; // nothing sets it, so each update colors anew

// a picture's size on the screen at a scale of 1, across and down, in pixels
#define PICTURE_DRAWN_SIZE 0x200

// each of these two pictures has one map where map_view.picture becomes another
// map_images entry. it places the player and also sets the zoom's range, the
// pan's bounds, the recentred position and the colors of MARK_OWN_COLORS
#define TAILON_PICTURE 0x1c
#define TAILON_B_03_PLACING 0x32
#define CORE_PICTURE 0x2e
#define CORE_01_PLACING 0x33

void map_view_start(void)
{
    map_view.picture = 0;
    map_view.unk_3c = 0;
    map_view.unk_c = 1.0F;
    map_view.u0 = 0.0F;
    map_view.v0 = 0.0F;
    map_view.u1 = 1.0F;
    map_view.v1 = 1.0F;
    map_view.turn = 0.0F;
    map_view.marker_angle = 0.0F;
    map_view.unk_28 = 100.0F;
    map_view.unk_2c = 100.0F;
    map_view.marker_x = 0.5F;
    map_view.marker_y = 0.5F;
    map_view.scale = NO_PICTURE_ZOOM_LEAST;
    map_view.width = PICTURE_DRAWN_SIZE;
    map_view.height = PICTURE_DRAWN_SIZE;
    map_view_recentre();
    map_view.unk_64 = 0;
    map_view.unk_66 = 0;
    map_view.shown = 1;
    map_view.marker_shown = 0;
    map_view.north_up = 1;
    map_view.unk_54 = 1;
    map_view.picture_index = MAP_PICTURES;
    map_view.image = 0;
    map_view_palette_kept = 0;
    map_marker_steps = 0;
    map_view_steps = 0;
    map_view_alpha = 1.0F;
}

void map_view_set(unsigned short index)
{
    if (index >= MAP_PICTURES) {
        map_view.picture = 0;
        map_view.marker_shown = 0;
        return;
    }
    map_view.picture_index = index;
    map_view.image =
        image_catalog_image(map_view.picture_index, CATALOG_MAP_IMAGE, 0);
    map_view.picture = map_images[index];
    if (map_view.picture) {
        map_view_origin_set(map_view.picture);
        map_view.marker_shown = 1;
    } else {
        map_view.marker_shown = 0;
    }
    map_view_zoom_reset();
    map_view_recentre();
}

// place the map by map_images[index], and leave the image, the zoom and the
// place on the screen as they are
void map_view_place(unsigned short index)
{
    if (index < MAP_PICTURES) {
        map_view.picture = map_images[index];
        if (map_view.picture) {
            map_view_origin_set(map_view.picture);
        } else {
            map_view.marker_shown = 0;
        }
    }
}

// set *x and *y to where point falls on the picture, 0 to 1 across and down, or
// to 0 without a picture. point is in the map's space
void map_view_from_map(float *x, float *y, const float *point)
{
    MapView *view = &map_view;
    if (!view->picture) {
        *x = 0.0F;
        *y = 0.0F;
        return;
    }
    // @hack spelling: the product without the outer parentheses of
    // DEGREES_RADIANS(view->picture->angle)
    float angle = (view->picture->angle * TURN_RADIANS) * (1.0F / TURN_DEGREES);
    float sine = sin(angle);
    float cosine = cos(angle);
    float across = cosine * point[0] - sine * point[2];
    float down = (sine * point[0] + cosine * point[2]) * view->picture->scale_z;
    *x = (across * view->picture->scale_x + view->origin_x) /
         view->picture->width;
    *y = (down + view->origin_y) / view->picture->height;
}

void map_view_zoom(float amount)
{
    // @hack link: a pointer to map_view keeps map_view_zoom out of line in
    // inventory_maps_draw
    MapView *view = &map_view;
    view->scale += amount;
    if (view->picture) {
        view->scale = view->scale > view->picture->zoom_most
                          ? view->picture->zoom_most
                          : view->scale;
        view->scale = view->scale < view->picture->zoom_least
                          ? view->picture->zoom_least
                          : view->scale;
    } else {
        view->scale = view->scale > NO_PICTURE_ZOOM_MOST ? NO_PICTURE_ZOOM_MOST
                                                         : view->scale;
        view->scale = view->scale < NO_PICTURE_ZOOM_LEAST
                          ? NO_PICTURE_ZOOM_LEAST
                          : view->scale;
    }
}

void map_view_zoom_reset(void)
{
    if (map_view.picture) {
        map_view.scale = map_view.picture->zoom_least;
    } else {
        map_view.scale = 1.0F;
    }
}

void map_view_pan(short dx, short dy)
{
    map_view.x += float_to_int(ceil(map_view.scale * 2.0F)) * dx;
    map_view.y += float_to_int(ceil(map_view.scale * 2.0F)) * dy;
    int half_width = float_to_int(map_view.width * map_view.scale * 0.5F);
    int half_height = float_to_int(map_view.height * map_view.scale * 0.5F);
    short x_most;
    short x_least;
    short y_most;
    short y_least;
    if (map_view.picture) {
        x_most = map_view.picture->left + half_width;
        x_least = map_view.picture->right - half_width;
        y_most = map_view.picture->top + half_height;
        y_least = map_view.picture->bottom - half_height;
    } else {
        x_most = map_view_defaults.left + half_width;
        x_least = map_view_defaults.right - half_width;
        y_most = map_view_defaults.top + half_height;
        y_least = map_view_defaults.bottom - half_height;
    }
    MapView *view = &map_view;
    // @hack type: both arms cast to int although shorts are enough
    view->x = view->x > x_most ? (int)x_most : (int)view->x;
    view->x = view->x < x_least ? (int)x_least : (int)view->x;
    view->y = view->y > y_most ? (int)y_most : (int)view->y;
    view->y = view->y < y_least ? (int)y_least : (int)view->y;
}

void map_view_recentre(void)
{
    if (map_view.picture) {
        map_view.x = map_view.picture->start_x;
        map_view.y = map_view.picture->start_y;
    } else {
        map_view.x = map_view_defaults.start_x;
        map_view.y = map_view_defaults.start_y;
    }
    map_view.unk_5c = 0;
    map_view.unk_5e = 0;
}

void map_view_update(void)
{
    map_marker_steps++;
    map_view_steps++;
    if (!map_view_palette_kept) {
        map_view_palette_set();
    }
    MapView *view = &map_view;
    unsigned short map = map_current;
    unsigned int index;
    if (view->picture_index == TAILON_PICTURE && map == MAP_TAILON_B_03) {
        index = TAILON_B_03_PLACING;
    } else if (view->picture_index == CORE_PICTURE && map == MAP_CORE_01) {
        index = CORE_01_PLACING;
    } else {
        index = view->picture_index;
    }
    map_view_place(index);
    Vector point;
    point_transform_inline(&point.x, units[0].position,
                           &map_frames[map_frame_current].from_world);
    map_view_from_map(&map_view.marker_x, &map_view.marker_y, &point.x);
    if (map_view.marker_shown != 1 || !map_view.picture) {
        return;
    }
    if (!map_view.north_up) {
        // @hack type: the camera turn narrows to a short although the int is
        // enough. the narrowing changes it only by whole turns
        map_view.turn = (short)camera.angle_y * ANGLE_TO_RADIANS;
    } else {
        map_view.turn = 0.0F;
    }
    __declspec(align(16)) Matrix player;
    matrix_product(&player, &map_frames[map_frame_current].from_world,
                   units[0].matrices);
    Vector facing;
    facing.x = player._31;
    facing.y = player._32;
    facing.z = player._33;
    // @hack redundant: copies axis_z into ahead, though &axis_z is enough
    Vector ahead;
    ahead.x = axis_z.x;
    ahead.y = axis_z.y;
    ahead.z = axis_z.z;
    vector_normalize(&facing, &facing);
    double cosine = vector_dot_inline(&facing, &ahead);
    // the player's heading runs from +z toward +x. rotate the marker by both
    // the map angle on the picture and the rotation of the view
    map_view.marker_angle = acos(cosine);
    if (facing.x < 0.0F) {
        map_view.marker_angle *= -1.0F;
    }
    map_view.marker_angle = HALF_TURN_RADIANS -
                            DEGREES_RADIANS(map_view.picture->angle) +
                            map_view.marker_angle;
    map_view.marker_angle += map_view.turn;
}

#define PICTURE_ORDER 0x1cc

void map_view_draw(void)
{
    if (map_view.shown != 1 || !map_view.picture) {
        return;
    }
    float wide = (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
                     ? WIDESCREEN_SCALE
                     : 1.0F;
    Sprite sprite;
    sprite_init(&sprite, map_view.image, map_view.x, map_view.y, PICTURE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = map_view_alpha;
    if (!map_view.north_up) {
        sprite.angle = map_view.turn;
    }
    // sprite_queue written out, to draw from u0, v0 to u1, v1 of the texture
    unsigned int size[2];
    size[0] = float_to_int(map_view.width * map_view.scale * wide);
    size[1] = float_to_int(map_view.height * map_view.scale);
    if (draw_list_enabled != 1) {
        return;
    }
    if (quad_queue.count >= quad_queue.capacity) {
        return;
    }
    if (!sprite_quad_fill(&quad_queue.headers[quad_queue.count],
                          quad_queue.quads[quad_queue.count].corners, &sprite,
                          size, &map_view.u0)) {
        return;
    }
    draw_list_add(DRAW_SPRITE, sprite.order, quad_queue.count);
    quad_queue.count++;
}

// the marker, and a second image that pulses over it once every two seconds
#define MARKER_IMAGE 0x25
#define MARKER_ORDER 0x1cd
#define MARKER_ALPHA 0.6F // fraction of map_view_alpha
#define MARKER_PULSE_IMAGE 0x26
#define MARKER_PULSE_ORDER 0x1ce
#define MARKER_SCALE (2.0F / 3.0F) // fraction of the zoom

void map_marker_draw(void)
{
    if (map_view.marker_shown != 1 || !map_view.picture) {
        return;
    }
    float wide = (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
                     ? WIDESCREEN_SCALE
                     : 1.0F;
    int level = pulse(map_marker_steps, 255, 0, steps_per_second);
    float width = map_view.width * map_view.scale * wide;
    short x = map_view.x + float_to_int(width * (map_view.marker_x - 0.5F));
    float height = map_view.height * map_view.scale;
    short y = map_view.y + float_to_int(height * (map_view.marker_y - 0.5F));
    Sprite sprite;
    sprite_init(&sprite, MARKER_IMAGE, x, y, MARKER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = map_view.scale * MARKER_SCALE;
    sprite.angle = map_view.marker_angle;
    sprite.alpha = map_view_alpha * MARKER_ALPHA;
    sprite_queue(&sprite);
    sprite_init(&sprite, MARKER_PULSE_IMAGE, x, y, MARKER_PULSE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = map_view.scale * MARKER_SCALE;
    sprite.angle = map_view.marker_angle;
    sprite.alpha = (FLOAT_QUOTIENT(level, 255.0F)) * map_view_alpha;
    sprite_queue(&sprite);
}

// a picture's saved marks color the end of its palette. each of the first
// MARK_SINGLES has one entry, and each of the rest has two
#define MARK_SINGLES 16
#define MARK_SINGLE_FIRST_ENTRY 0xe0
#define MARK_PAIR_FIRST_ENTRY 0xf0
#define MARK_OWN_COLORS 3 // use the picture's color and pair_color
// the picture whose last mark has only the first entry of its pair
#define LAST_MARK_SINGLE_PICTURE 0xb

// color map_view's picture by its marks. on a pair MARK_OWN_COLORS changes both
// entries. a mark of 1 or 2 changes only the second, and 0 changes neither
void map_view_palette_set(void)
{
    if (map_view.picture_index >= MAP_PICTURES) {
        return;
    }
    // @hack link: an unused aligned local keeps image_palette_set's
    // arguments in place
    Vector unused;
    const unsigned char *marks = saved_game.map_marks[map_view.picture_index];
    // @hack spelling: each color gets its own call here and for
    // LAST_MARK_SINGLE_PICTURE. one call can follow the color choice
    for (int i = 0; i < MARK_SINGLES; i++) {
        unsigned char mark = marks[i];
        if (mark < MAP_MARK_VALUES) {
            unsigned char entry = MARK_SINGLE_FIRST_ENTRY + i;
            if (mark != MARK_OWN_COLORS) {
                image_palette_set(map_view.image, entry, map_mark_colors[mark]);
            } else {
                image_palette_set(map_view.image, entry,
                                  map_view.picture->color);
            }
        }
    }
    for (int i = MARK_SINGLES; i < MAP_MARK_COLUMNS; i++) {
        unsigned char mark = marks[i];
        if (mark >= MAP_MARK_VALUES) {
            continue;
        }
        unsigned char entry = MARK_PAIR_FIRST_ENTRY + (i - MARK_SINGLES) * 2;
        if (map_view.picture_index == LAST_MARK_SINGLE_PICTURE &&
            i == MAP_MARK_COLUMNS - 1) {
            if (mark != MARK_OWN_COLORS) {
                image_palette_set(map_view.image, entry, map_mark_colors[mark]);
            } else {
                image_palette_set(map_view.image, entry,
                                  map_view.picture->color);
            }
        } else if (mark != 0) {
            if (mark == MARK_OWN_COLORS) {
                image_palette_set(map_view.image, entry + 1,
                                  map_view.picture->color);
                image_palette_set(map_view.image, entry,
                                  map_view.picture->pair_color);
            } else {
                image_palette_set(map_view.image, entry + 1,
                                  map_mark_colors[mark]);
            }
        }
    }
}
