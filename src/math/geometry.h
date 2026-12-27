// segment distances, triangle normals and upright column intersections
#ifndef MATH_GEOMETRY_H
#define MATH_GEOMETRY_H
#include "math/vector.h"

// project point onto the segment and return its distance. nearest.w is 1 unless
// the segment has zero length, which leaves w unchanged
//
// @hack link: replacing the static template member with a plain function
// changes mark_sphere_hits_segment. only Vector instantiates it
template <class Point> struct SegmentProjection {
    static float segment_nearest(const Point *point, const Point *start,
                                 const Point *end, Point *nearest);
};

// return the distance between on_p and on_q, with both w components set to 1
//
// the chosen pair can overestimate the minimum distance near endpoints, on
// nearly parallel segments, or at extreme lengths. even perpendicular segments
// crossing at their midpoints fail at lengths of 12.11 and above
float segments_nearest(const Vector *p0, const Vector *p1, const Vector *q0,
                       const Vector *q1, Vector *on_p, Vector *on_q);
// move the projection toward point by at most limit and return the remaining
// distance. a positive limit copies point's w. a nonpositive limit leaves the
// projection unchanged
float segment_nearest_within(const Vector *start, const Vector *end,
                             Vector *nearest, const Vector *point, float limit);
// write the closest point on the segment and return its distance from point
float segment_point_distance(Vector *nearest, const Vector *start,
                             const Vector *end, const Vector *point);
// like segment_point_distance with optional nearest. ignore its w component
float segment_distance(const Vector *point, Vector *nearest,
                       const Vector *start, const Vector *end);

// distance to the infinite line. optionally write the projection, which may
// fall beyond either end. coincident endpoints reduce the line to start
float vector_distance_to_line(Vector *nearest, const Vector *start,
                              const Vector *end, const Vector *point);
// last projection from line_nearest_squared. it may fall outside the segment
extern float line_nearest_x;
extern float line_nearest_y;
extern float line_nearest_z;
extern float line_nearest_along; // 0 at start and 1 at end
// squared distance to the infinite line. save the projection and its parameter
// in the globals above. coincident endpoints reduce the line to start
float line_nearest_squared(const Vector *end, const Vector *start,
                           const Vector *point);

// normalized cross product in vertex order. a nearly degenerate triangle can
// yield a near-zero normal. ignore w
void triangle_normal(Vector *to, const Vector *points);
// column holds top y, bottom y and radius about the y axis. supply a normal or
// pass null to compute it
//
// return 1 if the triangle faces up, its plane crosses the axis between top and
// bottom, and its horizontal projection comes within the radius. bit i of
// open_edges permits the axis to lie outside edge i to i+1
//
// outputs are optional and written only on a hit. depth measures down from the
// top to the plane. distance is zero inside, otherwise the horizontal gap.
// direction points along the ground, with unit length for an edge and the full
// offset for a corner. inside the triangle it is (0, 1, 0)
int column_meets_triangle(const float *normal_in, float *depth_out,
                          float *distance_out, float *direction_out,
                          const float *column, const Vector *triangle,
                          unsigned char open_edges);

// c is b translated along axis. move c perpendicular to axis onto the sphere
// centred at a through b. beyond the sphere, return c with w set to 1. if b
// lies on the axis through a, return false without writing out
bool axis_circle_point(Vector *out, const Vector *a, const Vector *b,
                       const Vector *c, const Vector *axis);

#endif
