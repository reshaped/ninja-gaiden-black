// effects queue these lines in world space
#ifndef RENDER_POINT_SET_H
#define RENDER_POINT_SET_H
#include <d3d8types.h>

// the frame's pools. point_set_add never hands out the last set or point
#define POINT_SETS 0x100
#define POINT_VALUES 0x1000 // in floats, four to a point

struct PointSetPoint {
    float x;
    float y;
    float z;
    D3DCOLOR color;
};

enum PointSetKind {
    // strip_length lines, of two points each. nothing makes a set of these
    POINT_SET_LINES,
    // line strips of strip_length points each
    POINT_SET_STRIPS
};

struct PointSet {
    PointSetPoint *points;
    float width; // of the lines
    int depth_test; // 0 turns it off
    short kind; // a PointSetKind
    unsigned short strip_length; // never 0 for POINT_SET_STRIPS
    unsigned short point_count;
    unsigned short blend_mode; // a BlendModeIndex
};

// sets and float values allocated this frame
extern int point_set_count;
extern int point_values_used;
extern float point_values[POINT_VALUES];

// take a set of count points from the frame's pools, as one strip. the caller
// fills the points, width, depth_test, kind and blend_mode. it returns null
// where either pool is spent
PointSet *point_set_add(int count);
// draw a set, writing no depth. the line width is 1 after
void point_set_draw(const PointSet *set);
// draw an opaque line in world space using the current width, then reset the
// width to 1. skip if the pool cannot supply both endpoints
void __stdcall world_line_draw(const float *from, const float *to,
                               const float *color);

#endif
